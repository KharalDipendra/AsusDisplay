// The app without everything around it, for the tests of what it knows and does: a clock that only
// moves when told, a service that only takes notes, and a desktop that remembers what it was asked
// for.
#pragma once
#include "check.h"
#include "app/app.h"
#include "app/gamepad_remote.h"
#include "app/monitor_rows.h"
#include "base/clock.h"
#include "desktop/clipboard.h"
#include "desktop/links.h"
#include "desktop/overlay.h"
#include "desktop/shortcuts.h"
#include "desktop/window.h"
#include "monitor/catalog.h"
#include "service/server.h"
#include "service/service.h"
#include "system/autostart.h"
#include <string.h>

// ---- the clock

static u64 clock_ms;

u64 now_us(void) {
    return clock_ms * 1000;
}
void sleep_ms(u32 ms) {
    clock_ms += ms;
}
LocalTime local_time(void) {
    return (LocalTime){0};
}

// ---- the service

enum { MOST_REQUESTS = 128 };
static struct {
    Request at[MOST_REQUESTS];
    size_t count;
    // Goes on when the notes are thrown away.
    u32 last_number;
    bool runs, lists_missing;
} service;

u32 request_send(Request r) {
    if (service.count == MOST_REQUESTS) {
        printf("too many requests for the test\n");
        exit(1);
    }
    r.number = ++service.last_number;
    service.at[service.count++] = r;
    return r.number;
}

static inline void forget_requests(void) {
    for (size_t i = 0; i < service.count; i++)
        arena_release(&service.at[i].arena);
    service.count = 0;
}
static inline size_t requests_of(RequestKind kind) {
    size_t count = 0;
    for (size_t i = 0; i < service.count; i++)
        count += service.at[i].kind == kind;
    return count;
}
// The latest of that kind. When there is none the test notes it and gets an empty one.
static inline const Request *latest(RequestKind kind) {
    static const Request NONE = {.monitor = -99};
    for (size_t i = service.count; i > 0; i--)
        if (service.at[i - 1].kind == kind) return &service.at[i - 1];
    printf("no request of kind %d\n", kind);
    failures++;
    return &NONE;
}

static struct {
    Event next;
    bool waits;
} news;

bool event_take(Event *out) {
    if (!news.waits) return false;
    *out = news.next;
    news.waits = false;
    return true;
}

// The service had seen the requests up to `answers`.
static inline void tell_late(App *a, Event e, u32 answers) {
    e.answers = answers;
    news.next = e;
    news.waits = true;
    app_update(a);
}
static inline void tell(App *a, Event e) {
    tell_late(a, e, service.last_number);
}

void service_start(const Preferences *preferences, bool list_missing, void (*wake)(void)) {
    (void)preferences, (void)wake;
    service.runs = true;
    service.lists_missing = list_missing;
}
bool service_stop(u32 timeout_ms) {
    (void)timeout_ms;
    service.runs = false;
    return true;
}
void server_start(void) {}
void server_stop(void) {}

// ---- the desktop

void desktop_wake(void) {}

static struct {
    char clipboard[256], url[256];
    struct {
        int id, key;
        u8 mods;
    } keys[64];
    size_t key_count;
    // Another program has this one.
    int taken_key;
    bool has_gamepad, starts_at_sign_in, refuses_autostart;
    bool has_veil;
    Rect veil;
    int veil_calls;
    int badges;
} desktop_seen;

void clipboard_set(const char *text) {
    copy_text(desktop_seen.clipboard, sizeof desktop_seen.clipboard, text);
}
bool open_url(const char *url) {
    copy_text(desktop_seen.url, sizeof desktop_seen.url, url);
    return true;
}

bool shortcut_register(int id, u8 mods, int key, Err *err) {
    if (key == desktop_seen.taken_key) return fail(err, "already used by another program");
    size_t place = desktop_seen.key_count++;
    desktop_seen.keys[place].id = id;
    desktop_seen.keys[place].mods = mods;
    desktop_seen.keys[place].key = key;
    return true;
}
void shortcut_unregister(int id) {
    for (size_t i = 0; i < desktop_seen.key_count; i++) {
        if (desktop_seen.keys[i].id != id) continue;
        desktop_seen.keys[i] = desktop_seen.keys[--desktop_seen.key_count];
        return;
    }
}
// -1 when the app has not taken it.
static inline int id_of_key(u8 mods, int key) {
    for (size_t i = 0; i < desktop_seen.key_count; i++)
        if (desktop_seen.keys[i].mods == mods && desktop_seen.keys[i].key == key)
            return desktop_seen.keys[i].id;
    return -1;
}

void overlay_identify(Rect screen, int number, BadgeColors colors) {
    (void)screen, (void)colors;
    desktop_seen.badges = number;
}
void overlay_target_mode(const Rect *screen) {
    desktop_seen.veil_calls++;
    desktop_seen.has_veil = screen;
    if (screen) desktop_seen.veil = *screen;
}

void gamepad_enable(bool on) {
    desktop_seen.has_gamepad = on;
}

bool autostart_enabled(void) {
    return desktop_seen.starts_at_sign_in;
}
bool autostart_set(bool on, Err *err) {
    if (desktop_seen.refuses_autostart) return fail(err, "read-only");
    desktop_seen.starts_at_sign_in = on;
    return true;
}

// ---- monitors

static inline Event monitors_event(const char *const *models, size_t count) {
    static const char *const CONNECTORS[] = {"DP-1", "DP-2", "HDMI-A-1"};
    Event e = {.kind = EVENT_MONITORS, .monitor = NO_MONITOR};
    e.monitors.at = NEW_ARRAY(&e.arena, MonitorInfo, count);
    for (size_t i = 0; i < count; i++) {
        if (!models[i]) continue; // it is gone, and its handle with it
        e.monitors.at[e.monitors.count++] = (MonitorInfo){
            .handle = (MonitorHandle)i,
            .id = str_fmt(&e.arena, "\\\\.\\DISPLAY%zu", i + 1),
            .connector = CONNECTORS[i],
            .serial = str_fmt(&e.arena, "SERIAL%zu", i + 1),
            .model = model_from_name(str_dup(&e.arena, models[i])),
        };
    }
    return e;
}

// What a monitor answers for a setting. The saved value is the same.
typedef struct {
    SettingId id;
    u16 value, max;
    Lock lock;
} Told;

static inline SettingState state_of(const char *model, const Told *answer) {
    const Setting *settings[SETTING_COUNT];
    Model known = model_from_name(model);
    catalog_settings(&known, LAYOUT_NEW, settings);
    const Setting *s = settings[answer->id];
    if (!s) {
        printf("%s has no %s\n", model, setting_key(answer->id));
        exit(1);
    }
    return (SettingState){
        .setting = s,
        .now = {.value = answer->value, .max = answer->max, .lock = answer->lock},
        .offered = {UINT64_MAX, UINT64_MAX},
        .has_base = !answer->lock && setting_is_changeable(s) && !setting_is(s->id, NOT_UNDONE),
        .base = answer->value,
    };
}
static inline Event settings_event(MonitorHandle monitor, const char *model, const Told *answers,
                                   size_t count, bool is_all) {
    Event e = {.kind = EVENT_SETTINGS, .monitor = monitor};
    e.settings.at = NEW_ARRAY(&e.arena, SettingState, count);
    e.settings.count = count;
    e.settings.is_all = is_all;
    for (size_t i = 0; i < count; i++)
        e.settings.at[i] = state_of(model, &answers[i]);
    return e;
}

static const char GAMING_OLED[] = "XG27ACDMS";
static const Told GAMING_ANSWERS[] = {
    {SETTING_BRIGHTNESS, 50, 100, LOCK_NONE}, {SETTING_CONTRAST, 80, 100, LOCK_NONE},
    {SETTING_COLOR_TEMP, 0x0B, 0, LOCK_NONE}, {SETTING_RED, 100, 100, LOCK_NONE},
    {SETTING_GREEN, 100, 100, LOCK_NONE},     {SETTING_BLUE, 100, 100, LOCK_NONE},
    {SETTING_MODE, 4, 10, LOCK_NONE},         {SETTING_VRR, 1, 1, LOCK_NONE},
    {SETTING_VOLUME, 5, 100, LOCK_NONE},      {SETTING_LANGUAGE, 2, 0, LOCK_NONE},
    {SETTING_POWER, 1, 5, LOCK_NONE},         {SETTING_PIXEL_CLEANING, 0, 1, LOCK_NONE},
};

static inline void read_gaming(App *a, MonitorHandle monitor) {
    tell(a, settings_event(monitor, GAMING_OLED, GAMING_ANSWERS, COUNT(GAMING_ANSWERS), true));
}

// The app with `count` gaming monitors whose settings were read. The first one is active.
static inline void start_with_monitors(App *a, size_t count) {
    static const char *const MODELS[] = {GAMING_OLED, GAMING_OLED, GAMING_OLED};
    app_start(a, &(AppOptions){.monitor = NO_MONITOR});
    tell(a, monitors_event(MODELS, count));
    for (size_t i = 0; i < count; i++)
        read_gaming(a, (MonitorHandle)i);
    forget_requests();
}

static inline const Row *row(const App *a, SettingId id) {
    static const Row NONE = {.state = {.now = {.value = 0xDEAD}}};
    const Row *r = monitors_row(&a->monitors, id);
    return r ? r : &NONE;
}
static inline u16 value_shown(const App *a, SettingId id) {
    return row(a, id)->state.now.value;
}
static inline void pass(App *a, u64 ms) {
    clock_ms += ms;
    app_update(a);
}

// It takes the place of the first one, and its settings were not read yet.
static inline void show_monitor(App *a, const char *model) {
    tell(a, monitors_event(&model, 1));
}

// The system says whether it sends HDR to the first monitor.
static inline void send_hdr(App *a, bool on) {
    Event e = {.kind = EVENT_COMPUTER};
    e.computer.displays = NEW(&e.arena, OsDisplay);
    e.computer.displays[0] = (OsDisplay){
        .id = "\\\\.\\display1#0", .hdr_enabled = on, .work_area = {10, 20, 300, 200}};
    e.computer.display_count = 1;
    tell(a, e);
}

// Back to a computer where the app was never used.
static inline void begin_anew(Arena *t, const char *home) {
    remove_folder(t, home);
    make_dirs(home, NULL);
    forget_requests();
    memset(&desktop_seen, 0, sizeof desktop_seen);
    clock_ms = 1000;
}
