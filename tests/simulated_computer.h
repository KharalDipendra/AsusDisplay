// A computer for the whole app to run on: monitors that are only numbers in memory, and functions
// in place of the system's, so that a test can plug, unplug and hold things and look at what the
// app did. The service's thread and the test use it at the same time.
#pragma once
#include "check.h"
#include "base/clock.h"
#include "base/thread.h"
#include "bus/ddc.h"
#include "desktop/gamepad.h"
#include "desktop/clipboard.h"
#include "desktop/links.h"
#include "desktop/overlay.h"
#include "desktop/shortcuts.h"
#include "desktop/window.h"
#include "gadgets/lightbar.h"
#include "monitor/codes.h"
#include "system/displays.h"
#include "system/idle.h"
#include "system/program_list.h"
#include "system/theme.h"
#include <string.h>

// ---- monitors

enum { MOST_MONITORS = 3 };

struct Ddc {
    const char *id, *model, *caps;
    // Silent: the cable is in, but nothing answers.
    bool is_plugged, refuses, is_silent;
    bool has[256];
    Vcp values[256];
    size_t writes[256];
};

static struct {
    Mutex lock;
    Cond changed;
    struct Ddc at[MOST_MONITORS];
    // While `hold` is on, a write waits.
    bool hold, is_waiting;
} wires = {.lock = MUTEX_INIT, .changed = COND_INIT};

static inline struct Ddc *plug_gaming(size_t slot, const char *id) {
    static const struct {
        u8 code;
        Vcp value;
    } VALUES[] = {
        {VCP_BRIGHTNESS, {50, 100}},
        {VCP_CONTRAST, {80, 100}},
        {0x1A, {100, 100}},
        {0xD6, {1, 5}},
        {0xDC, {4, 10}},
        {0xE6, {0, 4}},
        {0xEB, {0, 1}},
        {0xEF, {0x00B1, 0x0217}},
        {0xFD, {0x0029, 0x0029}},
    };
    struct Ddc *d = &wires.at[slot];
    mutex_lock(&wires.lock);
    *d = (struct Ddc){
        .id = id,
        .model = "XG27ACDMS",
        .caps = "(prot(monitor)type(LCD)model(XG27ACDMS)"
                "vcp(10 12 1A D6(01 04 05) DC(00 01 02 04 05) E6 EF FD(0029)))",
        .is_plugged = true,
    };
    for (size_t i = 0; i < COUNT(VALUES); i++) {
        d->has[VALUES[i].code] = true;
        d->values[VALUES[i].code] = VALUES[i].value;
    }
    mutex_unlock(&wires.lock);
    return d;
}

static inline u16 value_of(struct Ddc *d, u8 code) {
    mutex_lock(&wires.lock);
    u16 value = d->values[code].current;
    mutex_unlock(&wires.lock);
    return value;
}
static inline size_t writes_to(struct Ddc *d, u8 code) {
    mutex_lock(&wires.lock);
    size_t count = d->writes[code];
    mutex_unlock(&wires.lock);
    return count;
}
// For the switches of a monitor and for `hold`.
static inline void set_wire(bool *what, bool on) {
    mutex_lock(&wires.lock);
    *what = on;
    cond_signal(&wires.changed);
    mutex_unlock(&wires.lock);
}
static inline bool a_write_waits(void) {
    mutex_lock(&wires.lock);
    bool waits = wires.is_waiting;
    mutex_unlock(&wires.lock);
    return waits;
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    (void)options;
    Display *found = NEW_ARRAY(a, Display, MOST_MONITORS);
    *count = 0;
    mutex_lock(&wires.lock);
    for (size_t i = 0; i < MOST_MONITORS; i++) {
        struct Ddc *d = &wires.at[i];
        if (!d->is_plugged) continue;
        Display *display = &found[(*count)++];
        *display = (Display){
            .ddc = d, .id = str_dup(a, d->id), .has_edid = true, .edid = {.has_name = true}};
        copy_text(display->edid.manufacturer, sizeof display->edid.manufacturer, "AUS");
        copy_text(display->edid.name, sizeof display->edid.name, d->model);
    }
    mutex_unlock(&wires.lock);
    return found;
}
char *ddc_hint(Arena *a) {
    return str_dup(a, "Turn on DDC/CI in the monitor's menu");
}
bool ddc_is_silent(const Ddc *d) {
    return d->is_silent;
}
void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    (void)d, (void)multiplier;
}
void ddc_close(Ddc *d) {
    (void)d;
}

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    mutex_lock(&wires.lock);
    bool is_there = d->is_plugged && !d->is_silent, ok = is_there && d->has[code];
    *out = d->values[code];
    mutex_unlock(&wires.lock);
    if (!is_there) return fail(err, "no answer");
    return ok || fail(err, "0x%02X unsupported", code);
}

static inline void wait_while_held(void) {
    while (wires.hold) {
        wires.is_waiting = true;
        cond_wait(&wires.changed, &wires.lock, 20);
    }
    wires.is_waiting = false;
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    mutex_lock(&wires.lock);
    wait_while_held();
    bool ok = d->is_plugged && !d->is_silent && !d->refuses && d->has[code];
    if (ok) {
        d->values[code].current = value;
        d->writes[code]++;
    }
    mutex_unlock(&wires.lock);
    return ok || fail(err, "the monitor refused");
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    mutex_lock(&wires.lock);
    bool answers = d->is_plugged && !d->is_silent;
    mutex_unlock(&wires.lock);
    if (answers) return str_dup(a, d->caps);
    fail(err, "no answer");
    return NULL;
}

// ---- the desktop

static struct {
    Mutex lock;
    Cond woken;
    bool was_woken;
    bool has_lightbar;
    size_t lightbar_writes;
    char foreground[64];
    u64 idle_ms;
    // The system knows the monitor "a" as a screen that can be turned, but not to HDR.
    bool has_screen;
    u16 degrees;
    // The rest is only for the main thread.
    char clipboard[256];
    struct {
        int id, key;
        u8 mods;
    } keys[64];
    size_t key_count;
} computer = {.lock = MUTEX_INIT, .woken = COND_INIT};

static inline void set_foreground(const char *program) {
    mutex_lock(&computer.lock);
    copy_text(computer.foreground, sizeof computer.foreground, program);
    mutex_unlock(&computer.lock);
}
static inline void set_idle(u64 ms) {
    mutex_lock(&computer.lock);
    computer.idle_ms = ms;
    mutex_unlock(&computer.lock);
}
static inline size_t lightbar_writes(void) {
    mutex_lock(&computer.lock);
    size_t count = computer.lightbar_writes;
    mutex_unlock(&computer.lock);
    return count;
}

void desktop_wake(void) {
    mutex_lock(&computer.lock);
    computer.was_woken = true;
    cond_signal(&computer.woken);
    mutex_unlock(&computer.lock);
}
static inline void wait_to_be_woken(u32 timeout_ms) {
    mutex_lock(&computer.lock);
    if (!computer.was_woken) cond_wait(&computer.woken, &computer.lock, timeout_ms);
    computer.was_woken = false;
    mutex_unlock(&computer.lock);
}

void clipboard_set(const char *text) {
    copy_text(computer.clipboard, sizeof computer.clipboard, text);
}
bool open_url(const char *url) {
    return url;
}
void overlay_identify(Rect screen, int number, BadgeColors colors) {
    (void)screen, (void)number, (void)colors;
}
void overlay_target_mode(const Rect *screen) {
    (void)screen;
}

bool shortcut_register(int id, u8 mods, int key, Err *err) {
    (void)err;
    size_t place = computer.key_count++;
    computer.keys[place].id = id;
    computer.keys[place].mods = mods;
    computer.keys[place].key = key;
    return true;
}
void shortcut_unregister(int id) {
    for (size_t i = 0; i < computer.key_count; i++) {
        if (computer.keys[i].id != id) continue;
        computer.keys[i] = computer.keys[--computer.key_count];
        return;
    }
}
static inline int id_of_key(u8 mods, int key) {
    for (size_t i = 0; i < computer.key_count; i++)
        if (computer.keys[i].mods == mods && computer.keys[i].key == key)
            return computer.keys[i].id;
    return -1;
}

// ---- the system

struct IdleWatch {
    char nothing;
};
IdleWatch *idle_watch_start(Arena *a) {
    return NEW(a, IdleWatch);
}
void idle_watch_stop(IdleWatch *watch) {
    (void)watch;
}
bool idle_time_ms(IdleWatch *watch, u64 *out) {
    (void)watch;
    mutex_lock(&computer.lock);
    *out = computer.idle_ms;
    mutex_unlock(&computer.lock);
    return true;
}

RunningApps running_apps(Arena *a) {
    RunningApps running = {.processes = {.arena = a}};
    mutex_lock(&computer.lock);
    if (computer.foreground[0]) running.foreground = str_dup(a, computer.foreground);
    mutex_unlock(&computer.lock);
    if (running.foreground) list_push(&running.processes, running.foreground);
    return running;
}
void find_menu_entries(AppList *l) {
    app_list_add(l, "Game", "game");
}

OsDisplay *os_displays(Arena *a, size_t *count) {
    OsDisplay *screen = NEW(a, OsDisplay);
    mutex_lock(&computer.lock);
    *screen = (OsDisplay){
        .id = "a", .name = "Screen", .orientation = computer.degrees, .hdr_supported = true};
    *count = computer.has_screen;
    mutex_unlock(&computer.lock);
    return screen;
}
char *os_monitor_under_cursor(Arena *a) {
    (void)a;
    return NULL;
}
bool os_set_hdr(const char *id, bool on, Err *err) {
    return !on || fail(err, "no HDR on %s", id);
}
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err) {
    (void)id, (void)connector, (void)err;
    mutex_lock(&computer.lock);
    computer.degrees = degrees;
    mutex_unlock(&computer.lock);
    return true;
}
OsThemes os_themes(void) {
    return (OsThemes){0};
}
bool os_set_system_theme(bool light, Err *err) {
    (void)light, (void)err;
    return true;
}
bool os_set_app_theme(bool light, Err *err) {
    (void)light, (void)err;
    return true;
}
bool os_taskbar_autohide(bool *on, Err *err) {
    *on = false;
    return fail(err, "no taskbar");
}
bool os_set_taskbar_autohide(bool on, Err *err) {
    (void)on;
    return fail(err, "no taskbar");
}

// ---- USB: a light bar that takes everything and says nothing

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    mutex_lock(&computer.lock);
    bool is_there = computer.has_lightbar && max && f->vid == LIGHTBAR_VID
                    && f->pid == LIGHTBAR_PID;
    mutex_unlock(&computer.lock);
    if (is_there) *out = (Hid){.path = "lightbar"};
    return is_there;
}
void hid_close(Hid *h) {
    (void)h;
}
static inline bool take_report(void) {
    mutex_lock(&computer.lock);
    computer.lightbar_writes++;
    mutex_unlock(&computer.lock);
    return true;
}
bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return take_report();
}
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return take_report();
}
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return take_report();
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len;
    return fail(err, "nothing to say");
}
void hid_flush(Hid *h) {
    (void)h;
}
int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    (void)h, (void)buf, (void)len, (void)timeout_ms;
    fail(err, "no answer in time");
    return 0;
}

// ---- the gamepad

static struct {
    Mutex lock;
    Cond changed;
    Pad pad;
    bool is_new, is_interrupted;
} gamepad = {.lock = MUTEX_INIT, .changed = COND_INIT};

bool gamepad_open(void) {
    mutex_lock(&gamepad.lock);
    gamepad.is_new = gamepad.is_interrupted = false;
    mutex_unlock(&gamepad.lock);
    return true;
}
void gamepad_close(void) {}
void gamepad_interrupt(void) {
    mutex_lock(&gamepad.lock);
    gamepad.is_interrupted = true;
    cond_signal(&gamepad.changed);
    mutex_unlock(&gamepad.lock);
}
void gamepad_wait(Pad *pad, int timeout_ms) {
    u32 patience = timeout_ms < 0 ? 1000 : (u32)timeout_ms;
    mutex_lock(&gamepad.lock);
    if (!gamepad.is_new && !gamepad.is_interrupted && patience)
        cond_wait(&gamepad.changed, &gamepad.lock, patience);
    gamepad.is_new = false;
    *pad = gamepad.pad;
    mutex_unlock(&gamepad.lock);
}
// Returns when the app has seen it.
static inline void press(Pad pad) {
    enum { PATIENCE_MS = 5000 };
    mutex_lock(&gamepad.lock);
    gamepad.pad = pad;
    gamepad.is_new = true;
    cond_signal(&gamepad.changed);
    mutex_unlock(&gamepad.lock);
    for (int i = 0; i < PATIENCE_MS; i++) {
        mutex_lock(&gamepad.lock);
        bool was_seen = !gamepad.is_new;
        mutex_unlock(&gamepad.lock);
        if (was_seen) return;
        sleep_ms(1);
    }
    CHECK(!"the gamepad was not read");
}

// ---- starting over

static inline void unplug_everything(void) {
    mutex_lock(&wires.lock);
    memset(wires.at, 0, sizeof wires.at);
    wires.hold = false;
    cond_signal(&wires.changed);
    mutex_unlock(&wires.lock);
    mutex_lock(&computer.lock);
    computer.has_lightbar = computer.has_screen = false;
    computer.lightbar_writes = computer.idle_ms = computer.degrees = 0;
    computer.foreground[0] = computer.clipboard[0] = 0;
    mutex_unlock(&computer.lock);
}
