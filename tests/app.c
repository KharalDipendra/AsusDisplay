// The desktop app without its window: state, worker thread, local server and shortcuts, against
// monitors that exist only here.
//
// The app's files are included rather than linked, because the library holds none of them and some
// tests look inside.
#include "app/app.c"
#include "base/clock.h"
#include "base/config.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/random.h"
#include "base/text.h"
#include "base/thread.h"
#include "base/utf16.h"
#include "app/app_actions.c"
#include "app/app_rules.c"
#include "app/app_state.c"
#include "app/gamepad_remote.c"
#include "app/navigation.c"
#include "app/shortcuts.c"
#include "app/words.c"
#include "saved/appearance.c"
#include "saved/preferences.c"
#include "service/messages.c"
#include "service/server.c"
#include "service/worker.c"
#include "service/worker_automation.c"
#include "service/worker_baseline.c"
#include "service/worker_cli.c"
#include "service/worker_devices.c"
#include "service/worker_hotkeys.c"
#include "service/worker_monitor.c"
#include "service/worker_write.c"
#ifdef _WIN32
#include "system/autostart_windows.c"
#undef MOD_ALT // here it means the one of window.h
#undef MOD_SHIFT
#else
#include "system/autostart_linux.c"
#endif
#include "system/program_list.h"
#include <stdlib.h>
#include <string.h>

// ---- checks

static int g_failed;
static Arena g_arena;

#define CHECK(condition) check((condition), __func__, __LINE__, #condition)
static bool check(bool ok, const char *test, int line, const char *what) {
    if (ok) return true;
    err_fmt("FAILED: %s, line %d: %s\n", test, line, what);
    g_failed++;
    return false;
}
#define CHECK_TEXT(got, want) check_text((got), (want), __func__, __LINE__)
static void check_text(const char *got, const char *want, const char *test, int line) {
    if (str_eq(got, want)) return;
    err_fmt("FAILED: %s, line %d: got \"%s\", expected \"%s\"\n", test, line, got ? got : "(null)",
            want ? want : "(null)");
    g_failed++;
}

// ---- monitors that exist only here

enum { MAX_FAKES = 3, MAX_WRITES = 256 };
typedef struct {
    u8 code;
    u16 value;
} Write;

struct Ddc {
    const char *id, *model, *caps;
    bool plugged, refuses, silent; // silent: the cable is in, but nothing answers
    bool has[256], asked[256];
    Vcp vcp[256];
    void (*firmware)(struct Ddc *d, u8 code,
                     u16 value); // what else a write changes; NULL for nothing
    Write writes[MAX_WRITES];
    size_t write_count;
};

static struct {
    Mutex lock;
    Cond changed;
    struct Ddc at[MAX_FAKES];
    bool hold;    // writes wait until this is off again
    bool holding; // one is waiting
} hw = {.lock = MUTEX_INIT, .changed = COND_INIT};

typedef struct {
    u8 code;
    u16 current, max;
} Initial;

static struct Ddc *plug(size_t slot, const char *id, const char *model, const char *caps,
                        const Initial *values, size_t count) {
    struct Ddc *d = &hw.at[slot];
    mutex_lock(&hw.lock);
    *d = (struct Ddc){.id = id, .model = model, .caps = caps, .plugged = true};
    for (size_t i = 0; i < count; i++) {
        d->has[values[i].code] = true;
        d->vcp[values[i].code] = (Vcp){values[i].current, values[i].max};
    }
    mutex_unlock(&hw.lock);
    return d;
}
static void unplug_all(void) {
    mutex_lock(&hw.lock);
    memset(hw.at, 0, sizeof hw.at);
    hw.hold = hw.holding = false;
    cond_signal(&hw.changed);
    mutex_unlock(&hw.lock);
}

static const Initial GAMING[] = {
    {0x10, 50, 100}, {0x12, 80, 100}, {0x1A, 100, 100},     {0xDC, 4, 10},
    {0xE6, 0, 4},    {0xEB, 0, 1},    {0xEF, 0xB1, 0x0217}, {0xFD, 0x0029, 0x0029},
};
static const char GAMING_CAPS[] =
    "(prot(monitor)type(LCD)model(XG27ACDMS)vcp(10 12 1A DC(00 01 02 04 05) E6 EF FD(0029)))";
static struct Ddc *plug_gaming(size_t slot, const char *id) {
    return plug(slot, id, "XG27ACDMS", GAMING_CAPS, GAMING, COUNT(GAMING));
}

static u16 value_of(struct Ddc *d, u8 code) {
    mutex_lock(&hw.lock);
    u16 value = d->vcp[code].current;
    mutex_unlock(&hw.lock);
    return value;
}
static size_t writes_to(struct Ddc *d, u8 code, u16 *last) {
    size_t count = 0;
    mutex_lock(&hw.lock);
    for (size_t i = 0; i < d->write_count; i++) {
        if (d->writes[i].code != code) continue;
        count++;
        if (last) *last = d->writes[i].value;
    }
    mutex_unlock(&hw.lock);
    return count;
}
static void set_flag(bool *flag, bool on) {
    mutex_lock(&hw.lock);
    *flag = on;
    cond_signal(&hw.changed);
    mutex_unlock(&hw.lock);
}
static bool write_is_waiting(void) {
    mutex_lock(&hw.lock);
    bool waiting = hw.holding;
    mutex_unlock(&hw.lock);
    return waiting;
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    (void)options;
    Display *list = NEW_ARRAY(a, Display, MAX_FAKES);
    *count = 0;
    mutex_lock(&hw.lock);
    for (size_t i = 0; i < MAX_FAKES; i++) {
        struct Ddc *d = &hw.at[i];
        if (!d->plugged) continue;
        Display *found = &list[(*count)++];
        *found = (Display){.ddc = d,
                           .id = str_dup(a, d->id),
                           .has_edid = true,
                           .edid = {.manufacturer = "AUS", .has_name = true}};
        copy_text(found->edid.name, sizeof found->edid.name, d->model);
    }
    mutex_unlock(&hw.lock);
    return list;
}
char *ddc_hint(Arena *a) {
    return str_dup(a, "Turn on DDC/CI in the monitor's menu");
}
void ddc_close(Ddc *d) {
    (void)d;
}

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    mutex_lock(&hw.lock);
    bool gone = !d->plugged || d->silent, ok = !gone && d->has[code];
    d->asked[code] = true;
    *out = d->vcp[code];
    mutex_unlock(&hw.lock);
    return ok || (gone ? fail(err, "no answer") : fail(err, "0x%02X unsupported", code));
}

static void wait_while_held(void) {
    while (hw.hold) {
        hw.holding = true;
        cond_wait(&hw.changed, &hw.lock, 20);
    }
    hw.holding = false;
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    mutex_lock(&hw.lock);
    wait_while_held();
    bool ok = d->plugged && !d->silent && !d->refuses && d->has[code];
    if (ok) {
        d->vcp[code].current = value;
        if (d->write_count < MAX_WRITES) d->writes[d->write_count++] = (Write){code, value};
        if (d->firmware) d->firmware(d, code, value);
    }
    mutex_unlock(&hw.lock);
    return ok || fail(err, "the monitor refused");
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    mutex_lock(&hw.lock);
    char *caps = d->plugged ? str_dup(a, d->caps) : NULL;
    mutex_unlock(&hw.lock);
    if (!caps) fail(err, "no answer");
    return caps;
}

// ---- the rest of the computer

static struct {
    Mutex lock;
    Cond woken;
    u32 wakes;
    bool has_bar;
    size_t bar_writes;
    char foreground[64];
    u64 idle_ms;
    char clipboard[256];
    bool has_screen; // the system knows the monitor "a" as a screen that can be turned, but not to
                     // HDR
    u16 degrees;
    struct {
        int id, key;
        u8 mods;
    } keys[64];
    size_t key_count;
} pc = {.lock = MUTEX_INIT, .woken = COND_INIT};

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
static void set_bar(bool on) {
    mutex_lock(&pc.lock);
    pc.has_bar = on;
    pc.bar_writes = 0;
    mutex_unlock(&pc.lock);
}
static void set_flag_of_pc(bool *flag, bool on) {
    mutex_lock(&pc.lock);
    *flag = on;
    mutex_unlock(&pc.lock);
}
static size_t bar_writes(void) {
    mutex_lock(&pc.lock);
    size_t count = pc.bar_writes;
    mutex_unlock(&pc.lock);
    return count;
}

void desktop_wake(void) {
    mutex_lock(&pc.lock);
    pc.wakes++;
    cond_signal(&pc.woken);
    mutex_unlock(&pc.lock);
}
void clipboard_set(const char *text) {
    copy_text(pc.clipboard, sizeof pc.clipboard, text);
}
bool open_url(const char *url) {
    return url != NULL;
}

bool hotkey_register(int id, u8 mods, int key, Err *err) {
    if (pc.key_count == COUNT(pc.keys)) return fail(err, "Too many shortcuts");
    pc.keys[pc.key_count].id = id;
    pc.keys[pc.key_count].mods = mods;
    pc.keys[pc.key_count++].key = key;
    return true;
}
void hotkey_unregister(int id) {
    for (size_t i = 0; i < pc.key_count; i++)
        if (pc.keys[i].id == id) pc.keys[i--] = pc.keys[--pc.key_count];
}
static int id_of_key(u8 mods, int key) {
    for (size_t i = 0; i < pc.key_count; i++)
        if (pc.keys[i].mods == mods && pc.keys[i].key == key) return pc.keys[i].id;
    return -1;
}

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
    mutex_lock(&pc.lock);
    *out = pc.idle_ms;
    mutex_unlock(&pc.lock);
    return true;
}
void overlay_identify(Rect screen, int number, BadgeColors colors) {
    (void)screen, (void)number, (void)colors;
}
void overlay_target_mode(const Rect *screen) {
    (void)screen;
}

RunningApps running_apps(Arena *a) {
    RunningApps apps = {.processes = {.arena = a}};
    mutex_lock(&pc.lock);
    if (*pc.foreground) apps.foreground = str_dup(a, pc.foreground);
    mutex_unlock(&pc.lock);
    if (apps.foreground) list_push(&apps.processes, apps.foreground);
    return apps;
}
void find_menu_entries(AppList *l) {
    app_list_add(l, "Game", "game");
}

OsDisplay *os_displays(Arena *a, size_t *count) {
    OsDisplay *d = NEW(a, OsDisplay);
    mutex_lock(&pc.lock);
    *d = (OsDisplay){.id = "a",
                     .name = "Screen",
                     .width = 2560,
                     .height = 1440,
                     .orientation = pc.degrees,
                     .hdr_supported = true};
    *count = pc.has_screen;
    mutex_unlock(&pc.lock);
    return d;
}
bool os_set_hdr(const char *id, bool on, Err *err) {
    return !on || fail(err, "no HDR on %s", id);
}
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err) {
    (void)id, (void)connector, (void)err;
    mutex_lock(&pc.lock);
    pc.degrees = degrees;
    mutex_unlock(&pc.lock);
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
char *os_monitor_under_cursor(Arena *a) {
    (void)a;
    return NULL;
}

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    mutex_lock(&pc.lock);
    bool found = pc.has_bar && max && f->vid == LIGHTBAR_VID && f->pid == LIGHTBAR_PID;
    mutex_unlock(&pc.lock);
    if (found) {
        memset(out, 0, sizeof *out);
        copy_text(out->path, sizeof out->path, "fake-bar");
    }
    return found;
}
static bool bar_write(void) {
    mutex_lock(&pc.lock);
    pc.bar_writes++;
    mutex_unlock(&pc.lock);
    return true;
}
void hid_close(Hid *h) {
    (void)h;
}
bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return bar_write();
}
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return bar_write();
}
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len, (void)err;
    return bar_write();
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

static Mutex g_pad_lock = MUTEX_INIT;
static Cond g_pad_changed = COND_INIT;
static Pad g_pad;
static bool g_pad_interrupted, g_pad_new;
bool gamepad_open(void) {
    g_pad_interrupted = false;
    return true;
}
void gamepad_close(void) {}
void gamepad_interrupt(void) {
    mutex_lock(&g_pad_lock);
    g_pad_interrupted = true;
    cond_signal(&g_pad_changed);
    mutex_unlock(&g_pad_lock);
}
void gamepad_wait(Pad *pad, int timeout_ms) {
    mutex_lock(&g_pad_lock);
    if (!g_pad_new && !g_pad_interrupted && timeout_ms)
        cond_wait(&g_pad_changed, &g_pad_lock, timeout_ms < 0 ? 0 : (u32)timeout_ms);
    g_pad_new = false;
    *pad = g_pad;
    mutex_unlock(&g_pad_lock);
}
static void press(Pad pad) {
    mutex_lock(&g_pad_lock);
    g_pad = pad;
    g_pad_new = true;
    cond_signal(&g_pad_changed);
    mutex_unlock(&g_pad_lock);
    while (true) {
        mutex_lock(&g_pad_lock);
        bool taken = !g_pad_new;
        mutex_unlock(&g_pad_lock);
        if (taken) break;
        sleep_ms(1);
    }
}

// ---- files

static char *g_box; // everything these tests write is in here

#ifdef _WIN32
#include <windows.h>
static void set_variable(const char *name, const char *value) {
    SetEnvironmentVariableW(utf16(&g_arena, name), utf16(&g_arena, value));
}
static void remove_tree(const char *path) {
    StrList names = list_dir(&g_arena, path);
    for (size_t i = 0; i < names.len; i++) {
        char *entry = path_join(&g_arena, path, names.at[i]);
        if (path_is_dir(entry))
            remove_tree(entry);
        else
            remove_file(entry);
    }
    RemoveDirectoryW(utf16(&g_arena, path));
}
#else
static void set_variable(const char *name, const char *value) {
    setenv(name, value, 1);
}
static void remove_tree(const char *path) {
    proc_run(&g_arena, (const char *[]){"/bin/rm", "-r", "--", path, NULL}, 10000);
}
#endif

static bool make_box(void) {
    static const char *const FOLDERS[] = {"HOME",           "USERPROFILE", "XDG_CONFIG_HOME",
                                          "XDG_CACHE_HOME", "APPDATA",     "LOCALAPPDATA"};
    u32 number;
    random_bytes(&number, sizeof number);
    g_box = path_join(&g_arena, temp_dir(&g_arena),
                      str_fmt(&g_arena, "asusdisplay-app-test-%08x", number));
    for (size_t i = 0; i < COUNT(FOLDERS); i++)
        set_variable(FOLDERS[i], g_box);
    return !path_exists(g_box) && make_dirs(g_box, NULL);
}

// Back to a computer where the app was never used. Without this setting it would look for updates.
static void forget_everything(void) {
    static const char *const FILES[] = {
        "settings.json", "hotkeys.json",   "appsync.json",
        "schedule.json", "zenscreen.json", "caps_cache.json",
    };
    for (size_t i = 0; i < COUNT(FILES); i++)
        remove_file(config_path(&g_arena, FILES[i]));
    write_text(config_path(&g_arena, "settings.json"),
               "{\"auto_check_updates\":false,\"appsync_poll_ms\":500}", NULL);
    unplug_all();
    set_foreground("");
    set_idle(0);
    set_bar(false);
    set_flag_of_pc(&pc.has_screen, false);
}

// ---- small parts

static void test_ids(void) {
    CHECK(same_display_id("\\\\.\\DISPLAY1#0", "\\\\.\\display1"));
    CHECK(!same_display_id("\\\\.\\DISPLAY1", "\\\\.\\DISPLAY2"));
    CHECK(!same_display_id("\\\\.\\DISPLAY1", "\\\\.\\DISPLAY10"));
    App a = {.next_id = 1};
    AppRule rules[] = {{.id = "rule-42"}, {.id = "x"}, {.id = "rule-"}, {.id = NULL}};
    a.appsync = (AppSync){.rules = rules, .rule_count = COUNT(rules)};
    app_note_ids(&a);
    CHECK(a.next_id == 43);
    ScheduleEntry entries[] = {{.id = "sched-2100-7"}, {.id = "sched-2100-50"}};
    a.schedule = (Schedule){.entries = entries, .count = COUNT(entries)};
    app_note_ids(&a);
    CHECK(a.next_id == 51);
}

static void test_pages(void) {
    static const char *const NAMES[PAGE_COUNT] = {
        "picture",   "color",  "gaming",   "oled",    "spatial",  "inputs",  "proart",
        "zenscreen", "system", "profiles", "hotkeys", "lightbar", "settings"};
    Page page;
    CHECK(PAGE_COUNT == 13);
    for (int i = 0; i < PAGE_COUNT; i++) {
        CHECK(page_parse(NAMES[i], &page) && page == (Page)i);
        for (int j = 0; j < i; j++)
            CHECK(page_icon((Page)i) != page_icon((Page)j));
        for (int l = 0; l < LANGUAGE_COUNT; l++)
            CHECK(!str_empty(page_label((Page)i, (Language)l)));
    }
    CHECK(page_parse("oled-care", &page) && page == PAGE_OLED);
    CHECK(page_parse(" Colour ", &page) && page == PAGE_COLOR);
    CHECK(!page_parse("multiframe", &page) && !page_parse("nope", &page) && !page_parse("", &page)
          && !page_parse(NULL, &page));
}

static void write_settings(const char *json) {
    write_text(config_path(&g_arena, "settings.json"), json, NULL);
}

static void test_settings(void) {
    Settings s = {
        .sync_brightness = true,
        .mode_sync = true,
        .sleep_multiplier = 2.0,
        .hotkeys_enabled = true,
        .idle_dim_minutes = 10,
        .idle_dim_level = 5,
        .target_mode = true,
        .theme = THEME_ROSE_PINE_LIGHT,
        .text_rendering = TEXT_SUBPIXEL,
        .language = LANGUAGE_JA,
        .sync_osd_language = true,
        .appsync_poll_ms = 1500,
    };
    const Settings d = settings_defaults();
    CHECK(settings_save(&s, NULL));
    Settings loaded = settings_load();
    CHECK(same_settings(&loaded, &s));
    write_settings("{}");
    loaded = settings_load();
    CHECK(same_settings(&loaded, &d));
    write_settings(
        "{\"auto_sync_hdr\":true,\"sleep_multiplier\":-5.0,\"appsync_poll_ms\":1,\"idle_dim_level\":900}");
    loaded = settings_load();
    CHECK(loaded.sleep_multiplier == 1.0 && loaded.appsync_poll_ms == APPSYNC_POLL_MIN_MS
          && loaded.idle_dim_level == 100);
    write_settings("{\"theme\":\"no such theme\",\"mode_sync\":true}");
    loaded = settings_load();
    CHECK(same_settings(&loaded, &d));
    write_settings("not json");
    loaded = settings_load();
    CHECK(same_settings(&loaded, &d));
}

// "Auto" follows the kind of monitor, the others do not.
static void test_theme(void) {
    static const struct {
        Theme theme;
        ProductLine line;
        PaletteName palette;
    } expected[] = {
        {THEME_AUTO, LINE_GAMING, PALETTE_ROG},
        {THEME_AUTO, LINE_PROART, PALETTE_PROART},
        {THEME_AUTO, LINE_MAINSTREAM, PALETTE_STANDARD},
        {THEME_AUTO, LINE_UNKNOWN, PALETTE_STANDARD},
        {THEME_ROSE_PINE, LINE_GAMING, PALETTE_ROSE_PINE},
        {THEME_ROSE_PINE_LIGHT, LINE_PROART, PALETTE_ROSE_PINE_LIGHT},
        {THEME_ROG, LINE_PROART, PALETTE_ROG},
        {THEME_STANDARD, LINE_GAMING, PALETTE_STANDARD},
        {THEME_PROART, LINE_GAMING, PALETTE_PROART},
    };
    for (size_t i = 0; i < COUNT(expected); i++) {
        AppMonitor monitor = {.line = expected[i].line};
        App a = {
            .monitors = &monitor, .monitor_count = 1, .settings = {.theme = expected[i].theme}};
        app_sync_theme(&a);
        CHECK(a.palette == expected[i].palette);
    }
    App without = {.settings = {.theme = THEME_AUTO}};
    app_sync_theme(&without);
    CHECK(without.palette == PALETTE_STANDARD);
}

static FeatureState slider(const char *key, u16 current, u16 max, const char *text) {
    FeatureState f = {
        .def = {.key = key, .label = key, .group = "Picture", .kind = KIND_CONTINUOUS},
        .current = current,
        .max = max,
        .supported = true,
        .undoable = true};
    copy_text(f.text, sizeof f.text, text);
    return f;
}

static void test_slider_text(void) {
    FeatureState f = slider("brightness", 50, 100, "50 / 100");
    CHECK(!feature_has_scaled_text(&f));
    feature_set_current(&f, 0);
    CHECK(f.current == 0 && !feature_has_scaled_text(&f));
    CHECK_TEXT(f.text, "0 / 100");
    f = slider("brightness", 40, 100, "400 / 1000");
    CHECK(feature_has_scaled_text(&f));
    feature_set_current(&f, 70);
    CHECK(f.current == 70);
    CHECK_TEXT(f.text, "400 / 1000");
}

static void test_baseline(void) {
    AppMonitor m = {.id = "a", .model = "A"};
    App a = {.monitors = &m, .monitor_count = 1};
    FeatureState brightness = slider("brightness", 50, 100, "50 / 100"),
                 vrr = slider("vrr", 1, 1, "on");
    FeatureState volume = slider("volume", 5, 9, "");
    vrr.def.kind = KIND_TOGGLE;
    vrr.on = true;
    volume.undoable = false;
    baseline_take(&m, &brightness);
    baseline_take(&m, &vrr);
    baseline_take(&m, &volume);
    CHECK(m.baseline_count == 2 && !monitor_baseline(&m, "volume"));
    CHECK(!app_feature_changed(&a, 0, &brightness) && !app_feature_changed(&a, 0, &vrr));
    feature_set_current(&brightness, 75);
    vrr.on = false;
    CHECK(app_feature_changed(&a, 0, &brightness) && app_feature_changed(&a, 0, &vrr));
    a.idle_dimmed = true;
    CHECK(!app_feature_changed(&a, 0, &brightness) && app_feature_changed(&a, 0, &vrr));
    vrr.lock = LOCK_PICTURE_MODE;
    CHECK(!app_feature_changed(&a, 0, &vrr));
    arena_release(&m.baselines_arena);
}

static void test_footer(void) {
    FeatureState f = slider("brightness", 50, 100, "50 / 100");
    AppMonitor m = {.id = "a", .model = "A", .loaded = true, .features = &f, .feature_count = 1};
    App a = {.monitors = &m, .monitor_count = 1};
    baseline_take(&m, &f);
    app_sync_footer(&a);
    CHECK(!app_footer_visible(&a, 0) && !a.linger_until);
    f.current = 60;
    app_sync_footer(&a);
    CHECK(app_footer_visible(&a, 0) && !a.linger_until);
    f.current = 50; // dragged back: it stays for a moment
    app_sync_footer(&a);
    CHECK(app_footer_visible(&a, 0) && a.linger_until);
    CHECK(app_next_timeout(&a) > 0);
    a.linger_until = 1;
    run_timers(&a);
    CHECK(!app_footer_visible(&a, 0) && !a.linger_until && app_next_timeout(&a) == -1);
    f.current = 60;
    app_sync_footer(&a);
    app_forget_footer(&m); // Keep: gone at once, also when something else is reported first
    app_sync_footer(&a);
    CHECK(app_footer_visible(&a, 0));
    f.current = 50;
    app_sync_footer(&a);
    CHECK(!app_footer_visible(&a, 0));
    arena_release(&m.baselines_arena);
}

static void test_locks(void) {
    Feature osd = {.key = "osd-shortcut-2", .group = "OSD"},
            contrast = {.key = "contrast", .group = "Picture"};
    CHECK(lock_kind(&osd, "n/a", false) == LOCK_UNAVAILABLE
          && lock_kind(&osd, "n/a in current mode", false) == LOCK_UNAVAILABLE);
    CHECK(lock_kind(&contrast, "n/a in current mode", false) == LOCK_PICTURE_MODE);
    CHECK(lock_kind(&contrast, "n/a in current mode", true) == LOCK_OS_HDR);
    FeatureState f = {0};
    set_lock(&f, LOCK_PICTURE_MODE, "n/a in current mode", "User 1");
    CHECK_TEXT(f.lock_text, "Not available in User 1 mode");
}

static void check_show(const char *command, bool ok, int monitor, const char *page) {
    int got_monitor;
    const char *got_page;
    CHECK(parse_show(&g_arena, command, &got_monitor, &got_page) == ok);
    if (ok) CHECK(got_monitor == monitor);
    if (ok) CHECK_TEXT(got_page, page);
}
static void test_show_commands(void) {
    check_show("SHOW", true, -1, NULL);
    check_show("SHOW 2", true, 2, NULL);
    check_show("SHOW m=1 p=hotkeys", true, 1, "hotkeys");
    check_show("SHOW  m=0   p=profiles", true, 0, "profiles");
    check_show("SHOW p=proart", true, -1, "proart");
    static const char *const BAD[] = {
        "SHOW nope", "QUIT", "SHOW m=x", "SHOW m=-1", "SHOWN", "SHOW m=99999999999", "show", ""};
    for (size_t i = 0; i < COUNT(BAD); i++)
        check_show(BAD[i], false, 0, NULL);
}

static void test_shortcut_keys(void) {
    static const struct {
        KeyCombo combo;
        bool ok;
        int key;
    } CASES[] = {
        {{.ctrl = true, .alt = true, .key = "PageUp"}, true, KEY_PAGE_UP},
        {{.ctrl = true, .key = "pagedown"}, true, KEY_PAGE_DOWN},
        {{.ctrl = true, .key = "F12"}, true, KEY_F12},
        {{.shift = true, .key = "a"}, true, 'A'},
        {{.alt = true, .key = "7"}, true, '7'},
        {{.alt = true, .key = "Return"}, true, KEY_ENTER},
        {{.key = "A"}, false, 0},
        {{.ctrl = true, .key = "unknown"}, false, 0},
        {{.ctrl = true, .key = "F13"}, false, 0},
        {{.ctrl = true, .key = ";"}, false, 0},
        {{.ctrl = true, .key = ""}, false, 0},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        u8 mods;
        int key;
        bool ok = shortcut_key(&CASES[i].combo, &mods, &key);
        CHECK(ok == CASES[i].ok && (!ok || key == CASES[i].key));
    }
}

static void check_pad(PadRemote *r, Pad pad, u64 at, int op) {
    u16 ops[PAD_MAX_OPS];
    size_t n = pad_step(r, &pad, at, ops);
    CHECK(op < 0 ? n == 0 : n == 1 && ops[0] == op);
}
static void test_gamepad(void) {
    static const struct {
        Pad pad;
        int op;
    } PRESSES[] = {
        {{.start = true}, 1}, {{.up = true}, 2},   {{.a = true}, 6},    {{.b = true}, 7},
        {{.back = true}, 7},  {{.down = true}, 3}, {{.left = true}, 5}, {{.right = true}, 4},
    };
    PadRemote r = {0};
    u64 now = 1000;
    check_pad(&r, (Pad){.a = true}, now, -1);
    CHECK(!r.active);
    check_pad(&r, (Pad){.toggle = true}, now, -1);
    CHECK(r.active);
    for (size_t i = 0; i < COUNT(PRESSES); i++) {
        check_pad(&r, PRESSES[i].pad, now += 10, PRESSES[i].op);
        check_pad(&r, (Pad){0}, now += 10, -1);
    }
    CHECK(r.menu_open && pad_timeout(&r, now) == -1);
    check_pad(&r, (Pad){.up = true}, now, 2); // held: once more every 200 ms
    CHECK(pad_timeout(&r, now + 50) == 150);
    check_pad(&r, (Pad){.up = true}, now + 199, -1);
    check_pad(&r, (Pad){.up = true}, now + 200, 2);
    check_pad(&r, (Pad){0}, now + 210, -1);
    check_pad(&r, (Pad){.start = true}, now + 220, 0);
    check_pad(&r, (Pad){.start = true, .toggle = true}, now + 230, -1);
    CHECK(!r.active && !r.menu_open);
}

static void test_autostart(void) {
#ifndef _WIN32
    CHECK_TEXT(escape_exec(&g_arena, "/usr/bin/asusdisplay-gui"), "/usr/bin/asusdisplay-gui");
    CHECK_TEXT(escape_exec(&g_arena, "/opt/My Apps/asusdisplay"), "\"/opt/My Apps/asusdisplay\"");
    CHECK_TEXT(escape_exec(&g_arena, "/tmp/100%$a\"b\\c"), "\"/tmp/100%%\\$a\\\"b\\\\\\\\c\"");
    Err err;
    CHECK(!autostart_enabled());
    CHECK(autostart_set(false, &err)); // removing what is not there is no error
    CHECK(autostart_set(true, &err) && autostart_enabled());
    char *text = read_text(&g_arena, path_join(&g_arena, g_box, "autostart/asusdisplay.desktop"));
    CHECK(text && str_starts(text, "[Desktop Entry]\nType=Application\nName=AsusDisplay\n")
          && strstr(text, " --tray\nIcon=asusdisplay\n"));
    CHECK(autostart_set(false, &err) && !autostart_enabled());
#endif
}

// ---- the queue

static void push_write(const char *key, const char *input) {
    Command c = {.kind = CMD_WRITE};
    copy_text(c.key, sizeof c.key, key);
    copy_text(c.input, sizeof c.input, input);
    commands_push(c);
}

static char *next_command(void) {
    Command c;
    if (!commands_pop(&c)) return "";
    char *text = "other";
    if (c.kind == CMD_WRITE) text = str_fmt(&g_arena, "%s=%s", c.key, c.input);
    if (c.kind == CMD_PROFILE_SAVE) text = str_fmt(&g_arena, "save:%s", c.text);
    if (c.kind == CMD_BAR_FRONT) text = str_fmt(&g_arena, "front:%u", c.zones.brightness);
    if (c.kind == CMD_BAR_RGB) text = str_fmt(&g_arena, "rgb:%u", c.zones.r);
    if (c.kind == CMD_BAR_REFRESH) text = "refresh";
    if (c.kind == CMD_STEP_BRIGHTNESS) text = str_fmt(&g_arena, "step:%d", c.number);
    command_release(&c);
    return text;
}

static void test_queue_order(void) {
    commands_open();
    push_write("brightness", "10");
    push_write("contrast", "5");
    push_write("brightness", "40");
    Command save = {.kind = CMD_PROFILE_SAVE};
    save.text = str_dup(&save.arena, "A");
    commands_push(save);
    push_write("brightness", "80");
    static const char *const REPEATED[][2] = {
        {"brightness", "+5"}, {"vrr", "toggle"}, {"osd", "up"}, {"gameplus-position", "up"}};
    for (size_t i = 0; i < COUNT(REPEATED) * 2; i++)
        push_write(REPEATED[i / 2][0], REPEATED[i / 2][1]);
    commands_push((Command){.kind = CMD_BAR_FRONT,
                            .zones = {.front_on = true, .brightness = 20, .kelvin = 4600}});
    commands_push((Command){.kind = CMD_BAR_RGB, .zones = {.rgb_on = true, .r = 10}});
    commands_push((Command){.kind = CMD_BAR_FRONT,
                            .zones = {.front_on = true, .brightness = 90, .kelvin = 4600}});
    commands_push((Command){.kind = CMD_BAR_REFRESH});
    commands_push((Command){.kind = CMD_STEP_BRIGHTNESS, .number = 5});
    commands_push((Command){.kind = CMD_STEP_BRIGHTNESS, .number = 5});
    commands_push((Command){.kind = CMD_STEP_BRIGHTNESS, .number = -20});
    static const char *const EXPECTED[] = {
        "contrast=5",
        "brightness=40",
        "save:A",
        "brightness=80",
        "brightness=+5",
        "brightness=+5",
        "vrr=toggle",
        "vrr=toggle",
        "osd=up",
        "osd=up",
        "gameplus-position=up",
        "gameplus-position=up",
        "rgb:10",
        "front:90",
        "refresh",
        "step:-10",
        "",
    };
    for (size_t i = 0; i < COUNT(EXPECTED); i++)
        CHECK_TEXT(next_command(), EXPECTED[i]);
    commands_close();
}

static void test_interrupts(void) {
    commands_open();
    push_write("brightness", "65");
    CHECK(!commands_interrupt(0) && commands_have_write(0, "brightness")
          && !commands_have_write(0, "contrast"));
    push_write("color-space", "srgb");
    CHECK(commands_interrupt(0) && !commands_interrupt(1));
    commands_close();
    commands_open();
    push_write("mode", "fps");
    CHECK(commands_interrupt(0) && !commands_interrupt(1));
    commands_close();
    CHECK(commands_push((Command){.kind = CMD_LOAD}) == 0);
}

// ---- worker and app state on one thread

static Worker g_worker;
static App g_app;

static void start_worker_here(bool mode_sync) {
    Settings s = settings_defaults();
    s.mode_sync = mode_sync;
    g_app = (App){.settings = s, .next_id = 1};
    events_open();
    worker_init(&g_worker, &s, false);
    worker_discover(&g_worker, false);
    for (size_t i = 0; i < g_worker.monitor_count; i++) {
        g_worker.monitors[i].m->skip_sleeps = true;
        worker_load(&g_worker, i);
    }
    app_update(&g_app);
}
static void stop_worker_here(void) {
    worker_free(&g_worker);
    app_stop(&g_app);
    unplug_all();
}

static void write_here(size_t monitor, const char *key, const char *input) {
    worker_write(&g_worker, monitor, key, input, false, false);
    app_update(&g_app);
}
static const FeatureState *shown(App *a, size_t monitor, const char *key) {
    static const FeatureState NOTHING = {.current = 0xDEAD};
    const FeatureState *f = monitor < a->monitor_count
                                ? monitor_feature_state(&a->monitors[monitor], key)
                                : NULL;
    return f ? f : &NOTHING;
}
static const Baseline *baseline_of(App *a, size_t monitor, const char *key) {
    static const Baseline NOTHING = {.number = 0xDEAD};
    const Baseline *b = monitor < a->monitor_count ? monitor_baseline(&a->monitors[monitor], key)
                                                   : NULL;
    return b ? b : &NOTHING;
}

static void test_linked_monitors(void) {
    plug_gaming(0, "a");
    struct Ddc *b = plug_gaming(1, "b");
    start_worker_here(true);
    write_here(0, "brightness", "30");
    CHECK(value_of(b, 0x10) == 30);
    CHECK(shown(&g_app, 1, "brightness")->current == 30);
    stop_worker_here();
}

static void blue_light_firmware(struct Ddc *d, u8 code, u16 value) {
    (void)value;
    if (code != 0xE6) return;
    d->vcp[0x10].current = 20;
    d->vcp[0x1A].current = 60;
}
static void test_blue_light(void) {
    plug_gaming(0, "a")->firmware = blue_light_firmware;
    start_worker_here(false);
    write_here(0, "blue-light", "4");
    CHECK(shown(&g_app, 0, "brightness")->current == 20 && shown(&g_app, 0, "blue")->current == 60);
    stop_worker_here();
}

static void test_revert(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_worker_here(false);
    CHECK(baseline_of(&g_app, 0, "brightness")->number == 50 && baseline_of(&g_app, 0, "vrr")->on);
    worker_write_and_keep(&g_worker, 0, "contrast", "65", false);
    app_update(&g_app);
    CHECK(baseline_of(&g_app, 0, "contrast")->number == 65
          && baseline_of(&g_app, 0, "brightness")->number == 50);
    write_here(0, "brightness", "25");
    write_here(0, "vrr", "off");
    CHECK(value_of(d, 0x10) == 25 && !(value_of(d, 0xFD) & 1));
    worker_revert_all(&g_worker, 0);
    app_update(&g_app);
    CHECK(value_of(d, 0x10) == 50 && value_of(d, 0x12) == 65 && (value_of(d, 0xFD) & 1));
    CHECK(shown(&g_app, 0, "brightness")->current == 50 && app_changed_count(&g_app, 0) == 0);
    stop_worker_here();
}

// A ROG XG27UQ (issue #11). Its crosshair limit depends on which one is on: with a dial it reports
// 3722.
static void old_layout_firmware(struct Ddc *d, u8 code, u16 value) {
    if (code == 0xEC) d->vcp[0x95].max = value == 1 || value == 2 ? 3722 : 3824;
}
static struct Ddc *plug_old_layout(size_t slot) {
    static const Initial VALUES[] = {{0x10, 50, 100}, {0x95, 1920, 3824}, {0xDC, 0x0D, 0x20},
                                     {0xEB, 0, 1},    {0xEC, 0, 6},       {0xEF, 0, 3}};
    struct Ddc *d = plug(
        slot, "old", "ROG XG27UQ",
        "(vcp(10 95 DC(03 0B 0D 0E 11 12 13 14) EB(00 01) EC(00 01 02 03 04 05 06) EF(00 01 02 03)))",
        VALUES, COUNT(VALUES));
    d->firmware = old_layout_firmware;
    return d;
}
static void test_crosshair_limits(void) {
    static const struct {
        const char *crosshair;
        u16 max;
    } CASES[] = {{"red-dial", 3774}, {"green-target", 3824}};
    struct Ddc *d = plug_old_layout(0);
    start_worker_here(false);
    for (size_t i = 0; i < COUNT(CASES); i++) {
        char most[16];
        write_here(0, "crosshair", CASES[i].crosshair);
        CHECK(shown(&g_app, 0, "crosshair-x")->max == CASES[i].max);
        snprintf(most, sizeof most, "%u", CASES[i].max);
        write_here(0, "crosshair-x", most);
        CHECK(value_of(d, 0x95) == CASES[i].max);
    }
    stop_worker_here();
}

static size_t find_here(const char *id) {
    size_t i = 0;
    while (i < g_worker.monitor_count && !str_eq(g_worker.monitors[i].m->id, id))
        i++;
    return i;
}
// 0xEB is the menu remote on current monitors, but the lock of the power key on the XG27UQ.
static void test_osd_remote(void) {
    struct Ddc *old = plug_old_layout(0), *new = plug_gaming(1, "current");
    start_worker_here(false);
    CHECK(worker_osd_key(&g_worker, find_here("current"), 1));
    CHECK(value_of(new, 0xEB) == 1);
    g_worker.active = find_here("old");
    worker_hotkey(&g_worker, HK_EZ_OSD_TOGGLE, false);
    CHECK(!worker_osd_key(&g_worker, find_here("old"), 1) && g_worker.osd_open_on == -1);
    CHECK(value_of(old, 0xEB) == 0);
    stop_worker_here();
}

// ELMB and Adaptive-Sync switch each other off, and a colour space comes with its own brightness.
static void linked_firmware(struct Ddc *d, u8 code, u16 value) {
    if (code == 0xEE && value == 1 && d->vcp[0x10].current == 41)
        d->vcp[0xEE].current = 0; // stands for: not at 120 Hz
    else if (code == 0xEE && value == 1)
        d->vcp[0xFD].current &= (u16)~1;
    if (code == 0xFD && value & 1) d->vcp[0xEE].current = 0;
    if (code == 0xDC && value >> 8 == 1) d->vcp[0x10].current = 80;
}
static struct Ddc *plug_oled(u16 elmb, u16 toggles) {
    const Initial values[] = {{0x10, 40, 100},        {0xDC, 0x0005, 0x020A},  {0xEE, elmb, 1},
                              {0xEF, 0x00B1, 0x0217}, {0xFD, toggles, 0x787D}, {0xFF, 0x0030, 103}};
    struct Ddc *d = plug(
        0, "oled", "XG27AQDMES",
        "(prot(monitor)type(LCD)model(XG27AQDMES)vcp(10 DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) EE EF FD(787D) FF)"
        "mccs_ver(2.17))",
        values, COUNT(values));
    d->firmware = linked_firmware;
    return d;
}
static void test_linked_settings(void) {
    plug_oled(0, 0x7829);
    start_worker_here(false);
    CHECK(shown(&g_app, 0, "vrr")->on);
    write_here(0, "elmb", "on");
    CHECK(!shown(&g_app, 0, "vrr")->on);
    write_here(0, "vrr", "on");
    CHECK_TEXT(shown(&g_app, 0, "elmb")->selected, "off");
    write_here(0, "color-space", "srgb");
    CHECK(shown(&g_app, 0, "brightness")->current == 80);
    write_here(0, "brightness", "41");
    write_here(0, "elmb", "on");
    CHECK(g_app.toast.visible && g_app.toast.is_error && strstr(g_app.toast.message, "120 Hz"));
    stop_worker_here();
}

static bool cli_set_here(const char *key, const char *value) {
    const CliRequest r = {.kind = CLI_SET, .feature = key, .value = value};
    bool ok = json_bool(json_get(worker_cli(&g_worker, &g_arena, &r), "ok"), false);
    app_update(&g_app);
    return ok;
}
static void test_cli_updates_baselines(void) {
    plug_oled(0, 0x7829);
    start_worker_here(false);
    CHECK(baseline_of(&g_app, 0, "vrr")->on && baseline_of(&g_app, 0, "brightness")->number == 40);
    CHECK(cli_set_here("elmb", "on"));
    CHECK_TEXT(baseline_of(&g_app, 0, "elmb")->choice, "on");
    CHECK(!baseline_of(&g_app, 0, "vrr")->on);
    CHECK(cli_set_here("color-space", "srgb"));
    CHECK_TEXT(baseline_of(&g_app, 0, "color-space")->choice, "srgb");
    CHECK(baseline_of(&g_app, 0, "brightness")->number == 80);
    CHECK(app_changed_count(&g_app, 0) == 0);
    stop_worker_here();
}

static void test_toggle_batch(void) {
    static const Initial VALUES[] = {{0x10, 40, 100},
                                     {0xDC, 5, 10},
                                     {0xEF, 0x00B1, 0x0217},
                                     {0xFD, 0x0029, 0x0029},
                                     {0xFF, 1, 1}};
    struct Ddc *d = plug(
        0, "wide", "PG34WCDM",
        "(prot(monitor)type(LCD)model(PG34WCDM)vcp(10 DC(04 05) EF FD(0029) FF)mccs_ver(2.5))",
        VALUES, COUNT(VALUES));
    start_worker_here(false);
    commands_open();
    push_write("vrr", "off");
    push_write("auto-logo-brightness", "off");
    push_write("brightness", "10");
    Command first;
    CHECK(commands_pop(&first));
    size_t before = writes_to(d, 0xFD, NULL);
    CHECK(worker_write_batch(&g_worker, &first));
    app_update(&g_app);
    CHECK(writes_to(d, 0xFD, NULL) == before + 1);
    CHECK(!d->asked[0xEE]); // not listed by the monitor, so it must not be read
    CHECK(!shown(&g_app, 0, "vrr")->on && !shown(&g_app, 0, "auto-logo-brightness")->on);
    CHECK_TEXT(next_command(), "brightness=10");
    commands_close();
    stop_worker_here();
}

// ---- the whole app with its thread

static void pump(App *a) {
    int timeout = app_next_timeout(a);
    mutex_lock(&pc.lock);
    if (!pc.wakes)
        cond_wait(&pc.woken, &pc.lock, timeout >= 0 && timeout < 20 ? (u32)MAX(timeout, 1) : 20);
    pc.wakes = 0;
    mutex_unlock(&pc.lock);
    app_update(a);
}

#define WAIT(a, condition)                                              \
    do {                                                                \
        u64 end_ = now_ms() + 10000;                                    \
        while (!(condition) && now_ms() < end_)                         \
            pump(a);                                                    \
        check((condition), __func__, __LINE__, "in time: " #condition); \
    } while (0)

static bool all_loaded(const App *a, size_t count) {
    if (a->monitor_count != count) return false;
    for (size_t i = 0; i < count; i++)
        if (!a->monitors[i].loaded) return false;
    return true;
}
static bool nothing_pending(const App *a) {
    for (size_t m = 0; m < a->monitor_count; m++) {
        for (size_t i = 0; i < a->monitors[m].feature_count; i++)
            if (a->monitors[m].features[i].pending_seq) return false;
    }
    return true;
}
static void start_app(App *a, size_t monitors) {
    app_start(a, &(AppOptions){.monitor = -1});
    WAIT(a, all_loaded(a, monitors) && a->lightbar_loaded && a->dial_loaded);
}

static void test_optimistic_write(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    CHECK(!a->toast.visible && a->show_window);
    app_set_number(a, "brightness", 80);
    CHECK(app_feature(a, "brightness")->current == 80 && app_feature(a, "brightness")->pending_seq);
    CHECK_TEXT(app_feature(a, "brightness")->text, "80 / 100");
    CHECK(app_footer_visible(a, 0));
    WAIT(a, nothing_pending(a));
    CHECK(value_of(d, 0x10) == 80 && app_feature(a, "brightness")->current == 80
          && app_changed_count(a, 0) == 1);
    CHECK_TEXT(app_changes_summary(a, &g_arena), "XG27ACDMS (1 change)");

    set_flag(&d->refuses, true); // the next one fails: back to what the monitor has
    app_set_number(a, "brightness", 20);
    CHECK(app_feature(a, "brightness")->current == 20);
    WAIT(a, nothing_pending(a));
    CHECK(app_feature(a, "brightness")->current == 80);
    WAIT(a, a->toast.visible && a->toast.is_error);
    CHECK_TEXT(a->toast.message, "Couldn't change Brightness: the monitor refused");
    set_flag(&d->refuses, false);

    app_revert(a, "brightness");
    WAIT(a, nothing_pending(a));
    CHECK(value_of(d, 0x10) == 50 && app_changed_count(a, 0) == 0);
    app_stop(a);
}

static void test_dragging(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    set_flag(&hw.hold, true);
    app_set_number(a, "brightness", 1);
    WAIT(a, write_is_waiting());
    for (u16 i = 2; i <= 40; i++) {
        app_set_number(a, "brightness", i);
        app_update(a);
    }
    app_set_number(a, "contrast", 7);
    WAIT(a, feature_pending(app_feature(a, "brightness")));
    set_flag(&hw.hold, false);
    while (!nothing_pending(a)) { // the answer to the first move must not pull the slider back
        pump(a);
        if (!CHECK(app_feature(a, "brightness")->current == 40)) break;
    }
    CHECK(writes_to(d, 0x10, NULL) == 2 && value_of(d, 0x10) == 40 && value_of(d, 0x12) == 7);
    app_stop(a);
}

static void test_unplugging(App *a) {
    struct Ddc *d = plug_gaming(0, "a"), *other = plug_gaming(1, "b");
    start_app(a, 2);
    CHECK_TEXT(app_monitor_label(a, 1, &g_arena), "XG27ACDMS (2)");
    size_t gone = str_eq(a->monitors[0].id, "a") ? 0 : 1;
    app_select_monitor(a, gone);
    set_flag(&hw.hold, true);
    app_set_number(a, "brightness", 10);
    WAIT(a, write_is_waiting());
    set_flag(&d->plugged, false);
    set_flag(&hw.hold, false);
    WAIT(a, a->monitor_count == 1 && all_loaded(a, 1));
    CHECK_TEXT(a->monitors[0].id, "b");
    CHECK(a->active == 0 && nothing_pending(a));
    CHECK(a->toast.visible && str_starts(a->toast.message, "Lost connection to XG27ACDMS"));

    set_flag(&other->plugged, false);
    app_rescan(a);
    CHECK(a->scanning);
    WAIT(a, !a->scanning);
    CHECK(a->monitor_count == 0 && !app_monitor(a) && !app_feature(a, "brightness"));
    CHECK_TEXT(a->discovery_hint, "Turn on DDC/CI in the monitor's menu");
    app_set_number(a, "brightness", 5); // nothing to change, and nothing to crash
    app_revert_all(a);
    app_step_brightness(a, 5);
    set_flag(&other->plugged, true);
    app_rescan(a);
    WAIT(a, all_loaded(a, 1));
    CHECK(!*a->discovery_hint);
    app_stop(a);
}

// The driver was restarted or the monitor is off: it is still there, but says nothing for a while.
static void test_silent_monitor(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    set_flag(&d->silent, true);
    app_set_number(a, "brightness", 10);
    WAIT(a, a->monitor_count == 1 && a->monitors[0].failed);
    CHECK(*a->discovery_hint && nothing_pending(a));
    app_displays_changed(a); // still nothing: no endless search
    app_update(a);
    set_flag(&d->silent, false);
    app_displays_changed(a);
    WAIT(a, all_loaded(a, 1) && !a->monitors[0].failed);
    CHECK(app_feature(a, "brightness")->current == 50);
    app_set_number(a, "brightness", 20);
    WAIT(a, nothing_pending(a));
    CHECK(value_of(d, 0x10) == 20);
    app_stop(a);
}

static void test_two_monitors(App *a) {
    plug_gaming(0, "a");
    struct Ddc *b = plug_gaming(1, "b");
    b->vcp[0x10].current = 30;
    start_app(a, 2);
    app_select_monitor(a, 0);
    a->settings.sync_brightness = true;
    app_settings_changed(a);
    size_t bright = a->monitors[0].features && shown(a, 0, "brightness")->current == 50 ? 0 : 1;
    app_select_monitor(a, bright);
    app_set_number(a, "brightness", 70); // both move by 20
    CHECK(shown(a, bright, "brightness")->current == 70
          && shown(a, 1 - bright, "brightness")->current == 50);
    WAIT(a, nothing_pending(a));
    CHECK(value_of(&hw.at[0], 0x10) == 70 && value_of(b, 0x10) == 50);
    CHECK_TEXT(app_changes_summary(a, &g_arena), "XG27ACDMS (1 change), XG27ACDMS (1 change)");
    app_step_brightness(a, -10); // and is kept, so there is less to revert
    WAIT(a, shown(a, bright, "brightness")->current == 60
                && shown(a, 1 - bright, "brightness")->current == 40);
    WAIT(a, app_changed_count(a, 0) + app_changed_count(a, 1) == 0);
    app_select_monitor(a, 7);
    CHECK(a->active == bright);
    CHECK(settings_load().sync_brightness);
    app_stop(a);
}

static void test_compare_and_quit(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    app_set_number(a, "brightness", 90);
    app_set(a, "vrr", "off");
    WAIT(a, nothing_pending(a));
    app_compare(a, true);
    WAIT(a, a->monitors[0].comparing);
    WAIT(a, shown(a, 0, "brightness")->current == 50);
    CHECK(value_of(d, 0x10) == 50 && (value_of(d, 0xFD) & 1) && app_footer_visible(a, 0));
    app_compare(a, false);
    WAIT(a, !a->monitors[0].comparing && shown(a, 0, "brightness")->current == 90);
    CHECK(value_of(d, 0x10) == 90 && !(value_of(d, 0xFD) & 1));
    app_keep_all(a);
    WAIT(a, app_changed_count(a, 0) == 0);
    CHECK(!app_footer_visible(a, 0));
    WAIT(a, str_eq(a->toast.message, "Kept current settings as baseline"));

    app_set_number(a, "brightness", 33);
    WAIT(a, nothing_pending(a));
    a->show_window = false;
    app_request_quit(a);
    CHECK(!a->quit && a->quit_dialog == QUIT_ASK && a->show_window);
    app_dismiss(a);
    CHECK(a->quit_dialog == QUIT_NONE);
    app_request_quit(a);
    app_quit_revert(a);
    CHECK(a->quit_dialog == QUIT_REVERTING);
    WAIT(a, a->quit);
    CHECK(value_of(d, 0x10) == 90);
    app_stop(a);
}

static void test_confirmation(App *a) {
    static const Initial VALUES[] = {{0x10, 50, 100}, {0xD6, 1, 5}, {0xEF, 0xB1, 0x0217}};
    struct Ddc *d = plug(0, "a", "XG27ACDMS", "(vcp(10 D6(01 04 05) EF))", VALUES, COUNT(VALUES));
    start_app(a, 1);
    app_set(a, "power", "off");
    CHECK(a->confirm.visible && writes_to(d, 0xD6, NULL) == 0);
    CHECK(str_starts(a->confirm.title, "Power: "));
    CHECK_TEXT(a->confirm.confirm_label, "Power Off");
    app_dismiss(a);
    CHECK(!a->confirm.visible);
    app_set(a, "power", "standby");
    CHECK_TEXT(a->confirm.confirm_label, "Enter Standby");
    app_confirm(a);
    CHECK(!a->confirm.visible);
    WAIT(a, writes_to(d, 0xD6, NULL) == 1);
    app_stop(a);

    struct Ddc *second = plug(1, "b", "XG27ACDMS", "(vcp(10 D6(01 04 05) EF))", VALUES,
                              COUNT(VALUES));
    start_app(a, 2);
    app_set(a, "power", "off");
    app_select_monitor(a, 0);
    CHECK(a->confirm.visible);
    app_select_monitor(a, 1); // a second start or a shortcut may do this while the question is open
    CHECK(!a->confirm.visible);
    app_confirm(a);
    WAIT(a, nothing_pending(a));
    app_stop(a);
    CHECK(writes_to(d, 0xD6, NULL) == 1 && writes_to(second, 0xD6, NULL) == 0);
}

static const Profile *profile_named(const App *a, const char *name) {
    return find_profile(a, name);
}

static void test_profiles(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    CHECK(!app_save_profile(a, "  ") && a->toast.is_error);
    CHECK_TEXT(a->toast.message, "Type a name for the profile first");
    CHECK(app_save_profile(a, "  Night "));
    WAIT(a, profile_named(a, "Night"));
    WAIT(a, !a->toast.is_error);
    CHECK_TEXT(a->toast.message, "Saved profile \"Night\"");
    app_set_number(a, "brightness", 90);
    WAIT(a, nothing_pending(a));
    app_apply_profile(a, "Night", false);
    WAIT(a, shown(a, 0, "brightness")->current == 50);
    CHECK(value_of(d, 0x10) == 50);

    app_delete_profile(a, "Night");
    CHECK_TEXT(a->toast.message, "Deleted profile \"Night\"");
    CHECK(a->toast.undo == UNDO_PROFILE);
    WAIT(a, !profile_named(a, "Night"));
    app_undo(a);
    WAIT(a, profile_named(a, "Night"));
    CHECK_TEXT(a->toast.message, "Restored profile \"Night\"");
    CHECK(profile_named(a, "Night")->value_count > 0);

    char *file = path_join(&g_arena, g_box, "exported.json");
    app_export_profile(a, "Night", file, false);
    WAIT(a, path_exists(file) && str_starts(a->toast.message, "Exported"));
    app_import_profile(a, path_join(&g_arena, g_box, "missing.json"));
    WAIT(a, a->toast.is_error && str_starts(a->toast.message, "Import failed: "));
    app_import_profile(a, file);
    WAIT(a, str_starts(a->toast.message, "Imported profile \""));
    app_delete_profile(a, "Night");
    WAIT(a, !profile_named(a, "Night"));
    app_stop(a);
}

static void test_rules(App *a) {
    plug_gaming(0, "a");
    start_app(a, 1);
    CHECK(!app_schedule_add(a, 10, 0, NULL) && a->toast.is_error);
    CHECK_TEXT(a->toast.message, "Pick a brightness level or saved profile");
    CHECK(!app_schedule_add(a, 10, 0, "bright:x") && !app_schedule_add(a, 10, 0, "bright:70000"));
    CHECK(app_schedule_add(a, 22, 30, "bright:20") && app_schedule_add(a, 7, 5, "profile:Day")
          && app_schedule_add(a, 99, 99, "bright:0"));
    CHECK(a->schedule.count == 3 && a->schedule.entries[0].hour == 7
          && a->schedule.entries[2].minute == 59);
    CHECK_TEXT(a->schedule.entries[0].name, "Profile Day");
    CHECK_TEXT(a->schedule.entries[1].name, "Brightness 20%");
    CHECK(str_starts(a->schedule.entries[1].id, "sched-2230-"));
    CHECK(app_schedule_add(a, 22, 30, "bright:40") && a->schedule.count == 3
          && a->schedule.entries[1].brightness == 40);
    CHECK_TEXT(a->toast.message, "Updated 22:30 schedule");
    app_schedule_remove(a, 1);
    CHECK(a->schedule.count == 2 && a->toast.undo == UNDO_SCHEDULE);
    CHECK_TEXT(a->toast.message, "Removed schedule entry 22:30");
    app_undo(a);
    CHECK(a->schedule.count == 3 && a->schedule.entries[1].brightness == 40
          && a->toast.undo == UNDO_NONE);
    app_undo(a); // there is only one thing to undo
    CHECK(a->schedule.count == 3);
    app_schedule_remove(a, 99);

    CHECK(!app_appsync_add(a, " ", "mode:5") && !app_appsync_add(a, "game", NULL)
          && !app_appsync_add(a, "game", "mode:x"));
    CHECK_TEXT(a->toast.message, "Type an app name and pick a picture mode or profile");
    CHECK(app_appsync_add(a, " game.exe ", "mode:2") && app_appsync_add(a, "film", "profile:Film")
          && a->appsync.rule_count == 2);
    CHECK_TEXT(a->appsync.rules[0].name, "game");
    CHECK_TEXT(a->appsync.rules[0].process, "game.exe");
    CHECK(a->appsync.rules[0].mode == 2 && a->appsync.rules[1].mode == -1);
    CHECK(!str_eq(a->appsync.rules[0].id, a->appsync.rules[1].id));
    app_appsync_remove(a, 0);
    CHECK_TEXT(a->toast.message, "Removed rule \"game\"");
    CHECK(a->appsync.rule_count == 1);
    app_undo(a);
    CHECK(a->appsync.rule_count == 2);
    u64 next = a->next_id;
    app_stop(a);

    start_app(a, 1); // all of it is still there after a restart
    CHECK(a->schedule.count == 3 && a->appsync.rule_count == 2 && a->next_id <= next);
    CHECK_TEXT(a->appsync.rules[0].process, "game.exe");
    CHECK(app_appsync_add(a, "third", "mode:1"));
    CHECK(!str_eq(a->appsync.rules[2].id, a->appsync.rules[0].id)
          && !str_eq(a->appsync.rules[2].id, a->appsync.rules[1].id));
    app_stop(a);
}

static void test_automation(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    app_appsync_enable(a, true);
    app_appsync_default_mode(a, 4);
    CHECK(app_appsync_add(a, "game.exe", "mode:2"));
    set_foreground("game");
    WAIT(a, value_of(d, 0xDC) == 2 && a->appsync_match);
    CHECK_TEXT(a->appsync_match, "game");
    WAIT(a, shown(a, 0, "mode")->current == 2);
    set_foreground("editor");
    WAIT(a, value_of(d, 0xDC) == 4 && !a->appsync_match);
    app_appsync_enable(a, false);

    CHECK(app_schedule_add(a, 0, 0, "bright:15")); // the only entry, so it is in effect all day
    app_schedule_enable(a, true);
    WAIT(a, a->schedule_active && value_of(d, 0x10) == 15);
    CHECK_TEXT(a->schedule_active, "Brightness 15% (00:00)");
    WAIT(a, shown(a, 0, "brightness")->current == 15 && app_changed_count(a, 0) == 0);
    app_schedule_enable(a, false);

    a->settings.idle_dim_minutes = 1;
    a->settings.idle_dim_level = 3;
    app_settings_changed(a);
    set_idle(120000);
    WAIT(a, a->idle_dimmed && value_of(d, 0x10) == 3);
    set_idle(0);
    WAIT(a, !a->idle_dimmed && value_of(d, 0x10) == 15);
    set_idle(120000);
    WAIT(a, a->idle_dimmed && value_of(d, 0x10) == 3);
    CHECK(app_changed_count(a, 0) == 0);
    app_stop(a); // put back on the way out
    CHECK(value_of(d, 0x10) == 15);
}

static void test_system_controls(App *a) {
    plug_gaming(0, "a");
    set_flag_of_pc(&pc.has_screen, true);
    start_app(a, 1);
    WAIT(a, app_os_display(a) != NULL);
    app_os_rotate(a, 90);
    WAIT(a, app_os_display(a) && app_os_display(a)->orientation == 90);
    app_os_hdr(a, true);
    WAIT(a, a->toast.visible && a->toast.is_error);
    CHECK_TEXT(a->toast.message, "no HDR on a");
    app_support_report(a);
    WAIT(a, *pc.clipboard);
    app_stop(a);
}

static void test_lightbar(App *a) {
    plug_gaming(0, "a");
    set_bar(true);
    start_app(a, 1);
    WAIT(a, a->has_lightbar);
    CHECK(page_visible(a, PAGE_LIGHTBAR) && a->lightbar.presets.count > 0
          && a->lightbar.count == 1);
    size_t before = bar_writes();
    app_lightbar_front(a, true, 42, 5000);
    CHECK(a->lightbar.state.zones.front_on && a->lightbar.state.zones.brightness == 42);
    app_lightbar_rgb(a, true, EFFECT_STATIC, 1, 2, 3);
    WAIT(a, bar_writes() >= before + 2);
    CHECK(a->lightbar.state.zones.r == 1 && a->lightbar.state.zones.b == 3);
    app_lightbar_preset_save(a, a->lightbar.presets.at[0].name);
    app_lightbar_auto_mode(a, BAR_AUTO_APPS);
    CHECK(!app_lightbar_rule_add(a, " ", "Night"));
    CHECK(app_lightbar_rule_add(a, "game", a->lightbar.presets.at[1].name)
          && a->lightbar.automation.rule_count == 1);
    for (int i = 0; i < 12; i++)
        app_lightbar_night_slot_add(a, "Night");
    CHECK(a->lightbar.automation.slot_count == 10
          && a->lightbar.automation.slots[9].start_hour == 22);
    app_lightbar_slot_remove(a, 0);
    CHECK(a->lightbar.automation.slot_count == 9);
    app_rescan(a); // the answer has what was saved
    WAIT(a, !a->scanning && all_loaded(a, 1));
    CHECK(a->lightbar.automation.rule_count == 1 && a->lightbar.automation.mode == BAR_AUTO_APPS);
    app_lightbar_power(a, false);
    CHECK(!a->lightbar.state.zones.front_on && !a->lightbar.state.zones.rgb_on);
    app_stop(a);
    lightbar_config_save(&(LightbarConfig){0}, NULL);
}

static void test_shortcuts(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    CHECK(pc.key_count == 0);
    a->hotkeys.enabled = true;
    for (int i = 0; i < HK_COUNT; i++) {
        HotkeyBinding *b = &a->hotkeys.bindings[i];
        if (b->action == HK_BRIGHTNESS_UP)
            *b = (HotkeyBinding){HK_BRIGHTNESS_UP, true, {.ctrl = true, .alt = true, .key = "Up"}};
        if (b->action == HK_EZ_OSD_TOGGLE)
            *b = (HotkeyBinding){HK_EZ_OSD_TOGGLE, true, {.ctrl = true, .alt = true, .key = "O"}};
    }
    app_hotkeys_changed(a);
    CHECK(a->settings.hotkeys_enabled && settings_load().hotkeys_enabled
          && hotkeys_load(false).enabled);
    app_hotkey(a, id_of_key(MOD_CTRL | MOD_ALT, KEY_UP));
    WAIT(a, value_of(d, 0x10) > 50);
    WAIT(a,
         shown(a, 0, "brightness")->current == value_of(d, 0x10) && app_changed_count(a, 0) == 0);

    CHECK(id_of_key(MOD_CTRL | SHORTCUT_REPEATS, KEY_DOWN)
          < 0); // these are taken only while the monitor's menu is open
    app_hotkey(a, id_of_key(MOD_CTRL | MOD_ALT, 'O'));
    CHECK(id_of_key(MOD_CTRL | SHORTCUT_REPEATS, KEY_DOWN) >= 0);
    WAIT(a, value_of(d, 0xEB) == 1);
    app_hotkey(a, id_of_key(MOD_CTRL | SHORTCUT_REPEATS, KEY_DOWN));
    WAIT(a, value_of(d, 0xEB) == 3);
    app_hotkey(a, id_of_key(MOD_CTRL | MOD_ALT, 'O'));
    CHECK(id_of_key(MOD_CTRL | SHORTCUT_REPEATS, KEY_DOWN) < 0);
    app_hotkey(a, 12345);

    app_hotkeys_reset(a);
    CHECK(a->hotkeys.enabled && a->toast.undo == UNDO_HOTKEYS);
    app_undo(a);
    CHECK(id_of_key(MOD_CTRL | MOD_ALT, 'O') >= 0);
    CHECK_TEXT(a->toast.message, "Restored hotkey bindings");
    a->hotkeys.enabled = false;
    a->hotkeys.gamepad_osd = true;
    app_hotkeys_changed(a);
    CHECK(pc.key_count == 0 && !a->settings.hotkeys_enabled);

    press((Pad){.toggle = true});
    press((Pad){.a = true});
    WAIT(a, value_of(d, 0xEB) == 6);
    app_stop(a);
}

// ---- the local server

static Socket call_server(const char *line, size_t len) {
    Endpoint e;
    if (!CHECK(endpoint_read(&e))) return NO_SOCKET;
    Socket s = ipc_connect(&e, 1000);
    CHECK(s != NO_SOCKET);
    if (len) socket_write(s, line, len);
    return s;
}
static char *answer_to(const char *line, size_t len) {
    Socket s = call_server(line, len);
    char *answer = s == NO_SOCKET ? NULL : socket_read_line(&g_arena, s, 5000);
    if (s != NO_SOCKET) socket_close(s);
    return answer;
}
static char *ask_server(const char *line) {
    return ipc_send_line(&g_arena, line, 5000);
}
static bool answers_ok(const char *line) {
    return str_starts(ask_server(line), "{\"ok\":true");
}

static void test_server(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    CHECK(!daemon_activate_existing(-1, NULL, false));
    start_app(a, 1);
    CHECK(daemon_activate_existing(-1, NULL, false));
    CHECK_TEXT(ask_server("PING"), "OK");
    a->show_window = false;
    CHECK(daemon_activate_existing(0, "hotkeys", true));
    WAIT(a, a->show_window && a->page == PAGE_HOTKEYS);

    CHECK_TEXT(
        ask_server("CLI {\"cmd\":\"list\"}"),
        "{\"ok\":true,\"monitors\":[{\"index\":0,\"model\":\"XG27ACDMS\",\"id\":\"a\",\"manufacturer\":\"AUS\","
        "\"product_line\":\"Gaming\",\"is_asus\":true,\"is_oled\":true}]}");
    CHECK(answers_ok("CLI {\"cmd\":\"status\",\"all\":true}"));
    CHECK(answers_ok("CLI {\"cmd\":\"get\",\"feature\":\"brightness\"}"));
    CHECK(answers_ok("CLI {\"cmd\":\"set\",\"feature\":\"brightness\",\"value\":\"61\"}"));
    CHECK(value_of(d, 0x10) == 61);
    WAIT(a, app_feature(a, "brightness")->current == 61);
    CHECK(app_changed_count(a, 0) == 0); // what the tool sets is not a change to revert
    CHECK_TEXT(ask_server("CLI {\"cmd\":\"get\",\"feature\":\"nope\"}"),
               "{\"ok\":false,\"error\":\"unknown feature 'nope', see 'features --all'\"}");
    static const char *const BAD_REQUESTS[] = {"CLI {", "CLI {}", "CLI 5", "CLI {\"cmd\":\"set\"}",
                                               "CLI {\"cmd\":\"reboot\"}"};
    for (size_t i = 0; i < COUNT(BAD_REQUESTS); i++) {
        CHECK(str_starts(ask_server(BAD_REQUESTS[i]),
                         "{\"ok\":false,\"error\":\"invalid CLI request: "));
    }

    static const char *const STRANGERS[] = {
        "PING\n",     "AUTH 0123 PING\n",         "AUTH  PING\n", "SHOW\n", "\n",
        "\xFF\xFE\n", "CLI {\"cmd\":\"list\"}\n",
    };
    a->show_window = false;
    for (size_t i = 0; i < COUNT(STRANGERS); i++)
        CHECK(!answer_to(STRANGERS[i], strlen(STRANGERS[i])));
    CHECK(!ask_server("QUIT") && !ask_server("SHOW nope"));
    char *endless = arena_alloc(&g_arena, IPC_MAX_LINE + 4096);
    memset(endless, 'A', IPC_MAX_LINE + 4095);
    CHECK(!answer_to(endless, IPC_MAX_LINE + 4095));
    app_update(a);
    CHECK(!a->show_window);

    Socket silent = call_server(NULL, 0); // holds the line for half a second, not longer
    u64 before = now_ms();
    CHECK(daemon_activate_existing(-1, NULL, false)); // a second start waits for its turn
    CHECK(now_ms() - before < 3000);
    if (silent != NO_SOCKET) socket_close(silent);
    app_stop(a);
    CHECK(!path_exists(config_path(&g_arena, "daemon.addr"))
          && !daemon_activate_existing(-1, NULL, false));
}

// The caller gave up before the worker came to it: the answer has nobody to go to, and nothing may
// leak.
static void test_late_answer(void) {
    DaemonCall *late = new_call(), *unanswered = new_call();
    CHECK(!wait_for_answer(late, 20));
    daemon_call_answer(late, cli_error(daemon_call_arena(late), "too late"));
    daemon_call_answer(unanswered, NULL);
    CHECK(wait_for_answer(unanswered, 20) && !unanswered->reply);
    release_call(unanswered);
}

// ---- leaving

static void let_go_later(void *unused) {
    (void)unused;
    sleep_ms(100);
    set_flag(&hw.hold, false);
}

static void call_while_leaving(void *unused) {
    (void)unused;
    Arena t = {0};
    ipc_send_line(&t, "CLI {\"cmd\":\"set\",\"feature\":\"brightness\",\"value\":\"77\"}", 5000);
    arena_release(&t);
}

static void test_shutdown(App *a) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(a, 1);
    set_flag(&hw.hold, true);
    app_set_number(a, "brightness", 11);
    WAIT(a, write_is_waiting());
    app_set_number(a, "brightness", 12);
    app_set_number(a, "contrast", 13);
    app_save_profile(a, "Last");
    app_set(a, "vrr", "off");
    Thread helper, caller;
    CHECK(thread_start(&helper, let_go_later, NULL));
    app_stop(a); // finishes what was asked for before it goes
    thread_join(helper);
    CHECK(value_of(d, 0x10) == 12 && value_of(d, 0x12) == 13 && !(value_of(d, 0xFD) & 1));
    Profile saved;
    CHECK(profile_load(&g_arena, "Last", &saved, NULL));
    CHECK(a->quit && !events_pop(&(WorkerEvent){0}));

    start_app(a, 1); // a caller waits for its answer while the app goes
    set_flag(&hw.hold, true);
    CHECK(thread_start(&caller, call_while_leaving, NULL));
    WAIT(a, write_is_waiting());
    CHECK(thread_start(&helper, let_go_later, NULL));
    app_stop(a);
    thread_join(helper);
    thread_join(caller);
    CHECK(value_of(d, 0x10) == 77);

    for (int i = 0; i < 5; i++) { // leaving in the middle of the start
        app_start(a, &(AppOptions){.monitor = -1, .hidden = true, .page = "settings"});
        CHECK(!a->show_window && a->page == PAGE_SETTINGS);
        sleep_ms((u32)i * 3);
        app_stop(a);
    }
}

// ---- all of them

int main(void) {
    static void (*const SMALL[])(void) = {
        test_ids,           test_pages,           test_settings,
        test_theme,         test_slider_text,     test_baseline,
        test_footer,        test_locks,           test_show_commands,
        test_shortcut_keys, test_gamepad,         test_autostart,
        test_queue_order,   test_interrupts,      test_linked_monitors,
        test_blue_light,    test_revert,          test_crosshair_limits,
        test_osd_remote,    test_linked_settings, test_cli_updates_baselines,
        test_toggle_batch,  test_late_answer,
    };
    static void (*const WHOLE[])(App *a) = {
        test_optimistic_write, test_dragging,        test_unplugging,
        test_silent_monitor,   test_two_monitors,    test_compare_and_quit,
        test_confirmation,     test_profiles,        test_rules,
        test_automation,       test_system_controls, test_lightbar,
        test_shortcuts,        test_server,          test_shutdown,
    };
    if (!make_box()) {
        err_fmt("no folder to work in\n");
        return 1;
    }
    for (size_t i = 0; i < COUNT(SMALL); i++) {
        forget_everything();
        SMALL[i]();
    }
    for (size_t i = 0; i < COUNT(WHOLE); i++) {
        forget_everything();
        WHOLE[i](&g_app);
    }
    remove_tree(g_box);
    arena_release(&g_arena);
    return g_failed != 0;
}
