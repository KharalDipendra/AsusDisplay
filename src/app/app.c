// The running app: start and end, what the worker reports, and everything that ends by itself after
// a while.
#include "app_parts.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/text.h"
#include "desktop/overlay.h"
#include "desktop/window.h"

// ---- talking to the worker and to the person

u32 app_send(App *a, CommandKind kind) {
    return commands_push((Command){.kind = kind, .monitor = a->active});
}

u32 app_send_text(App *a, CommandKind kind, const char *text) {
    Command c = {.kind = kind, .monitor = a->active};
    c.text = str_dup(&c.arena, text);
    return commands_push(c);
}
u32 app_send_path(App *a, CommandKind kind, const char *path) {
    Command c = {.kind = kind, .monitor = a->active};
    c.path = str_dup(&c.arena, path);
    return commands_push(c);
}

static void show_toast(App *a, bool is_error, UndoKind undo, const char *fmt, va_list args) {
    enum {
        SHORT_MS = 4000,
        LONG_MS = 8000
    }; // errors take longer to read, and Undo needs time to decide
    Arena t = {0};
    Buf text = {.arena = &t};
    buf_vfmt(&text, fmt, args);
    a->toast = (Toast){.visible = true, .is_error = is_error, .undo = undo};
    copy_text(a->toast.message, sizeof a->toast.message, buf_str(&text));
    a->toast_until = now_ms() + (is_error || undo != UNDO_NONE ? LONG_MS : SHORT_MS);
    a->dirty = true;
    arena_release(&t);
}
void app_toast(App *a, bool is_error, UndoKind undo, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    show_toast(a, is_error, undo, fmt, args);
    va_end(args);
}
void app_message(App *a, bool is_error, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    show_toast(a, is_error, UNDO_NONE, fmt, args);
    va_end(args);
}

// ---- monitors come and go

// The strings of the event become the app's own: its arena takes the place of the old one.
static void keep_arena(Arena *own, WorkerEvent *e) {
    arena_release(own);
    *own = e->arena;
    e->arena = (Arena){0};
}

static void release_monitor(AppMonitor *m) {
    Arena *arenas[] = {&m->features_arena, &m->baselines_arena, &m->firmware_arena,
                       &m->report_arena};
    for (size_t i = 0; i < COUNT(arenas); i++)
        arena_release(arenas[i]);
}

// A factory report never changes, so it stays with its monitor.
static void move_report(AppMonitor *to, AppMonitor *from) {
    to->report = from->report;
    to->report_arena = from->report_arena;
    from->report = NULL;
    from->report_arena = (Arena){0};
}

static size_t find_monitor(const AppMonitor *list, size_t count, const char *id) {
    size_t i = 0;
    while (i < count && !str_eq(list[i].id, id))
        i++;
    return i;
}

static void on_monitors(App *a, WorkerEvent *e) {
    const MonitorInfo *infos = e->data;
    AppMonitor *list = NEW_ARRAY(&e->arena, AppMonitor, e->count);
    size_t active = a->active;
    bool still_there = false;
    for (size_t i = 0; i < e->count; i++) {
        const MonitorInfo *info = &infos[i];
        list[i] = (AppMonitor){
            .id = info->id,
            .model = info->model,
            .connector = info->connector,
            .serial = info->serial,
            .line = info->line,
            .is_oled = info->is_oled,
            .is_dock = info->is_dock,
            .is_self_calibrating = info->is_self_calibrating,
        };
        size_t before = find_monitor(a->monitors, a->monitor_count, info->id);
        if (before == a->monitor_count) continue;
        move_report(&list[i], &a->monitors[before]);
        if (before != a->active) continue;
        active = i;
        still_there = true;
    }
    for (size_t i = 0; i < a->monitor_count; i++)
        release_monitor(&a->monitors[i]);
    a->monitors = list;
    a->monitor_count = e->count;
    a->active = active < e->count ? active : 0;
    if (!still_there) a->confirm.visible = false; // the question was about a monitor that is gone
    a->scanning = false;
    a->idle_dimmed = false;
    copy_text(a->discovery_hint, sizeof a->discovery_hint, e->text ? e->text : "");
    keep_arena(&a->monitors_arena, e);
    app_sync_theme(a);
    app_sync_target_mode(a);
    a->tray_changed = true;
    if (!a->monitor_count) return;
    app_send(a, CMD_SET_ACTIVE);
    app_send(a, CMD_LOAD);
}

// ---- settings of a monitor

static bool is_newer(const FeatureState *f, u32 seq) {
    return f && f->pending_seq > seq;
}

// The value as it was sent a moment ago, which this answer cannot know about yet.
static void keep_sent_value(FeatureState *f, const FeatureState *sent) {
    f->current = sent->current;
    f->on = sent->on;
    f->selected = sent->selected;
    f->pending_seq = sent->pending_seq;
    f->pending_since = sent->pending_since;
    copy_text(f->text, sizeof f->text, sent->text);
}

static void follow_monitor_language(App *a) {
    const FeatureState *f = a->settings.sync_osd_language ? app_feature(a, "language") : NULL;
    Language l;
    if (f && f->selected && language_from_osd(f->selected, &l)) a->settings.language = l;
}

static void on_loaded(App *a, AppMonitor *m, WorkerEvent *e) {
    FeatureState *list = e->data;
    bool mode_pending = false;
    if (e->on) m->baseline_count = 0;
    for (size_t i = 0; i < e->count; i++) {
        if (e->on) baseline_take(m, &list[i]);
        const FeatureState *before = monitor_feature_state(m, list[i].def.key);
        if (!is_newer(before, e->seq)) continue;
        keep_sent_value(&list[i], before);
        mode_pending |= str_eq(list[i].def.key, "mode");
    }
    m->features = list;
    m->feature_count = e->count;
    m->loaded = true;
    m->failed = false;
    m->reloading_mode = mode_pending;
    a->discovery_hint[0] = 0;
    keep_arena(&m->features_arena, e);
    if (m == app_monitor(a)) follow_monitor_language(a);
    a->tray_changed = true;
}

static void on_features(App *a, AppMonitor *m, const WorkerEvent *e) {
    const FeatureState *list = e->data;
    if (e->on && !is_newer(monitor_feature_state(m, "mode"), e->seq)) m->reloading_mode = false;
    for (size_t i = 0; i < e->count; i++) {
        FeatureState *f = monitor_feature_state(m, list[i].def.key);
        if (f && !is_newer(f, e->seq)) *f = list[i];
    }
    a->tray_changed = true;
}

static void on_write_done(AppMonitor *m, const WorkerEvent *e) {
    FeatureState *f = monitor_feature_state(m, e->key);
    if (!f || is_newer(f, e->seq)) return;
    f->pending_seq = 0;
    if (str_eq(e->key, "mode")) m->reloading_mode = false;
}

static void on_failed(App *a, AppMonitor *m, const WorkerEvent *e) {
    m->failed = true;
    m->reloading_mode = false;
    for (size_t i = 0; i < m->feature_count; i++)
        m->features[i].pending_seq = 0;
    if (e->text) copy_text(a->discovery_hint, sizeof a->discovery_hint, e->text);
    a->tray_changed = true;
}

static void on_baseline(AppMonitor *m, const WorkerEvent *e) {
    const FeatureState *list = e->data;
    if (e->kind == WE_BASELINE) m->baseline_count = 0;
    for (size_t i = 0; i < e->count; i++)
        baseline_take(m, &list[i]);
}

static void on_monitor_event(App *a, WorkerEvent *e) {
    if (e->monitor >= a->monitor_count) return;
    AppMonitor *m = &a->monitors[e->monitor];
    switch (e->kind) {
    case WE_LOADED: on_loaded(a, m, e); break;
    case WE_FAILED: on_failed(a, m, e); break;
    case WE_FEATURES: on_features(a, m, e); break;
    case WE_WRITE_DONE: on_write_done(m, e); break;
    case WE_BASELINE:
    case WE_BASELINE_FEATURE: on_baseline(m, e); break;
    case WE_COMPARING: m->comparing = e->on; break;
    case WE_FIRMWARE:
        m->firmware = e->data;
        keep_arena(&m->firmware_arena, e);
        break;
    case WE_COLOR_REPORT:
        m->report = e->data;
        keep_arena(&m->report_arena, e);
        break;
    default: break;
    }
}

// ---- devices and rules

// What was changed here since the worker looked is kept, or a colour slider would jump back while
// it is dragged.
static void on_lightbar(App *a, WorkerEvent *e) {
    LightbarView *view = e->data;
    if (view && a->has_lightbar && e->seq < a->seq_lightbar)
        view->state.zones = a->lightbar.state.zones;
    if (view && a->has_lightbar && e->seq < a->seq_lightbar_auto) {
        view->automation = lightbar_config_copy(&e->arena, &a->lightbar.automation);
    }
    a->lightbar_loaded = true;
    a->has_lightbar = view != NULL;
    a->lightbar = view ? *view : (LightbarView){0};
    keep_arena(&a->lightbar_arena, e);
    a->tray_changed = true;
}

static void on_appsync(App *a, WorkerEvent *e) {
    if (e->seq < a->seq_appsync) return;
    a->appsync = *(AppSync *)e->data;
    a->appsync_match = e->text;
    keep_arena(&a->appsync_arena, e);
    app_note_ids(a);
}

static void on_schedule(App *a, WorkerEvent *e) {
    if (e->seq < a->seq_schedule) return;
    a->schedule = *(Schedule *)e->data;
    a->schedule_active = e->text;
    keep_arena(&a->schedule_arena, e);
    app_note_ids(a);
}

static void on_dial(App *a, const WorkerEvent *e) {
    a->dial_loaded = true;
    a->has_dial = e->data != NULL;
    if (e->data) a->dial = *(DialInfo *)e->data;
}

static void on_os(App *a, WorkerEvent *e) {
    const OsInfo *info = e->data;
    a->os_displays = info->displays;
    a->os_display_count = info->count;
    a->os_themes = info->themes;
    a->has_taskbar = info->has_taskbar;
    a->taskbar_autohide = info->taskbar_autohide;
    keep_arena(&a->os_arena, e);
    app_sync_target_mode(a);
}

// ---- updates, and what comes from outside

static void on_update_info(App *a, WorkerEvent *e) {
    a->has_update = true;
    a->update = *(UpdateInfo *)e->data;
    keep_arena(&a->update_arena, e);
    a->update_checking = false;
    if (!e->on) return;
    if (a->update.available)
        a->update_dismissed[0] = 0;
    else
        app_message(a, false, "AsusDisplay %s is up to date", a->update.current);
}

static void on_update_event(App *a, WorkerEvent *e) {
    char *applying = a->update_applying;
    switch (e->kind) {
    case WE_UPDATE_INFO: on_update_info(a, e); break;
    case WE_UPDATE_CHECK_FAILED:
        if (!e->on) break; // nobody asked, so nobody needs to know
        a->update_checking = false;
        app_message(a, true, "Update check failed: %s", e->text);
        break;
    case WE_UPDATE_PROGRESS: copy_text(applying, sizeof a->update_applying, e->text); break;
    case WE_UPDATE_FAILED:
        applying[0] = 0;
        app_message(a, true, "Update failed: %s", e->text);
        break;
    case WE_UPDATE_MANUAL:
        applying[0] = 0;
        app_message(a, false, "%s", e->text);
        if (e->url) open_url(e->url);
        break;
    case WE_UPDATE_RESTART:
        copy_text(applying, sizeof a->update_applying, e->text);
        a->quit = true;
        break;
    default: break;
    }
}

static void on_show(App *a, const WorkerEvent *e) {
    Page page;
    if (e->number >= 0) app_select_monitor(a, (size_t)e->number);
    if (page_parse(e->text, &page)) app_show_page(a, page);
    a->show_window = true;
}

static void on_event(App *a, WorkerEvent *e) {
    switch (e->kind) {
    case WE_MONITORS: on_monitors(a, e); break;
    case WE_LOADED:
    case WE_FAILED:
    case WE_FEATURES:
    case WE_WRITE_DONE:
    case WE_BASELINE:
    case WE_BASELINE_FEATURE:
    case WE_COMPARING:
    case WE_FIRMWARE:
    case WE_COLOR_REPORT: on_monitor_event(a, e); break;
    case WE_IDLE_DIM: a->idle_dimmed = e->on; break;
    case WE_LIGHTBAR: on_lightbar(a, e); break;
    case WE_PROFILES:
        a->profiles = *(Profiles *)e->data;
        keep_arena(&a->profiles_arena, e);
        a->tray_changed = true;
        break;
    case WE_APPSYNC: on_appsync(a, e); break;
    case WE_INSTALLED_APPS:
        a->installed_apps = e->data;
        a->installed_app_count = e->count;
        keep_arena(&a->apps_arena, e);
        break;
    case WE_SCHEDULE: on_schedule(a, e); break;
    case WE_ZENSCREEN:
        if (e->seq >= a->seq_zenscreen) a->zenscreen = *(ZenConfig *)e->data;
        break;
    case WE_ICC:
        a->icc_profiles = e->data;
        a->icc_count = e->count;
        keep_arena(&a->icc_arena, e);
        break;
    case WE_DIAL: on_dial(a, e); break;
    case WE_OS: on_os(a, e); break;
    case WE_REPORT:
        clipboard_set(e->text);
        app_message(a, false, "Support report copied to the clipboard");
        break;
    case WE_READY_TO_QUIT: a->quit = true; break;
    case WE_UPDATE_INFO:
    case WE_UPDATE_CHECK_FAILED:
    case WE_UPDATE_PROGRESS:
    case WE_UPDATE_FAILED:
    case WE_UPDATE_MANUAL:
    case WE_UPDATE_RESTART: on_update_event(a, e); break;
    case WE_MESSAGE: app_message(a, e->on, "%s", e->text); break;
    case WE_SHOW: on_show(a, e); break;
    case WE_OSD_KEY: app_osd_key(a, (u16)e->number); break;
    }
}

// ---- timers

static bool passed(u64 *until, u64 now) {
    if (!*until || now < *until) return false;
    *until = 0;
    return true;
}

// "Syncing…" appears when an answer takes long. Finds the next setting for which that time comes.
static void rearm_badge(App *a) {
    for (size_t m = 0; m < a->monitor_count; m++) {
        for (size_t i = 0; i < a->monitors[m].feature_count; i++) {
            const FeatureState *f = &a->monitors[m].features[i];
            if (f->pending_seq && !feature_pending(f)) app_wake_for_badge(a, f->pending_since);
        }
    }
}

static void run_timers(App *a) {
    u64 now = now_ms();
    if (passed(&a->toast_until, now)) {
        a->toast.visible = false;
        a->dirty = true;
    }
    if (passed(&a->linger_until, now)) {
        for (size_t i = 0; i < a->monitor_count; i++)
            a->monitors[i].footer_linger = false;
        a->dirty = true;
    }
    if (passed(&a->badge_at, now)) {
        rearm_badge(a);
        a->dirty = true;
    }
}

int app_next_timeout(const App *a) {
    const u64 times[] = {a->toast_until, a->linger_until, a->badge_at};
    u64 next = 0, now = now_ms();
    for (size_t i = 0; i < COUNT(times); i++)
        if (times[i] && (!next || times[i] < next)) next = times[i];
    if (!next) return -1;
    return next > now ? (int)(next - now) : 0;
}

void app_update(App *a) {
    WorkerEvent e;
    bool any = false;
    while (!a->quit && events_pop(&e)) {
        on_event(a, &e);
        arena_release(&e.arena);
        any = true;
    }
    if (any) {
        app_sync_footer(a);
        app_sync_pages(a);
        a->dirty = true;
    }
    run_timers(a);
}

// ---- start and end

void app_start(App *a, const AppOptions *o) {
    *a = (App){
        .dirty = true,
        .tray_changed = true,
        .show_window = !o->hidden,
        .settings = settings_load(),
        .autostart = autostart_enabled(),
        .active = o->monitor > 0 ? (size_t)o->monitor : 0,
        .scanning = true,
        .appsync = {.default_mode = -1},
        .next_id = 1,
    };
    a->sent_settings = a->settings;
    a->hotkeys = hotkeys_load(a->settings.hotkeys_enabled);
    page_parse(o->page, &a->page);
    app_sync_theme(a);
    app_sync_pages(a);
    events_open();
    worker_start(&a->settings, o->all_vcp);
    daemon_start();
    shortcuts_apply(&a->hotkeys);
    gamepad_enable(a->hotkeys.gamepad_osd);
}

void app_stop(App *a) {
    enum { PATIENCE_MS = 5000 };
    shortcuts_stop();
    gamepad_enable(false);
    overlay_target_mode(NULL);
    worker_stop(PATIENCE_MS);
    daemon_stop();
    events_close();
    for (size_t i = 0; i < a->monitor_count; i++)
        release_monitor(&a->monitors[i]);
    Arena *arenas[] = {&a->monitors_arena, &a->lightbar_arena, &a->profiles_arena,
                       &a->schedule_arena, &a->appsync_arena,  &a->apps_arena,
                       &a->icc_arena,      &a->os_arena,       &a->update_arena,
                       &a->undo_arena};
    for (size_t i = 0; i < COUNT(arenas); i++)
        arena_release(arenas[i]);
    *a = (App){.quit = true};
}

void app_window_shown(App *a, bool visible) {
    if (a->window_visible != visible) a->tray_changed = true;
    a->window_visible = visible;
    a->show_window = false;
    a->dirty |= visible;
    if (!visible) { // it opens again on the first page, without an old question
        a->confirm.visible = false;
        a->page = PAGE_PICTURE;
    }
    if (visible && !a->installed_app_count)
        app_send(a, CMD_INSTALLED_APPS); // takes a while, and only the window needs it
}

void app_displays_changed(App *a) {
    app_send(a, CMD_CHECK_DISPLAYS);
}

void app_request_quit(App *a) {
    size_t changed = 0;
    for (size_t i = 0; i < a->monitor_count; i++)
        changed += app_changed_count(a, i);
    if (!changed) {
        a->quit = true;
        return;
    }
    if (a->quit_dialog == QUIT_NONE) a->quit_dialog = QUIT_ASK;
    a->show_window = a->dirty = true;
}
void app_quit_cancel(App *a) {
    if (a->quit_dialog == QUIT_ASK) a->quit_dialog = QUIT_NONE;
    a->dirty = true;
}
void app_quit_revert(App *a) {
    a->quit_dialog = QUIT_REVERTING;
    a->dirty = true;
    app_send(a, CMD_REVERT_AND_QUIT);
}
void app_quit_keep(App *a) {
    a->quit = true;
}
