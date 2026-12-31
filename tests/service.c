// The service with its real thread, on monitors and a computer that exist only here. The tests play
// the app: they send requests, and keep what the events say.
//
// The first six are the hard cases of docs/ARCHITECTURE.md.
#include "service/service.h"
#include "base/clock.h"
#include "base/thread.h"
#include "bus/hid.h"
#include "check.h"
#include "monitor/codes.h"
#include "remote/connection.h"
#include "saved/profiles.h"
#include "service/server.h"
#include "system/idle.h"
#include "system/program_list.h"
#include "system/theme.h"
#include <string.h>

// ---- monitors

enum { WIRES = 3 };

struct Ddc {
    // `serial` may be NULL.
    const char *id, *model, *caps, *serial;
    bool is_plugged;
    // The cable is in, but nothing answers.
    bool is_silent;
    bool refuses_writes;
    bool has[256];
    Vcp values[256];
    // What else a write changes. May be NULL.
    void (*firmware)(Ddc *d, u8 code);
    // How often the monitor still reports the old picture mode.
    int late_answers;
    Vcp old_mode;
    // "r10 w10=40 ": what was read and written, in hex and decimal.
    char log[4096];
    size_t log_len;
};

// A message to a monitor that is held up, so that a test can do something in the meantime.
typedef enum { HOLD_NOTHING, HOLD_READS, HOLD_WRITES } Hold;

static struct {
    Mutex lock;
    Cond changed;
    Ddc at[WIRES];
    Hold hold;
    u8 hold_code;
    bool is_holding;
    int searches;
    double sleep_multiplier;
} bus = {.lock = MUTEX_INIT, .changed = COND_INIT};

static Ddc *plug(size_t at, const char *id, const char *model, const char *caps,
                 const char *values) {
    Ddc *d = &bus.at[at];
    mutex_lock(&bus.lock);
    *d = (Ddc){.id = id, .model = model, .caps = caps, .is_plugged = true};
    // "10=40/100": a code in hex with its value and maximum.
    for (char *p = (char *)values; *p; p += strspn(p, " ")) {
        u8 code = (u8)strtoul(p, &p, 16);
        u16 current = (u16)strtoul(p + 1, &p, 0), max = (u16)strtoul(p + 1, &p, 0);
        d->has[code] = true;
        d->values[code] = (Vcp){current, max};
    }
    mutex_unlock(&bus.lock);
    return d;
}

static Ddc *plug_gaming(size_t at, const char *id) {
    return plug(at, id, "XG27ACDMS",
                "(prot(monitor)type(LCD)model(XG27ACDMS)"
                "vcp(10 12 1A 62 DC(00 01 02 04 05) E6 EE(00 01) EF FD(0029)))",
                "10=50/100 12=80/100 1A=100/100 62=30/100 DC=4/10 E6=0/4 EE=0/1 EF=0xB1/0x0217 "
                "FD=0x0029/0x0029");
}

static void write_log(Ddc *d, const char *text) {
    size_t len = strlen(text);
    if (d->log_len + len >= sizeof d->log) return;
    memcpy(d->log + d->log_len, text, len + 1);
    d->log_len += len;
}

// With the lock held, which it gives up while it waits.
static void wait_while_held(Hold what, u8 code) {
    while (bus.hold == what && bus.hold_code == code) {
        bus.is_holding = true;
        cond_wait(&bus.changed, &bus.lock, 20);
    }
    bus.is_holding = false;
}

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    char text[8];
    snprintf(text, sizeof text, "r%02X ", code);
    mutex_lock(&bus.lock);
    write_log(d, text);
    wait_while_held(HOLD_READS, code);
    bool is_there = d->is_plugged && !d->is_silent, ok = is_there && d->has[code];
    *out = d->values[code];
    if (code == VCP_MODE && d->late_answers) {
        d->late_answers--;
        *out = d->old_mode;
    }
    mutex_unlock(&bus.lock);
    return ok || (is_there ? fail(err, "0x%02X unsupported", code) : fail(err, "no answer"));
}

bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    char text[16];
    snprintf(text, sizeof text, "w%02X=%u ", code, value);
    mutex_lock(&bus.lock);
    write_log(d, text);
    wait_while_held(HOLD_WRITES, code);
    bool ok = d->is_plugged && !d->is_silent && !d->refuses_writes && d->has[code];
    if (ok) {
        if (code == VCP_MODE) d->old_mode = d->values[code];
        d->values[code].current = value;
        if (d->firmware) d->firmware(d, code);
    }
    mutex_unlock(&bus.lock);
    return ok || fail(err, "the monitor refused");
}

char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    mutex_lock(&bus.lock);
    bool ok = d->is_plugged && !d->is_silent;
    mutex_unlock(&bus.lock);
    if (!ok) fail(err, "no answer");
    return ok ? str_dup(a, d->caps) : NULL;
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    Display *list = NEW_ARRAY(a, Display, WIRES);
    *count = 0;
    mutex_lock(&bus.lock);
    bus.searches++;
    bus.sleep_multiplier = options->sleep_multiplier;
    for (size_t i = 0; i < WIRES; i++) {
        Ddc *d = &bus.at[i];
        if (!d->is_plugged) continue;
        Display *found = &list[(*count)++];
        *found = (Display){.ddc = d, .id = str_dup(a, d->id), .has_edid = true};
        found->edid = (Edid){.manufacturer = "AUS", .has_name = true};
        copy_text(found->edid.name, sizeof found->edid.name, d->model);
        found->edid.has_serial = d->serial;
        if (d->serial) copy_text(found->edid.serial, sizeof found->edid.serial, d->serial);
    }
    mutex_unlock(&bus.lock);
    return list;
}
char *ddc_hint(Arena *a) {
    return str_dup(a, "Turn on DDC/CI in the monitor's menu");
}
// Only the service's thread changes and asks for this.
bool ddc_is_silent(const Ddc *d) {
    return !d->is_plugged || d->is_silent;
}
void ddc_set_sleep_multiplier(UNUSED Ddc *d, double multiplier) {
    mutex_lock(&bus.lock);
    bus.sleep_multiplier = multiplier;
    mutex_unlock(&bus.lock);
}
void ddc_close(UNUSED Ddc *d) {}

static void set_flag(bool *flag, bool on) {
    mutex_lock(&bus.lock);
    *flag = on;
    mutex_unlock(&bus.lock);
}
static u16 value_on(Ddc *d, u8 code) {
    mutex_lock(&bus.lock);
    u16 value = d->values[code].current;
    mutex_unlock(&bus.lock);
    return value;
}

static void hold(Hold what, u8 code) {
    mutex_lock(&bus.lock);
    bus.hold = what;
    bus.hold_code = code;
    cond_signal(&bus.changed);
    mutex_unlock(&bus.lock);
}
static bool is_holding(void) {
    mutex_lock(&bus.lock);
    bool holding = bus.is_holding;
    mutex_unlock(&bus.lock);
    return holding;
}

static void forget_log(Ddc *d) {
    mutex_lock(&bus.lock);
    d->log_len = 0;
    d->log[0] = 0;
    mutex_unlock(&bus.lock);
}
static bool log_has(Ddc *d, const char *what) {
    mutex_lock(&bus.lock);
    bool found = strstr(d->log, what);
    mutex_unlock(&bus.lock);
    return found;
}
#define CHECK_LOG(ddc, want) check_log(__LINE__, ddc, want)
static void check_log(int line, Ddc *d, const char *want) {
    char log[sizeof d->log];
    mutex_lock(&bus.lock);
    memcpy(log, d->log, sizeof log);
    if (d->log_len) log[d->log_len - 1] = 0;
    mutex_unlock(&bus.lock);
    check_text(__FILE__, line, log, want);
}

// ---- the computer

static struct {
    Mutex lock;
    bool has_second_display;
    char foreground[32];
    u64 idle_ms;
} pc = {.lock = MUTEX_INIT};

static void set_foreground(const char *program) {
    mutex_lock(&pc.lock);
    copy_text(pc.foreground, sizeof pc.foreground, program);
    mutex_unlock(&pc.lock);
}

static void set_idle(u64 ms) {
    mutex_lock(&pc.lock);
    pc.idle_ms = ms;
    mutex_unlock(&pc.lock);
}

// The tests look for events by themselves.
static void wake_nobody(void) {}

OsDisplay *os_displays(Arena *a, size_t *count) {
    OsDisplay *list = NEW_ARRAY(a, OsDisplay, 2);
    list[0] = (OsDisplay){.id = "a", .name = "A", .width = 2560, .height = 1440};
    list[1] = (OsDisplay){.id = "b", .name = "B", .width = 2560, .height = 1440};
    mutex_lock(&pc.lock);
    *count = pc.has_second_display ? 2 : 1;
    mutex_unlock(&pc.lock);
    return list;
}
char *os_monitor_under_cursor(Arena *a) {
    return str_dup(a, "B#1");
}
bool os_set_hdr(UNUSED const char *id, UNUSED bool on, Err *err) {
    return fail(err, "no HDR here");
}
bool os_rotate(UNUSED const char *id, UNUSED const char *connector, UNUSED u16 degrees,
               UNUSED Err *err) {
    return true;
}

OsThemes os_themes(void) {
    return (OsThemes){0};
}
bool os_set_system_theme(UNUSED bool light, UNUSED Err *err) {
    return true;
}
bool os_set_app_theme(UNUSED bool light, UNUSED Err *err) {
    return true;
}
bool os_taskbar_autohide(UNUSED bool *on, UNUSED Err *err) {
    return false;
}
bool os_set_taskbar_autohide(UNUSED bool on, Err *err) {
    return fail(err, "no taskbar");
}

struct IdleWatch {
    char unused;
};
IdleWatch *idle_watch_start(Arena *a) {
    return NEW(a, IdleWatch);
}
void idle_watch_stop(UNUSED IdleWatch *watch) {}
bool idle_time_ms(UNUSED IdleWatch *watch, u64 *out) {
    mutex_lock(&pc.lock);
    *out = pc.idle_ms;
    mutex_unlock(&pc.lock);
    return true;
}

RunningApps running_apps(Arena *a) {
    RunningApps running = {.processes = {.arena = a}};
    mutex_lock(&pc.lock);
    if (*pc.foreground) running.foreground = str_dup(a, pc.foreground);
    mutex_unlock(&pc.lock);
    if (running.foreground) list_push(&running.processes, running.foreground);
    return running;
}
void find_menu_entries(AppList *l) {
    app_list_add(l, "Game", "game");
}

size_t hid_find(UNUSED const HidFilter *f, UNUSED Hid *out, UNUSED size_t max) {
    return 0;
}
void hid_close(UNUSED Hid *h) {}
bool hid_write(UNUSED Hid *h, UNUSED const u8 *report, UNUSED size_t len, Err *err) {
    return fail(err, "no device");
}
bool hid_set_output(UNUSED Hid *h, UNUSED const u8 *report, UNUSED size_t len, Err *err) {
    return fail(err, "no device");
}
int hid_read(UNUSED Hid *h, UNUSED u8 *buf, UNUSED size_t len, UNUSED u32 timeout_ms, Err *err) {
    fail(err, "no device");
    return -1;
}
void hid_flush(UNUSED Hid *h) {}
bool hid_set_feature(UNUSED Hid *h, UNUSED const u8 *report, UNUSED size_t len, Err *err) {
    return fail(err, "no device");
}
bool hid_get_feature(UNUSED Hid *h, UNUSED u8 *report, UNUSED size_t len, Err *err) {
    return fail(err, "no device");
}

// ---- the app

// What the events have said so far.
static struct {
    size_t seen[EVENT_MENU_KEYS + 1];
    size_t monitor_count;
    MonitorHandle handles[WIRES];
    SettingState states[WIRES][SETTING_COUNT];
    // A value was told that is not the one "Revert" goes back to.
    bool saw_change;
    bool is_comparing[WIRES];
    // The last one that was done, and the requests the service had seen then.
    SettingId done;
    u32 done_answers;
    // Of the last EVENT_SETTINGS.
    size_t row_count;
    // Of the last one for a new picture mode.
    size_t new_mode_rows;
    Group new_mode_last_group;
    char message[256], hint[128];
    bool is_error;
    size_t errors;
    bool is_dimmed;
} app;

static void take_settings(const Event *e) {
    size_t count = e->settings.count;
    if (e->settings.is_all) memset(app.states[e->monitor], 0, sizeof app.states[0]);
    for (size_t i = 0; i < count; i++) {
        const SettingState *s = &e->settings.at[i];
        app.states[e->monitor][s->setting->id] = *s;
        app.saw_change |= s->has_base && s->base != s->now.value;
    }
    app.row_count = count;
    if (!e->settings.is_new_mode) return;
    app.new_mode_rows = count;
    app.new_mode_last_group = setting_group(e->settings.at[count - 1].setting->id);
}

static void take_event(const Event *e) {
    app.seen[e->kind]++;
    switch (e->kind) {
    case EVENT_MONITORS:
        app.monitor_count = e->monitors.count;
        for (size_t i = 0; i < e->monitors.count; i++)
            app.handles[i] = e->monitors.at[i].handle;
        break;
    case EVENT_SETTINGS: take_settings(e); break;
    case EVENT_EDIT_DONE:
        app.done = e->edit_done.id;
        app.done_answers = e->answers;
        break;
    case EVENT_COMPARING: app.is_comparing[e->monitor] = e->comparing.on; break;
    case EVENT_LOST: copy_text(app.hint, sizeof app.hint, e->lost.hint); break;
    case EVENT_MESSAGE:
        copy_text(app.message, sizeof app.message, e->message.text);
        app.is_error = e->message.is_error;
        app.errors += app.is_error;
        break;
    case EVENT_IDLE_DIMMED: app.is_dimmed = e->idle_dimmed.on; break;
    default: break;
    }
}

static void take_events(void) {
    Event e;
    while (event_take(&e)) {
        take_event(&e);
        arena_release(&e.arena);
    }
}

#define WAIT_UNTIL(condition)                                            \
    do {                                                                 \
        u64 latest = now_ms() + 10000;                                   \
        while (take_events(), !(condition) && now_ms() < latest)         \
            sleep_ms(1);                                                 \
        check(__FILE__, __LINE__, condition, "waited for: " #condition); \
    } while (0)

static u16 shown(MonitorHandle h, SettingId id) {
    return app.states[h][id].now.value;
}
static bool is_changed(MonitorHandle h, SettingId id) {
    const SettingState *s = &app.states[h][id];
    return s->has_base && s->base != s->now.value;
}

static u32 send_edit(MonitorHandle h, SettingId id, i32 value, bool keep) {
    Request r = {.kind = REQUEST_EDIT, .monitor = h};
    r.edit.edit = (Edit){.id = id, .amount = value};
    r.edit.keep = keep;
    return request_send(r);
}
static void send_plain(RequestKind kind, MonitorHandle h) {
    request_send((Request){.kind = kind, .monitor = h});
}
static void send_named(RequestKind kind, MonitorHandle h, const char *name) {
    Request r = {.kind = kind, .monitor = h};
    r.profile.name = str_dup(&r.arena, name);
    request_send(r);
}

// Until everything that was sent before has been carried out.
static void wait_for_service(void) {
    size_t before = app.seen[EVENT_PROGRAMS];
    send_plain(REQUEST_LIST_PROGRAMS, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_PROGRAMS] > before);
}

static Preferences preferences;

static void open_test(void) {
    preferences = preferences_defaults();
    preferences.auto_check_updates = false;
    preferences.program_poll_ms = PROGRAM_POLL_MIN_MS;
    memset(&app, 0, sizeof app);
}
// Until the monitors were read and the rest was started.
static void start(bool list_missing) {
    service_start(&preferences, list_missing, wake_nobody);
    WAIT_UNTIL(app.seen[EVENT_DIAL]);
    wait_for_service();
    for (size_t i = 0; i < WIRES; i++)
        forget_log(&bus.at[i]);
}
static void close_test(void) {
    hold(HOLD_NOTHING, 0);
    CHECK(service_stop(10000));
    take_events();
    memset(bus.at, 0, sizeof bus.at);
    bus.searches = 0;
    pc.has_second_display = false;
    pc.foreground[0] = 0;
    pc.idle_ms = 0;
    caps_cache_clear();
}

// ---- the hard cases

static void test_dragging_a_slider(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    hold(HOLD_WRITES, VCP_BRIGHTNESS);
    send_edit(0, SETTING_BRIGHTNESS, 1, false);
    WAIT_UNTIL(is_holding());
    u32 last = 0;
    for (i32 value = 2; value <= 40; value++)
        last = send_edit(0, SETTING_BRIGHTNESS, value, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.done_answers == last);
    CHECK(app.done == SETTING_BRIGHTNESS && app.seen[EVENT_EDIT_DONE] == 2);
    // Every other value was replaced, and the app knows the new one without another look.
    CHECK_LOG(a, "w10=1 w10=40");
    close_test();
}

static void change_brightness_with_mode(Ddc *d, u8 code) {
    if (code != VCP_MODE) return;
    d->values[VCP_BRIGHTNESS].current = d->values[VCP_MODE].current == 5 ? 70 : 20;
    d->late_answers = 2;
}

static void test_changing_the_picture_mode(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    a->firmware = change_brightness_with_mode;
    start(false);
    send_edit(0, SETTING_MODE, 5, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 1);
    // The code also has the colour space, so it is read first. Afterwards the mode is asked for
    // until it is the new one. Settings that are not about the picture are left alone.
    CHECK_LOG(a, "rDC wDC=5 rDC rDC rDC r10 r12 rE6 r1A r14 rFD rEE");
    CHECK(app.new_mode_rows > 2 && app.new_mode_last_group == GROUP_PICTURE);
    CHECK(shown(0, SETTING_MODE) == 5 && shown(0, SETTING_BRIGHTNESS) == 70);
    CHECK(is_changed(0, SETTING_MODE) && is_changed(0, SETTING_BRIGHTNESS));

    // Another mode while this one is read back: the rest of it is of no interest.
    forget_log(a);
    hold(HOLD_READS, VCP_CONTRAST);
    send_edit(0, SETTING_MODE, 2, false);
    WAIT_UNTIL(is_holding());
    send_edit(0, SETTING_MODE, 1, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    CHECK_LOG(a, "rDC wDC=2 rDC rDC rDC r10 r12 "
                 "rDC wDC=1 rDC rDC rDC r10 r12 rE6 r1A r14 rFD rEE");
    CHECK(shown(0, SETTING_MODE) == 1);
    close_test();
}

static void bring_values_with_mode(Ddc *d, u8 code) {
    if (code != VCP_MODE) return;
    d->values[VCP_BRIGHTNESS].current = 70;
    d->values[VCP_CONTRAST].current = 10 + d->values[VCP_MODE].current;
    d->late_answers = 2;
}

// A change that waits makes the program go on before it has read what the mode brought.
static void test_what_a_mode_brought_is_read_later(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    a->firmware = bring_values_with_mode;
    start(false);
    hold(HOLD_READS, VCP_BRIGHTNESS);
    send_edit(0, SETTING_MODE, 5, false);
    WAIT_UNTIL(is_holding());
    send_edit(0, SETTING_BLUE_LIGHT, 2, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 2 && shown(0, SETTING_CONTRAST) == 15);
    // Nothing twice but the brightness, which the blue light may have moved as well.
    CHECK_LOG(a, "rDC wDC=5 rDC rDC rDC r10 rE6 wE6=2 r10 rE6 r1A r14 r12 rFD rEE");
    CHECK(shown(0, SETTING_BRIGHTNESS) == 70 && shown(0, SETTING_BLUE_LIGHT) == 2);

    // Before the monitor reports the mode, everything that it says is old.
    forget_log(a);
    hold(HOLD_WRITES, VCP_MODE);
    send_edit(0, SETTING_MODE, 2, false);
    WAIT_UNTIL(is_holding());
    hold(HOLD_READS, VCP_MODE);
    WAIT_UNTIL(log_has(a, "wDC=2 rDC "));
    send_edit(0, SETTING_BLUE_LIGHT, 1, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 4 && shown(0, SETTING_CONTRAST) == 12);
    CHECK(shown(0, SETTING_MODE) == 2 && !app.seen[EVENT_LOST]);

    // The profile that waited is not there.
    hold(HOLD_READS, VCP_BRIGHTNESS);
    send_edit(0, SETTING_MODE, 4, false);
    WAIT_UNTIL(is_holding());
    send_named(REQUEST_APPLY_PROFILE, 0, "None");
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(shown(0, SETTING_CONTRAST) == 14 && shown(0, SETTING_MODE) == 4);
    close_test();
}

static void test_a_monitor_stops_answering(void) {
    open_test();
    pc.has_second_display = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start(false);
    CHECK(app.monitor_count == 2 && app.handles[0] == 0 && app.handles[1] == 1);
    send_plain(REQUEST_CHECK_DISPLAYS, NO_MONITOR);
    wait_for_service();
    int searches = bus.searches;

    // It is looked for once more, and then shown as lost.
    set_flag(&a->is_silent, true);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(app.seen[EVENT_LOST] == 1);
    CHECK_TEXT(app.message, "Lost connection to XG27ACDMS. Looking for monitors again…");
    CHECK(app.is_error);
    CHECK_TEXT(app.hint, "Turn on DDC/CI in the monitor's menu");
    CHECK(app.seen[EVENT_MONITORS] == 2 && app.seen[EVENT_EDIT_DONE] == 1);
    wait_for_service();
    CHECK(bus.searches == searches + 1);

    // It comes back under the same handle, and the other one is not read again.
    set_flag(&a->is_silent, false);
    forget_log(b);
    size_t told = app.seen[EVENT_SETTINGS];
    send_plain(REQUEST_CHECK_DISPLAYS, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_SETTINGS] == told + 1);
    CHECK(shown(0, SETTING_BRIGHTNESS) == 50 && app.seen[EVENT_MONITORS] == 2);
    CHECK_LOG(b, "");

    // While it is gone, a request for it does nothing.
    set_flag(&a->is_plugged, false);
    pc.has_second_display = false;
    send_plain(REQUEST_CHECK_DISPLAYS, NO_MONITOR);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 2);
    CHECK(app.monitor_count == 1 && app.handles[0] == 1);
    set_flag(&a->is_plugged, true);
    send_plain(REQUEST_FIND_MONITORS, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_MONITORS] == 4);
    CHECK(app.monitor_count == 2 && app.handles[0] == 0 && app.handles[1] == 1);
    close_test();
}

static struct {
    const Query *query;
    // NULL when there was none.
    Json *json;
    Arena arena;
} tool;

static void ask_as_tool(UNUSED void *arg) {
    const Json *question = query_json(&tool.arena, tool.query);
    ipc_request(&tool.arena, question, 10000, &tool.json);
}

static void test_the_tool_is_used_while_the_app_runs(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    server_start();
    hold(HOLD_WRITES, VCP_BRIGHTNESS);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(is_holding());
    Query query = {.kind = QUERY_SET, .set = {.key = "contrast", .value = "60"}};
    tool.query = &query;
    Thread thread;
    CHECK(thread_start(&thread, ask_as_tool, NULL));
    WAIT_UNTIL(request_peek(&(Request){0}));
    hold(HOLD_NOTHING, 0);
    thread_join(thread);

    // It waited for its turn.
    WAIT_UNTIL(shown(0, SETTING_CONTRAST) == 60);
    CHECK_LOG(a, "w10=10 w12=60 r12");
    Answer answer;
    CHECK(answer_from_json(&tool.arena, tool.json, QUERY_SET, &answer, NULL) == REPLY_ANSWERS);
    // What the tool did is no change that the app would ask about, not even for a moment.
    CHECK(app.states[0][SETTING_CONTRAST].base == 60 && !app.saw_change);
    arena_release(&tool.arena);
    server_stop();
    close_test();
}

static void save_test_profile(const char *name, u16 mode, u16 brightness) {
    Arena t = {0};
    Snapshot values = {0};
    snapshot_put(&values, VCP_MODE, mode);
    snapshot_put(&values, VCP_BRIGHTNESS, brightness);
    Model model = model_from_name("XG27ACDMS");
    Profile p = profile_from(name, &model, &values);
    CHECK(profile_save(&t, &p, NULL));
    arena_release(&t);
}

static void send_program_rules(void) {
    Request r = {.kind = REQUEST_PROGRAM_RULES};
    ProgramRule *rule = NEW(&r.arena, ProgramRule);
    *rule = (ProgramRule){.id = "rule-1", .name = "Game", .process = "game", .profile = "Night"};
    rule->mode = KEEP_MODE;
    rule->enabled = true;
    r.program_rules = (ProgramRules){.enabled = true, .poll_ms = 500, .at = rule, .count = 1};
    r.program_rules.default_mode = KEEP_MODE;
    request_send(r);
}

static void test_a_program_rule_applies_a_profile(void) {
    open_test();
    save_test_profile("Night", 5, 33);
    Ddc *a = plug_gaming(0, "a");
    start(false);
    set_foreground("game");
    send_program_rules();
    WAIT_UNTIL(app.states[0][SETTING_BRIGHTNESS].base == 33);
    CHECK_TEXT(app.message, "Applied profile \"Night\"");
    CHECK(value_on(a, VCP_MODE) == 5 && value_on(a, VCP_BRIGHTNESS) == 33);
    CHECK(shown(0, SETTING_MODE) == 5 && !is_changed(0, SETTING_MODE));
    CHECK(!is_changed(0, SETTING_BRIGHTNESS));

    // It is applied once, and not again while the same program is in front.
    forget_log(a);
    sleep_ms(1200);
    CHECK_LOG(a, "");
    close_test();
}

static void test_quitting_with_revert(void) {
    open_test();
    pc.has_second_display = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    send_edit(1, SETTING_CONTRAST, 20, false);
    // What is plugged in and how loud it is are no part of it.
    send_edit(1, SETTING_VOLUME, 5, false);
    send_plain(REQUEST_REVERT_AND_QUIT, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_READY_TO_QUIT] == 1);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && value_on(b, VCP_CONTRAST) == 80);
    CHECK(value_on(b, VCP_VOLUME) == 5);
    // Only what differs is written, going by what the monitor says now.
    CHECK_LOG(a, "w10=10 rDC rE6 w10=50 r12 r1A rEE rFD");
    close_test();
}

// ---- something fails, and then works again

static void find_monitors_again(void) {
    size_t told = app.seen[EVENT_SETTINGS];
    send_plain(REQUEST_FIND_MONITORS, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_SETTINGS] > told);
}

static void test_what_was_changed_outlives_a_search(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    a->serial = "one";
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    wait_for_service();
    find_monitors_again();
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 50 && is_changed(0, SETTING_BRIGHTNESS));

    // Also while the app shows the saved values.
    Request compare = {.kind = REQUEST_COMPARE, .monitor = 0, .compare.on = true};
    request_send(compare);
    WAIT_UNTIL(app.is_comparing[0]);
    size_t told = app.seen[EVENT_COMPARING];
    find_monitors_again();
    CHECK(app.seen[EVENT_COMPARING] == told + 1 && app.is_comparing[0]);
    compare.compare.on = false;
    request_send(compare);
    WAIT_UNTIL(!app.is_comparing[0]);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 10);
    send_plain(REQUEST_REVERT, 0);
    wait_for_service();
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50);

    // Another one of the same model at the same connector has its own.
    mutex_lock(&bus.lock);
    a->serial = "two";
    a->values[VCP_BRIGHTNESS].current = 70;
    mutex_unlock(&bus.lock);
    find_monitors_again();
    CHECK(app.monitor_count == 1 && app.handles[0] == 1);
    CHECK(app.states[1][SETTING_BRIGHTNESS].base == 70);
    close_test();
}

static void test_a_monitor_sleeps_when_it_should_be_bright_again(void) {
    open_test();
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 5;
    Ddc *a = plug_gaming(0, "a");
    start(false);
    set_idle(60000);
    WAIT_UNTIL(app.is_dimmed);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 5);
    set_flag(&a->is_silent, true);
    forget_log(a);
    set_idle(0);
    WAIT_UNTIL(log_has(a, "w10=50 "));
    wait_for_service();
    CHECK(app.is_dimmed && !app.errors);
    set_flag(&a->is_silent, false);
    WAIT_UNTIL(!app.is_dimmed);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && shown(0, SETTING_BRIGHTNESS) == 50);
    close_test();
}

static Ddc *start_dimmed(void) {
    open_test();
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 5;
    Ddc *a = plug_gaming(0, "a");
    start(false);
    set_idle(60000);
    WAIT_UNTIL(app.is_dimmed);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 5);
    return a;
}

static void test_a_monitor_is_gone_when_it_should_be_bright_again(void) {
    Ddc *a = start_dimmed();
    set_flag(&a->is_plugged, false);
    send_plain(REQUEST_FIND_MONITORS, NO_MONITOR);
    wait_for_service();
    set_idle(0);
    WAIT_UNTIL(!app.is_dimmed);
    set_flag(&a->is_plugged, true);
    send_plain(REQUEST_FIND_MONITORS, NO_MONITOR);
    WAIT_UNTIL(value_on(a, VCP_BRIGHTNESS) == 50);
    WAIT_UNTIL(shown(0, SETTING_BRIGHTNESS) == 50);
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 50);
    close_test();
}

// Back before the timer has noticed.
static void test_changes_while_dimmed(void) {
    Ddc *a = start_dimmed();
    set_idle(0);
    send_edit(0, SETTING_BRIGHTNESS, 70, true);
    wait_for_service();
    CHECK(!app.is_dimmed && value_on(a, VCP_BRIGHTNESS) == 70);
    sleep_ms(2300);
    wait_for_service();
    CHECK(value_on(a, VCP_BRIGHTNESS) == 70 && !is_changed(0, SETTING_BRIGHTNESS));
    close_test();

    // What is kept with a new mode is not the dim brightness.
    a = start_dimmed();
    send_edit(0, SETTING_MODE, 5, true);
    wait_for_service();
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 50);
    // Still nobody there.
    WAIT_UNTIL(app.is_dimmed);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 5);
    close_test();
}

static void test_a_rule_while_dimmed(void) {
    save_test_profile("Night", 5, 33);
    Ddc *a = start_dimmed();
    set_foreground("game");
    send_program_rules();
    WAIT_UNTIL(app.states[0][SETTING_BRIGHTNESS].base == 33);
    wait_for_service();
    CHECK(app.is_dimmed && value_on(a, VCP_BRIGHTNESS) == 5 && value_on(a, VCP_MODE) == 5);
    set_idle(0);
    WAIT_UNTIL(!app.is_dimmed);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 33 && !is_changed(0, SETTING_BRIGHTNESS));
    close_test();
}

static void send_schedule(i32 brightness, const char *monitor) {
    Request r = {.kind = REQUEST_SCHEDULE};
    ScheduleEntry *entry = NEW(&r.arena, ScheduleEntry);
    *entry = (ScheduleEntry){.id = "e", .name = "All day", .brightness = brightness};
    entry->enabled = true;
    r.schedule = (Schedule){.enabled = brightness >= 0, .at = entry, .count = brightness >= 0};
    r.schedule.monitor = str_dup(&r.arena, monitor);
    request_send(r);
}

static void test_a_rule_for_monitors_of_the_same_model(void) {
    open_test();
    preferences.mode_sync = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start(false);
    send_schedule(30, "all");
    WAIT_UNTIL(app.seen[EVENT_SCHEDULE] == 3);
    // Once each, and not once more as a copy of the other.
    CHECK_LOG(a, "w10=30 r10");
    CHECK_LOG(b, "w10=30 r10");
    send_schedule(-1, NULL);
    wait_for_service();
    close_test();
}

static void test_a_rule_for_a_monitor_that_sleeps(void) {
    open_test();
    save_test_profile("Night", 5, 33);
    Ddc *a = plug_gaming(0, "a");
    start(false);
    set_flag(&a->is_silent, true);
    set_foreground("game");
    send_program_rules();
    WAIT_UNTIL(app.seen[EVENT_LOST] == 1);
    CHECK(app.errors == 1 && str_starts(app.message, "Couldn't apply profile \"Night\": "));
    set_flag(&a->is_silent, false);
    WAIT_UNTIL(app.states[0][SETTING_BRIGHTNESS].base == 33);
    CHECK(value_on(a, VCP_MODE) == 5 && app.errors == 1);
    CHECK_TEXT(app.message, "Applied profile \"Night\"");
    // Undone by hand after that, it stays undone.
    send_edit(0, SETTING_BRIGHTNESS, 60, false);
    wait_for_service();
    sleep_ms(2500);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 60);
    close_test();
}

static void test_a_rule_that_is_refused(void) {
    open_test();
    save_test_profile("Night", 5, 33);
    Ddc *a = plug_gaming(0, "a");
    a->refuses_writes = true;
    start(false);
    set_foreground("game");
    send_program_rules();
    WAIT_UNTIL(app.errors == 1);
    forget_log(a);
    WAIT_UNTIL(log_has(a, "wDC=5 "));
    wait_for_service();
    CHECK(app.errors == 1 && app.monitor_count == 1);
    set_flag(&a->refuses_writes, false);
    WAIT_UNTIL(app.states[0][SETTING_BRIGHTNESS].base == 33);
    close_test();
}

static void refuse_after_mode(Ddc *d, u8 code) {
    if (code == VCP_MODE) d->refuses_writes = true;
}

static void test_half_a_profile(void) {
    open_test();
    save_test_profile("Night", 5, 33);
    Ddc *a = plug_gaming(0, "a");
    a->firmware = refuse_after_mode;
    start(false);
    send_named(REQUEST_APPLY_PROFILE, 0, "Night");
    WAIT_UNTIL(app.errors == 1);
    wait_for_service();
    // The app shows what the monitor has now, and "Revert" still knows what it had.
    CHECK(shown(0, SETTING_MODE) == 5 && app.states[0][SETTING_MODE].base == 4);
    CHECK(shown(0, SETTING_BRIGHTNESS) == 50);
    set_flag(&a->refuses_writes, false);
    a->firmware = NULL;
    send_plain(REQUEST_REVERT, 0);
    wait_for_service();
    CHECK(value_on(a, VCP_MODE) == 4 && shown(0, SETTING_MODE) == 4);
    // Without the profile nothing was written, so there is nothing to look at.
    forget_log(a);
    send_named(REQUEST_APPLY_PROFILE, 0, "None");
    wait_for_service();
    CHECK_LOG(a, "");
    close_test();
}

// The monitor's own buttons may have changed what was read long ago.
static void test_values_that_the_program_did_not_see(void) {
    open_test();
    save_test_profile("Day", 4, 50);
    Ddc *a = plug_gaming(0, "a");
    start(false);
    a->values[VCP_BRIGHTNESS].current = 20;
    send_named(REQUEST_APPLY_PROFILE, 0, "Day");
    wait_for_service();
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && strstr(app.message, "Applied profile"));
    a->values[VCP_BRIGHTNESS].current = 25;
    send_plain(REQUEST_REVERT, 0);
    wait_for_service();
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && !app.is_error);
    a->values[VCP_BRIGHTNESS].current = 25;
    send_plain(REQUEST_REVERT_AND_QUIT, NO_MONITOR);
    WAIT_UNTIL(app.seen[EVENT_READY_TO_QUIT] == 1);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50);
    close_test();
}

static void test_other_pauses_on_the_bus(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    wait_for_service();
    forget_log(a);
    int searches = bus.searches;
    Request r = {.kind = REQUEST_PREFERENCES, .preferences = preferences};
    r.preferences.sleep_multiplier = 2;
    request_send(r);
    wait_for_service();
    CHECK(bus.sleep_multiplier == 2 && bus.searches == searches);
    CHECK_LOG(a, "");
    CHECK(app.seen[EVENT_MONITORS] == 1);
    close_test();
}

// ---- which requests replace others

// Takes all that wait, as "brightness=2 stop ".
static const char *waiting(Arena *a) {
    const char *text = "";
    Request r;
    while (request_take(&r, 0)) {
        Edit e = r.edit.edit;
        text = r.kind == REQUEST_EDIT
                   ? str_fmt(a, "%s%d:%s%s%d ", text, r.monitor, setting_key(e.id),
                             e.kind == EDIT_STEP ? "+=" : "=", e.amount)
                   : str_fmt(a, "%s#%d ", text, r.kind);
        arena_release(&r.arena);
    }
    return text;
}
static u32 send_step(i32 by, bool keep) {
    Request r = {.kind = REQUEST_EDIT};
    r.edit.edit = (Edit){.id = SETTING_BRIGHTNESS, .kind = EDIT_STEP, .amount = by};
    r.edit.keep = keep;
    return request_send(r);
}

static void test_newer_edits_replace_older_ones(void) {
    Arena t = {0};
    channel_open(wake_nobody);
    send_edit(0, SETTING_BRIGHTNESS, 1, false);
    send_edit(0, SETTING_CONTRAST, 1, false);
    send_edit(1, SETTING_BRIGHTNESS, 1, false);
    send_edit(0, SETTING_BRIGHTNESS, 2, false);
    CHECK_TEXT(waiting(&t), "0:contrast=1 1:brightness=1 0:brightness=2 ");

    // Not across something that depends on the order.
    send_edit(0, SETTING_BRIGHTNESS, 1, false);
    send_edit(0, SETTING_MODE, 4, false);
    send_edit(0, SETTING_MODE, 5, false);
    send_edit(0, SETTING_BRIGHTNESS, 2, false);
    send_edit(0, SETTING_MODE, 4, false);
    CHECK_TEXT(waiting(&t), "0:brightness=1 0:mode=5 0:brightness=2 0:mode=4 ");
    static const RequestKind BARRIERS[] = {
        REQUEST_FIND_MONITORS, REQUEST_READ,          REQUEST_KEEP,
        REQUEST_REVERT,        REQUEST_COMPARE,       REQUEST_SHORTCUT,
        REQUEST_MENU_KEY,      REQUEST_APPLY_PROFILE, REQUEST_LIGHTBAR_POWER,
    };
    for (size_t i = 0; i < COUNT(BARRIERS); i++) {
        send_edit(0, SETTING_BRIGHTNESS, 1, false);
        send_plain(BARRIERS[i], 0);
        send_edit(0, SETTING_BRIGHTNESS, 2, false);
        const char *want = str_fmt(&t, "0:brightness=1 #%d 0:brightness=2 ", BARRIERS[i]);
        CHECK_TEXT(waiting(&t), want);
    }

    // Those that are kept, and presses of keys, each count.
    send_edit(0, SETTING_CONTRAST, 1, true);
    send_edit(0, SETTING_CONTRAST, 2, true);
    send_edit(0, SETTING_CONTRAST, 3, false);
    send_edit(0, SETTING_OSD_KEYS, 1, false);
    send_edit(0, SETTING_OSD_KEYS, 1, false);
    CHECK_TEXT(waiting(&t), "0:contrast=1 0:contrast=2 0:contrast=3 0:osd=1 0:osd=1 ");
    channel_close();
    arena_release(&t);
}

static void test_other_requests_in_the_queue(void) {
    Arena t = {0};
    channel_open(wake_nobody);
    send_step(5, true);
    u32 last = send_step(-7, true);
    Request r;
    CHECK(request_peek(&r) && r.number == last && !request_take_if(last + 1, &r));
    CHECK_TEXT(waiting(&t), "0:brightness+=-2 ");
    send_step(5, true);
    send_step(5, false);
    send_edit(0, SETTING_CONTRAST, 1, false);
    send_step(5, false);
    CHECK_TEXT(waiting(&t), "0:brightness+=5 0:brightness+=5 0:contrast=1 0:brightness+=5 ");

    send_plain(REQUEST_LIGHTBAR_BRIGHTNESS, NO_MONITOR);
    send_plain(REQUEST_LIGHTBAR_GLOW, NO_MONITOR);
    send_plain(REQUEST_LIGHTBAR_FRONT, NO_MONITOR);
    send_plain(REQUEST_PREFERENCES, NO_MONITOR);
    send_plain(REQUEST_LIGHTBAR_GLOW, NO_MONITOR);
    send_plain(REQUEST_PREFERENCES, NO_MONITOR);
    CHECK_TEXT(waiting(&t), str_fmt(&t, "#%d #%d #%d ", REQUEST_LIGHTBAR_FRONT,
                                    REQUEST_LIGHTBAR_GLOW, REQUEST_PREFERENCES));
    // The brightness alone does not make up for the colour.
    send_plain(REQUEST_LIGHTBAR_FRONT, NO_MONITOR);
    send_plain(REQUEST_LIGHTBAR_BRIGHTNESS, NO_MONITOR);
    send_plain(REQUEST_LIGHTBAR_BRIGHTNESS, NO_MONITOR);
    CHECK_TEXT(waiting(&t),
               str_fmt(&t, "#%d #%d ", REQUEST_LIGHTBAR_FRONT, REQUEST_LIGHTBAR_BRIGHTNESS));
    channel_close();
    CHECK(!send_edit(0, SETTING_BRIGHTNESS, 1, false) && !request_take(&r, 0));
    arena_release(&t);
}

static void test_what_waits(void) {
    static const SettingId INTERRUPT[] = {SETTING_MODE, SETTING_COLOR_SPACE, SETTING_COLOR_TEMP,
                                          SETTING_BLUE_LIGHT, SETTING_RESET};
    Arena t = {0};
    channel_open(wake_nobody);
    for (size_t i = 0; i < COUNT(INTERRUPT); i++) {
        send_edit(1, INTERRUPT[i], 1, false);
        CHECK(request_waits_to_interrupt(1) && !request_waits_to_interrupt(0));
        waiting(&t);
        send_edit(1, INTERRUPT[i], 1, true);
        CHECK(!request_waits_to_interrupt(1));
        waiting(&t);
    }
    send_plain(REQUEST_APPLY_PROFILE, 1);
    CHECK(request_waits_to_interrupt(1) && !request_waits_to_interrupt(0));
    send_plain(REQUEST_FIND_MONITORS, NO_MONITOR);
    CHECK(request_waits_to_interrupt(0));
    waiting(&t);
    send_edit(0, SETTING_CONTRAST, 1, false);
    send_step(1, true);
    CHECK(request_waits_for_edit(0, SETTING_CONTRAST) && !request_waits_to_interrupt(0));
    CHECK(request_waits_for_edit(0, SETTING_BRIGHTNESS));
    CHECK(!request_waits_for_edit(1, SETTING_CONTRAST) && !request_waits_for_edit(0, SETTING_HUE));
    channel_close();
    arena_release(&t);
}

// ---- finding and reading

static void test_the_first_look(void) {
    open_test();
    pc.has_second_display = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    hold(HOLD_READS, VCP_VERSION);
    service_start(&preferences, true, wake_nobody);
    WAIT_UNTIL(is_holding());
    send_plain(REQUEST_SHOWN, 1);
    send_plain(REQUEST_READ, 1);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_DIAL]);
    // The version tells which codes there are, the firmware whether the capabilities on disk still
    // hold, and the picture mode what the values are about. Each code is asked once.
    CHECK_LOG(b, "rEF rFF rDC r10 r12 rE6 r1A r14 rFD rEE r62");
    CHECK(app.states[0][SETTING_MODE].offered[0] != ~0ull);
    // This monitor has no sharpness, and that is told only with --all-vcp.
    CHECK(app.states[0][SETTING_SHARPNESS].lack == LACK_CODE);
    CHECK(app.states[0][SETTING_BRIGHTNESS].has_base && !app.states[0][SETTING_VOLUME].has_base);
    CHECK(a->log_len == b->log_len);
    close_test();

    open_test();
    plug_gaming(0, "a");
    start(false);
    CHECK(!app.states[0][SETTING_SHARPNESS].setting && app.states[0][SETTING_BRIGHTNESS].setting);
    close_test();
}

// ---- changing

static void test_failed_edits(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    set_flag(&a->refuses_writes, true);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 1);
    CHECK_TEXT(app.message, "Couldn't change Brightness: the monitor refused");
    CHECK(app.is_error && shown(0, SETTING_BRIGHTNESS) == 50 && app.seen[EVENT_MONITORS] == 1);
    // A setting that it does not have, and a monitor that never was.
    send_edit(0, SETTING_KVM, 1, false);
    send_edit(7, SETTING_BRIGHTNESS, 1, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    close_test();
}

static void refuse_elmb(Ddc *d, u8 code) {
    if (code == VCP_ELMB) d->values[VCP_ELMB].current = 0;
}

static void test_settings_that_change_others(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    a->firmware = refuse_elmb;
    start(false);
    send_edit(0, SETTING_ELMB, 1, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 1);
    CHECK_LOG(a, "wEE=1 rFD rEE");
    CHECK(app.is_error && str_starts(app.message, "The monitor didn't turn ELMB on."));
    CHECK(shown(0, SETTING_ELMB) == 0);

    // An edit that waits will bring a newer value than reading it now.
    forget_log(a);
    hold(HOLD_WRITES, VCP_BLUE_LIGHT);
    send_edit(0, SETTING_BLUE_LIGHT, 2, false);
    WAIT_UNTIL(is_holding());
    send_edit(0, SETTING_BRIGHTNESS, 5, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    CHECK_LOG(a, "wE6=2 rE6 r1A r10 w10=5");
    close_test();
}

// The crosshair decides how far it can go.
static void limit_crosshair(Ddc *d, u8 code) {
    u16 crosshair = d->values[VCP_DW_CROSSHAIR].current;
    if (code == VCP_DW_CROSSHAIR) d->values[VCP_DW_CROSSHAIR_X].max = crosshair == 1 ? 3722 : 3824;
}

static void test_what_is_read_back(void) {
    open_test();
    pc.has_second_display = true;
    Ddc *old = plug(0, "old", "ROG XG27UQ",
                    "(vcp(10 95 DC(03 0B 0D 0E 11 12 13 14) EB(00 01) EC(00 01 02 03 04 05 06) "
                    "EF(00 01 02 03)))",
                    "10=50/100 95=1920/3824 DC=0x0D/0x20 EB=0/1 EC=0/6 EF=0/3");
    old->firmware = limit_crosshair;
    // Its brightness is in nits, and the program does not know how many a step is.
    Ddc *proart = plug(1, "proart", "PA32QCV", "(vcp(10(0064 012C) 12 E3 EF))",
                       "10=50/200 12=50/100 E3=0x0100/0xFFFF EF=0xB1/0x0217");
    Ddc *wide = plug(2, "wide", "XG27ACDMS",
                     "(vcp(10 12 DC(00 01 02 04 05 0100 0200) EC(00 01) EF))",
                     "10=50/100 12=80/100 DC=4/0x20A EC=0/1 EF=0xB1/0x0217");
    start(false);
    MonitorHandle old_at = NO_MONITOR, proart_at = NO_MONITOR, wide_at = NO_MONITOR;
    for (MonitorHandle h = 0; h < WIRES; h++) {
        if (app.states[h][SETTING_CROSSHAIR_X].setting) old_at = h;
        if (app.states[h][SETTING_COLOR_SPACE].setting) wide_at = h;
    }
    proart_at = WIRES - old_at - wide_at;
    CHECK(old_at != NO_MONITOR && wide_at != NO_MONITOR && proart_at >= 0 && proart_at < WIRES);

    send_edit(old_at, SETTING_CROSSHAIR, 1, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 1);
    CHECK_LOG(old, "wEC=1 rEC r95");
    CHECK(app.states[old_at][SETTING_CROSSHAIR_X].now.max == 3774);

    send_edit(proart_at, SETTING_BRIGHTNESS, 60, false);
    send_edit(proart_at, SETTING_CONTRAST, 60, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    CHECK_LOG(proart, "w10=60 r10 w12=60");

    // It shares the code of the mode, but the monitor is done at once.
    send_edit(wide_at, SETTING_COLOR_SPACE, 2, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 4);
    CHECK(value_on(wide, VCP_MODE) == 0x0204 && !app.new_mode_rows);
    CHECK_LOG(wide, "rDC wDC=516 r10 r12 rDC");

    forget_log(wide);
    Request r = {.kind = REQUEST_EDIT, .monitor = wide_at};
    r.edit.edit = (Edit){.id = SETTING_RESET, .amount = 1, .force = true};
    request_send(r);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 5);
    CHECK_LOG(wide, "wEC=1 rDC r10 r12");
    close_test();
}

static void test_switches_go_in_one_write(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    hold(HOLD_WRITES, VCP_BRIGHTNESS);
    send_edit(0, SETTING_BRIGHTNESS, 1, false);
    WAIT_UNTIL(is_holding());
    send_edit(0, SETTING_VRR, 0, false);
    send_edit(0, SETTING_LOGO_DETECTION, 0, false);
    send_edit(0, SETTING_SCREEN_SAVER, 1, false);
    send_edit(0, SETTING_CONTRAST, 1, false);
    hold(HOLD_NOTHING, 0);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 5);
    // VRR and ELMB switch each other off.
    CHECK_LOG(a, "w10=1 rFD wFD=8 rFD rEE w12=1");
    CHECK(!shown(0, SETTING_VRR) && !shown(0, SETTING_LOGO_DETECTION));
    CHECK(shown(0, SETTING_SCREEN_SAVER) && is_changed(0, SETTING_VRR));
    CHECK(!is_changed(0, SETTING_SCREEN_SAVER));
    close_test();
}

static void test_monitors_of_the_same_model(void) {
    open_test();
    preferences.mode_sync = true;
    pc.has_second_display = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    // Not about the picture.
    send_edit(0, SETTING_VOLUME, 10, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 2);
    CHECK_LOG(a, "w10=10 w62=10");
    CHECK_LOG(b, "w10=10 r10");
    CHECK(shown(1, SETTING_BRIGHTNESS) == 10 && is_changed(1, SETTING_BRIGHTNESS));
    send_edit(0, SETTING_BRIGHTNESS, 20, true);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    CHECK(!is_changed(0, SETTING_BRIGHTNESS) && !is_changed(1, SETTING_BRIGHTNESS));
    CHECK(shown(0, SETTING_BRIGHTNESS) == 20 && shown(1, SETTING_BRIGHTNESS) == 20);
    close_test();
}

static void test_shortcuts(void) {
    open_test();
    pc.has_second_display = true;
    Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start(false);
    Request r = {.kind = REQUEST_SHORTCUT, .monitor = 0};
    r.shortcut.id = SHORTCUT_BRIGHTNESS_UP;
    request_send(r);
    r.shortcut.under_mouse = true;
    request_send(r);
    WAIT_UNTIL(shown(0, SETTING_BRIGHTNESS) == 55 && shown(1, SETTING_BRIGHTNESS) == 55);
    wait_for_service();
    CHECK(!is_changed(0, SETTING_BRIGHTNESS) && !is_changed(1, SETTING_BRIGHTNESS));
    CHECK_LOG(a, "r10 w10=55 r10");
    CHECK_LOG(b, "r10 w10=55 r10");
    close_test();
}

// ---- the baseline

// A change that is kept never looks like one that the user could take back, and is told once.
static void test_kept_changes_are_told_once(void) {
    static const struct {
        SettingId id;
        i32 value;
        size_t events;
    } EDITS[] = {
        {SETTING_BRIGHTNESS, 10, 1},
        {SETTING_VRR, 0, 1},
        {SETTING_BLUE_LIGHT, 2, 1},
        // The page that is on screen, the rest of the picture, and all that is kept with it.
        {SETTING_MODE, 5, 3},
    };
    open_test();
    save_test_profile("Day", 4, 90);
    Ddc *a = plug_gaming(0, "a");
    a->firmware = change_brightness_with_mode;
    start(false);
    for (size_t i = 0; i < COUNT(EDITS); i++) {
        size_t told = app.seen[EVENT_SETTINGS];
        send_edit(0, EDITS[i].id, EDITS[i].value, true);
        wait_for_service();
        CHECK(app.seen[EVENT_SETTINGS] == told + EDITS[i].events);
        CHECK(shown(0, EDITS[i].id) == EDITS[i].value && !app.saw_change);
    }
    a->firmware = NULL;
    size_t told = app.seen[EVENT_SETTINGS];
    Request r = {.kind = REQUEST_APPLY_PROFILE, .monitor = 0};
    r.profile.name = str_dup(&r.arena, "Day");
    r.profile.keep = true;
    request_send(r);
    wait_for_service();
    CHECK(app.seen[EVENT_SETTINGS] == told + 1 && shown(0, SETTING_MODE) == 4 && !app.saw_change);
    close_test();
}

static void test_keep_and_revert(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    send_edit(0, SETTING_CONTRAST, 20, true);
    send_edit(0, SETTING_VRR, 0, true);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 3);
    wait_for_service();
    CHECK(app.states[0][SETTING_CONTRAST].base == 20 && !is_changed(0, SETTING_VRR));
    // The other switches of the same code keep what they had.
    CHECK(app.states[0][SETTING_LOGO_DETECTION].base == 1);
    send_plain(REQUEST_REVERT, 0);
    WAIT_UNTIL(app.seen[EVENT_COMPARING] == 1);
    CHECK_TEXT(app.message, "Reverted monitor settings");
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && value_on(a, VCP_CONTRAST) == 20);
    CHECK(value_on(a, VCP_SWITCHES) == 0x28 && shown(0, SETTING_BRIGHTNESS) == 50);

    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 4);
    send_plain(REQUEST_KEEP, 0);
    WAIT_UNTIL(app.seen[EVENT_COMPARING] == 2);
    wait_for_service();
    CHECK_TEXT(app.message, "Kept current settings as baseline");
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 10 && !is_changed(0, SETTING_BRIGHTNESS));

    // The values that come with a mode are kept with it.
    send_edit(0, SETTING_MODE, 5, true);
    WAIT_UNTIL(app.seen[EVENT_EDIT_DONE] == 5);
    wait_for_service();
    CHECK(app.states[0][SETTING_MODE].base == 5 && !is_changed(0, SETTING_BRIGHTNESS));
    close_test();
}

static void test_compare(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    Request r = {.kind = REQUEST_COMPARE, .monitor = 0, .compare.on = true};
    request_send(r);
    WAIT_UNTIL(app.is_comparing[0]);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50 && shown(0, SETTING_BRIGHTNESS) == 50);
    r.compare.on = false;
    request_send(r);
    // Asked twice, it does nothing.
    request_send(r);
    WAIT_UNTIL(app.seen[EVENT_COMPARING] == 2);
    wait_for_service();
    CHECK(app.seen[EVENT_COMPARING] == 2 && !app.is_comparing[0]);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 10 && is_changed(0, SETTING_BRIGHTNESS));
    close_test();
}

static void send_compare(bool on) {
    request_send((Request){.kind = REQUEST_COMPARE, .monitor = 0, .compare.on = on});
}
static Ddc *start_comparing(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    send_compare(true);
    WAIT_UNTIL(app.is_comparing[0]);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 50);
    return a;
}

// They come on top of the edits that were there before, and end the comparison.
static void test_changes_while_comparing(void) {
    Ddc *a = start_comparing();
    send_edit(0, SETTING_CONTRAST, 33, false);
    wait_for_service();
    CHECK(!app.is_comparing[0] && value_on(a, VCP_CONTRAST) == 33);
    CHECK(value_on(a, VCP_BRIGHTNESS) == 10 && is_changed(0, SETTING_BRIGHTNESS));

    // Several switches in one write.
    send_compare(true);
    WAIT_UNTIL(app.is_comparing[0]);
    hold(HOLD_READS, VCP_SWITCHES);
    send_plain(REQUEST_DEVICE_REPORT, 0);
    WAIT_UNTIL(is_holding());
    send_edit(0, SETTING_VRR, 0, false);
    send_edit(0, SETTING_LOGO_DETECTION, 0, false);
    hold(HOLD_NOTHING, 0);
    wait_for_service();
    CHECK(!app.is_comparing[0] && value_on(a, VCP_BRIGHTNESS) == 10);
    CHECK(value_on(a, VCP_CONTRAST) == 33 && !shown(0, SETTING_VRR));

    // The command-line tool goes a way of its own.
    server_start();
    send_compare(true);
    WAIT_UNTIL(app.is_comparing[0]);
    Query query = {.kind = QUERY_SET, .set = {.key = "contrast", .value = "60"}};
    tool.query = &query;
    ask_as_tool(NULL);
    WAIT_UNTIL(shown(0, SETTING_CONTRAST) == 60);
    CHECK(!app.is_comparing[0] && value_on(a, VCP_BRIGHTNESS) == 10);
    arena_release(&tool.arena);
    server_stop();
    close_test();
}

static void test_a_profile_while_comparing(void) {
    save_test_profile("Day", 4, 90);
    Ddc *a = start_comparing();
    send_named(REQUEST_APPLY_PROFILE, 0, "Day");
    wait_for_service();
    CHECK(!app.is_comparing[0] && value_on(a, VCP_BRIGHTNESS) == 90);
    send_compare(false);
    wait_for_service();
    CHECK(value_on(a, VCP_BRIGHTNESS) == 90 && is_changed(0, SETTING_BRIGHTNESS));
    close_test();
}

static void test_keeping_while_comparing(void) {
    Ddc *a = start_comparing();
    send_plain(REQUEST_KEEP, 0);
    wait_for_service();
    CHECK(!app.is_comparing[0] && value_on(a, VCP_BRIGHTNESS) == 10);
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 10 && !is_changed(0, SETTING_BRIGHTNESS));
    CHECK_TEXT(app.message, "Kept current settings as baseline");
    close_test();
}

static void test_a_comparison_that_is_refused(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 60, false);
    wait_for_service();
    set_flag(&a->refuses_writes, true);
    send_compare(true);
    wait_for_service();
    CHECK(!app.is_comparing[0] && app.is_error);
    CHECK_TEXT(app.message, "Couldn't show saved settings: the monitor refused");
    // On the way back it is over, whatever the monitor took.
    set_flag(&a->refuses_writes, false);
    send_compare(true);
    WAIT_UNTIL(app.is_comparing[0]);
    set_flag(&a->refuses_writes, true);
    send_compare(false);
    WAIT_UNTIL(!app.is_comparing[0]);
    wait_for_service();
    CHECK_TEXT(app.message, "Couldn't show edited settings: the monitor refused");
    CHECK(shown(0, SETTING_BRIGHTNESS) == 50);
    close_test();
}

static void test_keeping_when_the_monitor_is_silent(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_edit(0, SETTING_BRIGHTNESS, 60, false);
    wait_for_service();
    set_flag(&a->is_silent, true);
    send_plain(REQUEST_KEEP, 0);
    wait_for_service();
    CHECK(app.is_error);
    CHECK_TEXT(app.message, "Couldn't keep current settings: no answer");
    CHECK(app.states[0][SETTING_BRIGHTNESS].base == 50);
    close_test();
}

static void test_profiles(void) {
    open_test();
    save_test_profile("Day", 4, 90);
    Ddc *a = plug_gaming(0, "a");
    start(false);
    send_named(REQUEST_APPLY_PROFILE, 0, "Day");
    WAIT_UNTIL(shown(0, SETTING_BRIGHTNESS) == 90);
    CHECK_TEXT(app.message, "Applied profile \"Day\"");
    // The mode was the same already.
    CHECK(is_changed(0, SETTING_BRIGHTNESS) && value_on(a, VCP_BRIGHTNESS) == 90);
    CHECK(strstr(a->log, "w10=90") && !strstr(a->log, "wDC"));
    send_named(REQUEST_APPLY_PROFILE, 0, "None");
    WAIT_UNTIL(app.is_error);
    CHECK(str_starts(app.message, "Couldn't apply profile \"None\": "));
    close_test();
}

static void test_a_question_when_the_service_ends(void) {
    open_test();
    plug_gaming(0, "a");
    start(false);
    server_start();
    hold(HOLD_WRITES, VCP_BRIGHTNESS);
    send_edit(0, SETTING_BRIGHTNESS, 10, false);
    WAIT_UNTIL(is_holding());
    send_plain(REQUEST_STOP, NO_MONITOR);
    Query query = {.kind = QUERY_MONITORS};
    tool.query = &query;
    Thread thread;
    CHECK(thread_start(&thread, ask_as_tool, NULL));
    WAIT_UNTIL(request_waits_to_interrupt(0));
    sleep_ms(50);
    // It is told that there will be no answer, and does not wait for its time to be up.
    u64 before = now_ms();
    close_test();
    thread_join(thread);
    CHECK(now_ms() - before < 5000);
    Err err;
    Answer answer;
    CHECK(tool.json);
    CHECK(answer_from_json(&tool.arena, tool.json, QUERY_MONITORS, &answer, &err) == REPLY_REFUSES);
    arena_release(&tool.arena);
    server_stop();
}

static void test_stopping_while_a_monitor_is_read(void) {
    open_test();
    Ddc *a = plug_gaming(0, "a");
    hold(HOLD_READS, VCP_BRIGHTNESS);
    service_start(&preferences, false, wake_nobody);
    WAIT_UNTIL(is_holding());
    forget_log(a);
    send_plain(REQUEST_STOP, NO_MONITOR);
    hold(HOLD_NOTHING, 0);
    CHECK(service_stop(10000));
    // Without the stop it would go on with the contrast.
    CHECK(!log_has(a, "r12"));
    close_test();
}

// The program ends without a service that hangs. This has to be the last test: the thread is still
// there afterwards.
static void test_a_service_that_hangs(void) {
    open_test();
    plug_gaming(0, "a");
    start(false);
    hold(HOLD_WRITES, VCP_BRIGHTNESS);
    send_edit(0, SETTING_BRIGHTNESS, 1, false);
    WAIT_UNTIL(is_holding());
    CHECK(!service_stop(50));
}

int main(void) {
    Arena t = {0};
    const char *home = use_private_home(&t);
    CHECK(service_stop(1000));
    test_dragging_a_slider();
    test_changing_the_picture_mode();
    test_what_a_mode_brought_is_read_later();
    test_a_monitor_stops_answering();
    test_the_tool_is_used_while_the_app_runs();
    test_a_program_rule_applies_a_profile();
    test_quitting_with_revert();
    test_what_was_changed_outlives_a_search();
    test_a_monitor_sleeps_when_it_should_be_bright_again();
    test_a_monitor_is_gone_when_it_should_be_bright_again();
    test_changes_while_dimmed();
    test_a_rule_while_dimmed();
    test_a_rule_for_monitors_of_the_same_model();
    test_a_rule_for_a_monitor_that_sleeps();
    test_a_rule_that_is_refused();
    test_half_a_profile();
    test_values_that_the_program_did_not_see();
    test_other_pauses_on_the_bus();
    test_newer_edits_replace_older_ones();
    test_other_requests_in_the_queue();
    test_what_waits();
    test_the_first_look();
    test_failed_edits();
    test_settings_that_change_others();
    test_what_is_read_back();
    test_switches_go_in_one_write();
    test_monitors_of_the_same_model();
    test_shortcuts();
    test_kept_changes_are_told_once();
    test_keep_and_revert();
    test_compare();
    test_changes_while_comparing();
    test_a_profile_while_comparing();
    test_keeping_while_comparing();
    test_a_comparison_that_is_refused();
    test_keeping_when_the_monitor_is_silent();
    test_profiles();
    test_a_question_when_the_service_ends();
    test_stopping_while_a_monitor_is_read();
    test_a_service_that_hangs();
    remove_folder(&t, home);
    arena_release(&t);
    return failures != 0;
}
