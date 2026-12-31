// See channel.h. Both queues are lists under one lock: requests are few and short-lived, and a
// frame of the app takes all events at once.
#include "channel.h"
#include "server.h"
#include "base/buf.h"
#include "base/memory.h"
#include "base/thread.h"
#include "monitor/rules.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

// The first `count` places of a list hold what waits, the oldest first.
static struct {
    Mutex lock;
    Cond arrived;
    bool is_open;
    void (*wake)(void);
    struct {
        Request *at;
        size_t count, room;
    } requests;
    struct {
        Event *at;
        // Those before `first` were taken.
        size_t first, count, room;
    } events;
    // The number of the last request that was sent, and of the last that the service took.
    u32 last_sent, last_taken;
} channel = {.lock = MUTEX_INIT, .arrived = COND_INIT};

// For a request that nobody will carry out. The command-line tool waits for its answer.
static void drop_request(Request *r) {
    if (r->kind == REQUEST_CALL) call_answer(r->call, NULL);
    arena_release(&r->arena);
}

// ---- which request may take the place of another

// Edits whose value means the same whenever it is written, so that only the last one counts.
static bool is_plain_edit(const Request *r) {
    return r->kind == REQUEST_EDIT && !r->edit.keep && r->edit.edit.kind == EDIT_SET
           && !rules_is_command(r->edit.edit.id);
}

// Nothing may move from one side of it to the other.
static bool is_barrier(const Request *r) {
    switch (r->kind) {
    case REQUEST_EDIT: return !is_plain_edit(r) || rules_brings_values(r->edit.edit.id);
    case REQUEST_STOP:
    case REQUEST_CALL:
    case REQUEST_FIND_MONITORS:
    case REQUEST_READ:
    case REQUEST_KEEP:
    case REQUEST_REVERT:
    case REQUEST_REVERT_AND_QUIT:
    case REQUEST_COMPARE:
    case REQUEST_SHORTCUT:
    case REQUEST_TOGGLE_MENU:
    case REQUEST_MENU_KEY:
    case REQUEST_SAVE_PROFILE:
    case REQUEST_APPLY_PROFILE:
    case REQUEST_RESTORE_PROFILE:
    case REQUEST_FIND_LIGHTBAR:
    case REQUEST_LIGHTBAR_POWER:
    case REQUEST_APPLY_LIGHTBAR_PRESET:
    case REQUEST_SAVE_LIGHTBAR_PRESET:
    case REQUEST_RESET_LIGHTBAR_PRESET: return true;
    default: return false;
    }
}

static bool replaces(const Request *new, const Request *old) {
    if (is_plain_edit(new))
        return is_plain_edit(old)
               && new->monitor == old->monitor &&new->edit.edit.id == old->edit.edit.id;
    switch (new->kind) {
    // Has the brightness in it, but the other way round the colour would be lost.
    case REQUEST_LIGHTBAR_FRONT:
        return old->kind == REQUEST_LIGHTBAR_FRONT || old->kind == REQUEST_LIGHTBAR_BRIGHTNESS;
    case REQUEST_LIGHTBAR_BRIGHTNESS:
    case REQUEST_LIGHTBAR_GLOW:
    case REQUEST_PREFERENCES: return old->kind == new->kind;
    default: return false;
    }
}

// The waiting request that `r` makes useless, or NULL.
static Request *find_replaced(const Request *r) {
    for (size_t i = channel.requests.count; i-- > 0;) {
        Request *old = &channel.requests.at[i];
        if (replaces(r, old)) return old;
        if (is_barrier(old) || is_barrier(r)) return NULL;
    }
    return NULL;
}

static bool is_brightness_step(const Request *r) {
    return r->kind == REQUEST_EDIT && r->edit.edit.id == SETTING_BRIGHTNESS
           && r->edit.edit.kind == EDIT_STEP;
}

// Two steps in a row become one. False when they are not.
static bool add_to_last_step(const Request *r) {
    if (!is_brightness_step(r) || !channel.requests.count) return false;
    Request *last = &channel.requests.at[channel.requests.count - 1];
    if (!is_brightness_step(last) || last->monitor != r->monitor || last->edit.keep != r->edit.keep
        || last->edit.edit.force != r->edit.edit.force)
        return false;
    i32 sum = last->edit.edit.amount + r->edit.edit.amount;
    last->edit.edit.amount = CLAMP(sum, INT16_MIN, INT16_MAX);
    last->number = r->number;
    return true;
}

// ---- requests

// The next functions are called with the lock held.

static Request remove_request(size_t index) {
    Request *at = channel.requests.at, r = at[index];
    channel.requests.count--;
    memmove(&at[index], &at[index + 1], (channel.requests.count - index) * sizeof *at);
    return r;
}

static void append_request(const Request *r) {
    size_t count = channel.requests.count;
    channel.requests.at = grown_list(channel.requests.at, &channel.requests.room, count + 1,
                                     sizeof *channel.requests.at);
    channel.requests.at[channel.requests.count++] = *r;
}

// Returns the request that has to be dropped. It is all zero, and dropping it does nothing, when
// all of them count.
static Request queue_request(const Request *r) {
    Request replaced = {0};
    if (add_to_last_step(r)) return *r;
    const Request *old = find_replaced(r);
    if (old) replaced = remove_request((size_t)(old - channel.requests.at));
    append_request(r);
    return replaced;
}

static void take_first_request(Request *out) {
    *out = remove_request(0);
    channel.last_taken = out->number;
}

u32 request_send(Request r) {
    Request useless = r;
    mutex_lock(&channel.lock);
    bool is_open = channel.is_open;
    if (is_open) {
        r.number = ++channel.last_sent;
        useless = queue_request(&r);
        cond_signal(&channel.arrived);
    }
    mutex_unlock(&channel.lock);
    drop_request(&useless);
    return is_open ? r.number : 0;
}

bool request_take(Request *out, u32 timeout_ms) {
    mutex_lock(&channel.lock);
    if (!channel.requests.count && timeout_ms)
        cond_wait(&channel.arrived, &channel.lock, timeout_ms);
    bool any = channel.requests.count;
    if (any) take_first_request(out);
    mutex_unlock(&channel.lock);
    return any;
}

bool request_peek(Request *out) {
    mutex_lock(&channel.lock);
    bool any = channel.requests.count;
    if (any) *out = channel.requests.at[0];
    mutex_unlock(&channel.lock);
    return any;
}

bool request_take_if(u32 number, Request *out) {
    mutex_lock(&channel.lock);
    bool is_it = channel.requests.count && channel.requests.at[0].number == number;
    if (is_it) take_first_request(out);
    mutex_unlock(&channel.lock);
    return is_it;
}

// ---- what waits

static bool is_quick_edit(const Request *r, MonitorHandle monitor) {
    return r->kind == REQUEST_EDIT && r->monitor == monitor && !r->edit.keep;
}

// Most of what the monitor shows will be different afterwards, or nobody is there to see it.
static bool interrupts(const Request *r, MonitorHandle monitor) {
    if (r->kind == REQUEST_STOP || r->kind == REQUEST_FIND_MONITORS) return true;
    if (r->kind == REQUEST_APPLY_PROFILE) return r->monitor == monitor;
    return is_quick_edit(r, monitor) && rules_outdates_picture(r->edit.edit.id);
}

bool request_waits_to_interrupt(MonitorHandle monitor) {
    bool found = false;
    mutex_lock(&channel.lock);
    for (size_t i = 0; i < channel.requests.count && !found; i++)
        found = interrupts(&channel.requests.at[i], monitor);
    mutex_unlock(&channel.lock);
    return found;
}

bool request_waits_to_stop(void) {
    bool found = false;
    mutex_lock(&channel.lock);
    for (size_t i = 0; i < channel.requests.count && !found; i++)
        found = channel.requests.at[i].kind == REQUEST_STOP;
    mutex_unlock(&channel.lock);
    return found;
}

static bool will_edit(const Request *r, MonitorHandle monitor, SettingId id) {
    if (is_brightness_step(r)) return r->monitor == monitor && id == SETTING_BRIGHTNESS;
    return is_quick_edit(r, monitor) && r->edit.edit.id == id;
}

bool request_waits_for_edit(MonitorHandle monitor, SettingId id) {
    bool found = false;
    mutex_lock(&channel.lock);
    for (size_t i = 0; i < channel.requests.count && !found; i++)
        found = will_edit(&channel.requests.at[i], monitor, id);
    mutex_unlock(&channel.lock);
    return found;
}

// ---- events

void event_send(Event e) {
    mutex_lock(&channel.lock);
    bool is_open = channel.is_open;
    if (is_open) {
        e.answers = channel.last_taken;
        channel.events.at = grown_list(channel.events.at, &channel.events.room,
                                       channel.events.count + 1, sizeof *channel.events.at);
        channel.events.at[channel.events.count++] = e;
        // With the lock held, because the window may be gone once the channel is closed.
        channel.wake();
    }
    mutex_unlock(&channel.lock);
    if (!is_open) arena_release(&e.arena);
}

void event_message(bool is_error, const char *fmt, ...) {
    Event e = {.kind = EVENT_MESSAGE, .message.is_error = is_error};
    Buf text = {.arena = &e.arena};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&text, fmt, args);
    va_end(args);
    e.message.text = buf_str(&text);
    event_send(e);
}

bool event_take(Event *out) {
    mutex_lock(&channel.lock);
    bool any = channel.events.first < channel.events.count;
    if (any) *out = channel.events.at[channel.events.first++];
    if (channel.events.first == channel.events.count)
        channel.events.first = channel.events.count = 0;
    mutex_unlock(&channel.lock);
    return any;
}

// ---- opening and closing

void channel_open(void (*wake)(void)) {
    mutex_lock(&channel.lock);
    channel.wake = wake;
    channel.is_open = true;
    mutex_unlock(&channel.lock);
}

void channel_close(void) {
    mutex_lock(&channel.lock);
    channel.is_open = false;
    cond_signal(&channel.arrived);
    mutex_unlock(&channel.lock);

    Request r;
    while (request_take(&r, 0))
        drop_request(&r);
    Event e;
    while (event_take(&e))
        arena_release(&e.arena);

    mutex_lock(&channel.lock);
    free(channel.requests.at);
    free(channel.events.at);
    channel.requests.at = NULL;
    channel.events.at = NULL;
    channel.requests.room = channel.events.room = 0;
    mutex_unlock(&channel.lock);
}
