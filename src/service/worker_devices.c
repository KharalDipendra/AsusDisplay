// The worker's half of everything that is not a monitor setting: light bar, dial, factory report,
// ICC, operating system, updates.
#include "base/clock.h"
#include "base/error.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/thread.h"
#include "monitor/dial_owner.h"
#include "system/calibration.h"
#include "system/icc.h"
#include "worker.h"

// ---- light bar

typedef enum { LIGHT_FRONT, LIGHT_RGB, LIGHT_BOTH } Lights;

void worker_emit_lightbar(Worker *w, const char *active_preset) {
    WorkerEvent e = {.kind = WE_LIGHTBAR};
    if (w->bar_count) {
        LightbarView *view = e.data = NEW(&e.arena, LightbarView);
        *view = (LightbarView){
            .state = lightbar_state_copy(&e.arena, &w->bar),
            .count = w->bar_count,
            .presets = lightbar_presets_copy(&e.arena, &w->presets),
            .automation = lightbar_config_copy(&e.arena, &w->bar_auto),
            .active_preset = str_dup(&e.arena, active_preset),
        };
    }
    worker_emit(w, e);
}

static void close_bars(Worker *w) {
    for (size_t i = 0; i < w->bar_count; i++)
        hid_close(&w->bars[i]);
    w->bar_count = 0;
}

static bool find_bars(Worker *w) {
    close_bars(w);
    w->bar_count = lightbar_find(w->bars);
    return w->bar_count > 0;
}

// Several bars all show the same, so the first one speaks for them.
static void read_bar(Worker *w) {
    if (!w->bar_count) return;
    arena_reset(&w->bar_arena);
    lightbar_state(&w->bars[0], &w->bar_arena, &w->bar);
    w->presets = lightbar_presets_load(&w->bar_arena, w->bar.serial);
}

void worker_refresh_lightbar(Worker *w) {
    find_bars(w);
    read_bar(w);
    worker_emit_lightbar(w, NULL);
}

static bool write_bar(Hid *bar, const LightbarZones *z, Lights lights, Err *err) {
    switch (lights) {
    case LIGHT_FRONT:
        if (!z->front_on || !z->brightness) return lightbar_front_off(bar, err);
        return lightbar_set_white(bar, z->brightness, z->kelvin, err);
    case LIGHT_RGB:
        return z->rgb_on ? lightbar_set_rgb(bar, z->effect, z->r, z->g, z->b, err)
                         : lightbar_rgb_off(bar, err);
    case LIGHT_BOTH: return lightbar_apply(bar, z, err);
    }
    return false;
}

static bool write_bars(Worker *w, Lights lights, Err *err) {
    for (size_t i = 0; i < w->bar_count; i++)
        if (!write_bar(&w->bars[i], &w->bar.zones, lights, err)) return false;
    return true;
}

// Sends the wanted state in w->bar.zones. A bar that was unplugged and came back needs to be found
// again first.
static void apply_bar(Worker *w, Lights lights, const char *active_preset) {
    Err err;
    if (!w->bar_count && !find_bars(w)) {
        worker_emit_lightbar(w, NULL);
        worker_message(w, true, "Light bar not found");
        return;
    }
    if (!write_bars(w, lights, NULL)) {
        if (!find_bars(w)) {
            worker_emit_lightbar(w, NULL);
            worker_message(w, true, "Light bar disconnected");
            return;
        }
        if (!write_bars(w, lights, &err)) {
            close_bars(w);
            worker_emit_lightbar(w, NULL);
            worker_message(w, true, "Light bar update failed: %s", err.msg);
            return;
        }
    }
    worker_emit_lightbar(w, active_preset);
}

void worker_apply_bar_zones(Worker *w) {
    apply_bar(w, LIGHT_BOTH, NULL);
}

static LightbarPreset *preset_named(LightbarPresets presets, const char *name) {
    for (size_t i = 0; i < presets.count; i++)
        if (str_eqi(presets.at[i].name, name)) return &presets.at[i];
    return NULL;
}

void worker_apply_bar_preset(Worker *w, const char *name) {
    const LightbarPreset *p = preset_named(w->presets, name);
    if (!p) return;
    w->bar.zones = p->zones;
    apply_bar(w, LIGHT_BOTH, p->name);
}

static void save_bar_preset(Worker *w, const char *name) {
    LightbarPreset *p = preset_named(w->presets, name);
    Err err;
    if (p) p->zones = w->bar.zones;
    if (!lightbar_presets_save(w->bar.serial, &w->presets, &err)) {
        worker_message(w, true, "Couldn't save preset: %s", err.msg);
        return;
    }
    worker_emit_lightbar(w, name);
    worker_message(w, false, "Updated Light Bar preset \"%s\"", name);
}

static void reset_bar_preset(Worker *w, const char *name) {
    Arena t = {0};
    const LightbarPreset *original = preset_named(lightbar_default_presets(&t), name);
    LightbarPreset *p = preset_named(w->presets, name);
    if (original && p) {
        p->zones = original->zones;
        lightbar_presets_save(w->bar.serial, &w->presets, NULL);
        worker_apply_bar_preset(w, name);
    }
    arena_release(&t);
}

static void bar_command(Worker *w, const Command *c) {
    LightbarZones *z = &w->bar.zones;
    switch (c->kind) {
    case CMD_BAR_REFRESH: worker_refresh_lightbar(w); break;
    case CMD_BAR_POWER:
        z->front_on = c->on;
        z->rgb_on = c->on && z->rgb_on;
        worker_apply_bar_zones(w);
        break;
    case CMD_BAR_BRIGHTNESS:
        z->front_on = c->number > 0;
        z->brightness = (u8)CLAMP(c->number, 0, 100);
        apply_bar(w, LIGHT_FRONT, NULL);
        break;
    case CMD_BAR_FRONT:
        z->front_on = c->zones.front_on && c->zones.brightness > 0;
        z->brightness = MIN(c->zones.brightness, 100);
        z->kelvin = CLAMP(c->zones.kelvin, 2700, 6500);
        apply_bar(w, LIGHT_FRONT, NULL);
        break;
    case CMD_BAR_RGB:
        z->rgb_on = c->zones.rgb_on;
        z->effect = c->zones.effect;
        z->r = c->zones.r;
        z->g = c->zones.g;
        z->b = c->zones.b;
        apply_bar(w, LIGHT_RGB, NULL);
        break;
    case CMD_BAR_PRESET_APPLY: worker_apply_bar_preset(w, c->text); break;
    case CMD_BAR_PRESET_SAVE: save_bar_preset(w, c->text); break;
    case CMD_BAR_PRESET_RESET: reset_bar_preset(w, c->text); break;
    default: break;
    }
}

// ---- dial

static void emit_dial(Worker *w, const DialInfo *info) {
    WorkerEvent e = {.kind = WE_DIAL};
    if (info) {
        DialInfo *copy = e.data = NEW(&e.arena, DialInfo);
        *copy = *info;
    }
    worker_emit(w, e);
}

static void close_dial(Worker *w) {
    if (w->has_dial) hid_close(&w->dial);
    w->has_dial = false;
}

static bool find_dial(Worker *w) {
    close_dial(w);
    return w->has_dial = dial_open(&w->dial);
}

void worker_refresh_dial(Worker *w) {
    DialInfo info;
    bool ok = find_dial(w) && dial_info(&w->dial, &info, NULL);
    if (!ok) close_dial(w);
    emit_dial(w, ok ? &info : NULL);
}

// What to change on the dial: its mode, or the vibration when `mode` is 0.
typedef struct {
    DialMode mode;
    bool vibration;
} DialChange;

static bool write_dial(Worker *w, DialChange c, Err *err) {
    return c.mode ? dial_set_mode(&w->dial, c.mode, err)
                  : dial_set_vibration(&w->dial, c.vibration, err);
}

static bool change_dial(Worker *w, const char *what, DialChange c) {
    Err err;
    if (!w->has_dial && !find_dial(w)) return false;
    if (!write_dial(w, c, NULL)) {
        bool found = find_dial(w);
        if (!found || !write_dial(w, c, &err)) {
            close_dial(w);
            emit_dial(w, NULL);
            if (found) worker_message(w, true, "%s: %s", what, err.msg);
            return false;
        }
    }
    DialInfo info;
    emit_dial(w, dial_info(&w->dial, &info, NULL) ? &info : NULL);
    return true;
}

static void set_dial_mode(Worker *w, DialMode mode) {
    bool done = change_dial(w, "Dial mode change failed", (DialChange){.mode = mode});
    Monitor *m = worker_monitor(w, w->active);
    if (done && mode == DIAL_OSD && m) monitor_claim_dial(m);
}

// In the mode "OSD" the computer has to pass on what the dial does to the monitor.
void worker_poll_dial(Worker *w) {
    u8 report[DIAL_REPORT_LEN];
    DialAction actions[DIAL_MAX_ACTIONS];
    int len = 0;
    while (w->has_dial && (len = hid_read(&w->dial, report, sizeof report, 0, NULL)) > 0) {
        size_t count = dial_parse_report(report, (size_t)len, actions);
        for (size_t i = 0; i < count && w->monitor_count; i++)
            worker_osd_key(w, MIN(w->active, w->monitor_count - 1), actions[i]);
    }
    if (len >= 0) return;
    close_dial(w); // unplugged; worker_reconnect() finds it again
    emit_dial(w, NULL);
}

void worker_reconnect(Worker *w) {
    if (!w->bar_count && find_bars(w)) {
        read_bar(w);
        worker_emit_lightbar(w, NULL);
    }
    if (w->has_dial) return;
    DialInfo info;
    if (find_dial(w) && dial_info(&w->dial, &info, NULL))
        emit_dial(w, &info);
    else
        close_dial(w);
}

// ---- factory report, ICC, calibration

static const char *serial_of(const Monitor *m) {
    return m->has_edid && m->edid.has_serial ? m->edid.serial : NULL;
}

static void fetch_color_report(Worker *w, size_t index) {
    const Monitor *m = worker_monitor(w, index);
    if (!m) return;
    if (!serial_of(m)) {
        worker_message(w, true, "Monitor serial number missing from EDID");
        return;
    }
    WorkerEvent e = {.kind = WE_COLOR_REPORT, .monitor = index};
    ColorReport *report = e.data = NEW(&e.arena, ColorReport);
    Err err;
    if (!color_report_fetch(&e.arena, serial_of(m), report, &err)) {
        arena_release(&e.arena);
        worker_message(w, true, "Color report unavailable: %s", err.msg);
        return;
    }
    worker_message(w, false, "Loaded factory report for %s", report->model);
    worker_emit(w, e);
}

void worker_emit_icc(Worker *w) {
    WorkerEvent e = {.kind = WE_ICC};
    StrList list = icc_list(&e.arena);
    e.data = list.at;
    e.count = list.len;
    worker_emit(w, e);
}

static void install_icc(Worker *w, const char *path) {
    Arena t = {0};
    Err err;
    const char *installed = icc_install(&t, path, &err);
    if (installed) {
        worker_emit_icc(w);
        worker_message(w, false, "Installed ICC profile %s", installed);
    } else {
        worker_message(w, true, "ICC install failed: %s", err.msg);
    }
    arena_release(&t);
}

static void launch_calibration(Worker *w, size_t index) {
    const Monitor *m = worker_monitor(w, index);
    if (!m) return;
    Arena t = {0};
    Err err;
    const char *done = proart_calibration_launch(&t, m->model, serial_of(m), NULL, &err);
    worker_message(w, !done, "%s", done ? done : err.msg);
    arena_release(&t);
}

// ---- operating system

static OsDisplay *displays_copy(Arena *a, const OsDisplay *from, size_t count) {
    OsDisplay *copy = NEW_ARRAY(a, OsDisplay, count);
    for (size_t i = 0; i < count; i++) {
        copy[i] = from[i];
        copy[i].id = str_dup(a, from[i].id);
        copy[i].name = str_dup(a, from[i].name);
    }
    return copy;
}

void worker_emit_os(Worker *w) {
    arena_reset(&w->os_arena);
    w->displays = os_displays(&w->os_arena, &w->display_count);
    WorkerEvent e = {.kind = WE_OS};
    OsInfo *info = e.data = NEW(&e.arena, OsInfo);
    info->displays = displays_copy(&e.arena, w->displays, w->display_count);
    info->count = w->display_count;
    info->themes = os_themes();
    info->has_taskbar = os_taskbar_autohide(&info->taskbar_autohide, NULL);
    worker_emit(w, e);
}

static void show_os_result(Worker *w, bool ok, const Err *err) {
    if (ok)
        worker_emit_os(w);
    else
        worker_message(w, true, "%s", err->msg);
}

static void set_os_hdr(Worker *w, size_t index, bool on) {
    enum { SETTLE_MS = 250 }; // the monitor loses the picture for a moment
    const Monitor *m = worker_monitor(w, index);
    Err err;
    if (!m) return;
    bool ok = os_set_hdr(m->id, on, &err);
    show_os_result(w, ok, &err);
    if (!ok || !w->monitors[index].loaded) return;
    sleep_ms(m->skip_sleeps ? 0 : SETTLE_MS);
    worker_load(w, index);
}

static void rotate(Worker *w, size_t index, u16 degrees) {
    const Monitor *m = worker_monitor(w, index);
    Err err;
    if (m) show_os_result(w, os_rotate(m->id, m->connector, degrees, &err), &err);
}

// ---- updates

// Checking and downloading take a while, so they get a thread of their own that ends by itself.
typedef struct {
    Arena arena;
    bool by_hand;
    UpdateInfo info;
} UpdateJob;

static void run_update_job(Worker *w, UpdateJob job, void (*work)(void *),
                           WorkerEventKind failure) {
    UpdateJob *own = NEW(&job.arena, UpdateJob);
    *own = job;
    Thread t;
    if (thread_start(&t, work, own)) {
        thread_detach(t);
        return;
    }
    Arena arena = own->arena;
    arena_release(&arena);
    worker_emit(
        w, (WorkerEvent){.kind = failure, .on = job.by_hand, .text = "couldn't start a thread"});
}

static void check_update(void *arg) {
    UpdateJob *job = arg;
    Arena arena = job->arena;
    bool by_hand = job->by_hand;
    WorkerEvent e = {.kind = WE_UPDATE_INFO, .on = by_hand};
    UpdateInfo *info = e.data = NEW(&e.arena, UpdateInfo);
    Err err;
    if (!update_check(&e.arena, info, &err)) {
        e.kind = WE_UPDATE_CHECK_FAILED;
        e.text = str_dup(&e.arena, err.msg);
    }
    events_push(e);
    arena_release(&arena);
}

static void apply_update(void *arg) {
    UpdateJob *job = arg;
    Arena arena = job->arena;
    WorkerEvent e = {.kind = WE_UPDATE_FAILED};
    UpdateOutcome outcome;
    Err err;
    if (update_apply(&arena, &job->info, true, false, &outcome, &err)) {
        e.kind = outcome.restarting ? WE_UPDATE_RESTART : WE_UPDATE_MANUAL;
        e.text = str_dup(&e.arena, outcome.message);
        e.url = str_dup(&e.arena, outcome.url);
    } else {
        e.text = str_dup(&e.arena, err.msg);
    }
    events_push(e);
    arena_release(&arena);
}

void worker_check_update(Worker *w, bool by_hand) {
    run_update_job(w, (UpdateJob){.by_hand = by_hand}, check_update, WE_UPDATE_CHECK_FAILED);
}

static void start_apply(Worker *w, const UpdateInfo *info) {
    WorkerEvent e = {.kind = WE_UPDATE_PROGRESS};
    e.text = str_fmt(&e.arena, "Downloading %s…", info->tag);
    worker_emit(w, e);
    UpdateJob job = {.by_hand = true};
    job.info = update_copy(&job.arena, info);
    run_update_job(w, job, apply_update, WE_UPDATE_FAILED);
}

// ---- commands

void worker_device_command(Worker *w, Command *c) {
    Err err;
    switch (c->kind) {
    case CMD_COLOR_REPORT: fetch_color_report(w, c->monitor); break;
    case CMD_ICC_REFRESH: worker_emit_icc(w); break;
    case CMD_ICC_INSTALL: install_icc(w, c->path); break;
    case CMD_CALIBRATION: launch_calibration(w, c->monitor); break;
    case CMD_DIAL_REFRESH: worker_refresh_dial(w); break;
    case CMD_DIAL_MODE: set_dial_mode(w, (DialMode)c->number); break;
    case CMD_DIAL_VIBRATION:
        change_dial(w, "Dial haptic toggle failed", (DialChange){.vibration = c->on});
        break;
    case CMD_OS_REFRESH: worker_emit_os(w); break;
    case CMD_OS_HDR: set_os_hdr(w, c->monitor, c->on); break;
    case CMD_OS_ROTATE: rotate(w, c->monitor, (u16)c->number); break;
    case CMD_OS_TASKBAR: show_os_result(w, os_set_taskbar_autohide(c->on, &err), &err); break;
    case CMD_OS_THEMES:
        show_os_result(w, os_set_system_theme(c->on, &err) && os_set_app_theme(c->keep, &err),
                       &err);
        break;
    case CMD_UPDATE_CHECK:
        w->due[TIMER_UPDATE] = 0; // the next one by itself comes a full period later
        worker_check_update(w, c->on);
        break;
    case CMD_UPDATE_APPLY: start_apply(w, c->data); break;
    default: bar_command(w, c); break;
    }
}
