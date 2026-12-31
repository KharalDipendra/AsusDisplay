// What a person can do to monitors, devices and the app itself. The result is shown at once and
// sent to the worker.
#include "app_parts.h"
#include "base/error.h"
#include "base/number.h"
#include "base/text.h"
#include "desktop/overlay.h"
#include "desktop/window.h"
#include <stdio.h>

// ---- choosing a monitor

void app_rescan(App *a) {
    a->scanning = a->dirty = true;
    app_send(a, CMD_DISCOVER);
    app_send(a, CMD_BAR_REFRESH);
}

void app_select_monitor(App *a, size_t monitor) {
    if (monitor >= a->monitor_count) return;
    if (monitor != a->active)
        a->confirm.visible = false; // the question was about the other monitor
    a->active = monitor;
    a->monitors[monitor].footer_linger = false;
    a->tray_changed = a->dirty = true;
    app_sync_pages(a);
    app_sync_theme(a);
    app_sync_target_mode(a);
    app_send(a, CMD_SET_ACTIVE);
    app_send(a, CMD_LOAD);
}

void app_identify(App *a) {
    const Palette *palette = palette_named(a->palette);
    const BadgeColors colors = {palette->surface, palette->accent, palette->text};
    for (size_t i = 0; i < a->os_display_count; i++) {
        const ScreenRect *s = &a->os_displays[i].work_area;
        overlay_identify((Rect){s->x, s->y, s->w, s->h}, (int)i + 1, colors);
    }
}

// ---- writing a setting

static u32 send_write(size_t monitor, const char *key, const char *input, bool force, bool keep) {
    Command c = {.kind = CMD_WRITE, .monitor = monitor, .force = force, .keep = keep};
    copy_text(c.key, sizeof c.key, key);
    copy_text(c.input, sizeof c.input, input);
    return commands_push(c);
}

static void send_and_mark(App *a, size_t monitor, const char *key, const char *input, bool force,
                          bool keep) {
    a->monitors[monitor].footer_no_linger = false;
    app_mark_pending(a, &a->monitors[monitor], key, send_write(monitor, key, input, force, keep));
}

static void show_expected(FeatureState *f, const char *input) {
    i64 number;
    const Choice *choice;
    switch ((Kind)f->def.kind) {
    case KIND_CONTINUOUS:
        if (parse_number(input, &number) && number >= 0 && number <= UINT16_MAX)
            feature_set_current(f, (u16)number);
        break;
    case KIND_TOGGLE: f->on = str_eq(input, "on"); break;
    case KIND_ENUM:
        choice = feature_choice_named(f, input);
        if (!choice) break;
        f->selected = choice->name;
        copy_text(f->text, sizeof f->text, choice->label);
        break;
    default: break;
    }
}

// Red, green and blue can only be changed while Color Temperature is set to User. ProArt monitors
// have no such rule.
static void show_expected_gains(AppMonitor *m, bool user_temperature) {
    static const char *const GAINS[] = {"red", "green", "blue"};
    if (m->line == LINE_PROART) return;
    for (size_t i = 0; i < COUNT(GAINS); i++) {
        FeatureState *f = monitor_feature_state(m, GAINS[i]);
        if (!f) continue;
        if (!user_temperature) {
            f->lock = LOCK_COLOR_TEMP;
            copy_text(f->lock_text, sizeof f->lock_text, "Set Color Temperature to User");
        } else if (f->lock == LOCK_COLOR_TEMP) {
            f->lock = LOCK_NONE;
        }
    }
}

// All monitors move by the same amount, so one that was darker stays darker.
static void write_all_brightness(App *a, i64 value, bool force, bool keep) {
    const FeatureState *active = app_feature(a, "brightness");
    i64 moved = active ? value - active->current : 0;
    for (size_t i = 0; i < a->monitor_count; i++) {
        FeatureState *f = monitor_feature_state(&a->monitors[i], "brightness");
        bool known = f && f->supported, relative = active && known && i != a->active;
        i64 target = relative ? f->current + moved : value;
        i64 most = known && (relative || i == a->active) ? MAX(f->max, 1) : 100;
        char input[16];
        snprintf(input, sizeof input, "%d", (int)CLAMP(target, 0, most));
        if (f) show_expected(f, input);
        send_and_mark(a, i, "brightness", input, force, keep);
    }
}

static void write_setting(App *a, const char *key, const char *input, bool force, bool keep) {
    AppMonitor *m = app_monitor(a);
    i64 number;
    if (!m) return;
    if (a->settings.sync_brightness && a->monitor_count > 1 && str_eq(key, "brightness")
        && parse_number(input, &number)) {
        write_all_brightness(a, number, force, keep);
    } else {
        FeatureState *f = monitor_feature_state(m, key);
        if (f) show_expected(f, input);
        if (str_eq(key, "color-temp")) show_expected_gains(m, str_eqi(input, "user"));
        send_and_mark(a, a->active, key, input, force, keep);
    }
    app_sync_footer(a);
    a->tray_changed = a->dirty = true;
}

// ---- asking first

static void confirm_label(char *out, size_t cap, const FeatureState *f, const char *input,
                          const Choice *choice) {
    const char *key = f->def.key, *text = NULL;
    if (str_eq(key, "pixel-cleaning")) text = "Start 6-min Cleaning";
    if (str_eq(key, "reset")) text = "Reset Mode";
    if (str_eq(key, "power")) text = "Apply Power Mode";
    if (str_eq(key, "power") && str_eq(input, "off")) text = "Power Off";
    if (str_eq(key, "power") && str_eq(input, "standby")) text = "Enter Standby";
    if (text)
        copy_text(out, cap, text);
    else
        snprintf(out, cap, "%s %s", choice ? "Apply" : "Run",
                 choice ? choice->label : f->def.label);
}

static void ask_first(App *a, const FeatureState *f, const char *input) {
    Confirm *c = &a->confirm;
    const Choice *choice = feature_choice_named(f, input);
    *c = (Confirm){.visible = true, .key = f->def.key};
    copy_text(c->input, sizeof c->input, input);
    copy_text(c->body, sizeof c->body,
              f->def.note ? f->def.note : "This can interrupt what's on screen.");
    snprintf(c->title, sizeof c->title, "%s%s%s?", f->def.label, choice ? ": " : "",
             choice ? choice->label : "");
    confirm_label(c->confirm_label, sizeof c->confirm_label, f, input, choice);
    a->dirty = true;
}

void app_set(App *a, const char *key, const char *input) {
    const FeatureState *f = app_feature(a, key);
    bool turns_off = f && f->def.kind == KIND_TOGGLE && str_eq(input, "off");
    if (f && f->def.force && !turns_off)
        ask_first(a, f, input);
    else
        write_setting(a, key, input, false, false);
}
void app_set_number(App *a, const char *key, u16 value) {
    char input[16];
    snprintf(input, sizeof input, "%u", value);
    app_set(a, key, input);
}
void app_confirm(App *a) {
    if (!a->confirm.visible) return;
    a->confirm.visible = false;
    write_setting(a, a->confirm.key, a->confirm.input, true, false);
}
void app_dismiss(App *a) {
    a->confirm.visible = false;
    app_quit_cancel(a);
}

// ---- tray, shortcuts and gamepad

void app_set_and_keep(App *a, const char *key, const char *input) {
    write_setting(a, key, input, false, true);
}

void app_step_brightness(App *a, int delta) {
    bool all = a->settings.sync_brightness;
    for (size_t i = 0; i < a->monitor_count; i++) {
        if (all || i == a->active)
            commands_push((Command){.kind = CMD_STEP_BRIGHTNESS, .monitor = i, .number = delta});
    }
}

void app_standby(App *a) {
    write_setting(a, "power", "standby", true, false);
}
void app_osd_key(App *a, u16 op) {
    commands_push((Command){.kind = CMD_OSD_KEY, .monitor = a->active, .number = op});
}

void app_hotkey(App *a, int id) {
    Shortcut s = shortcut_pressed(&a->hotkeys, id);
    if (s.kind == SHORTCUT_OSD_KEY) app_osd_key(a, s.op);
    if (s.kind != SHORTCUT_ACTION) return;
    commands_push((Command){.kind = CMD_HOTKEY,
                            .monitor = a->active,
                            .number = s.action,
                            .on = a->hotkeys.target_under_cursor});
}

// ---- the baseline

void app_revert(App *a, const char *key) {
    const AppMonitor *m = app_monitor(a);
    const Baseline *b = m ? monitor_baseline(m, key) : NULL;
    char number[16];
    if (!b) return;
    snprintf(number, sizeof number, "%u", b->number);
    const char *input = b->kind == KIND_TOGGLE ? (b->on ? "on" : "off")
                        : b->kind == KIND_ENUM ? b->choice
                                               : number;
    write_setting(a, b->key, input, false, false);
}

static void finish_changes(App *a, CommandKind kind) {
    if (!app_monitor(a)) return;
    app_forget_footer(app_monitor(a));
    app_send(a, kind);
    a->dirty = true;
}
void app_revert_all(App *a) {
    finish_changes(a, CMD_REVERT_ALL);
}
void app_keep_all(App *a) {
    finish_changes(a, CMD_KEEP_ALL);
}
void app_compare(App *a, bool show_saved) {
    commands_push((Command){.kind = CMD_COMPARE, .monitor = a->active, .on = show_saved});
}

void app_support_report(App *a) {
    app_send(a, CMD_REPORT);
}
void app_check_firmware(App *a) {
    app_send(a, CMD_FIRMWARE_CHECK);
}
void app_download_firmware(const char *url, const char *folder) {
    Command c = {.kind = CMD_FIRMWARE_DOWNLOAD};
    c.text = str_dup(&c.arena, url);
    c.path = str_dup(&c.arena, folder);
    commands_push(c);
}

// ---- shortcuts

void app_hotkeys_changed(App *a) {
    Err err;
    if (!hotkeys_save(&a->hotkeys, &err))
        app_message(a, true, "Couldn't save hotkeys: %s", err.msg);
    a->settings.hotkeys_enabled = a->hotkeys.enabled;
    app_settings_changed(a);
    shortcuts_apply(&a->hotkeys);
    gamepad_enable(a->hotkeys.gamepad_osd);
}

void app_hotkeys_reset(App *a) {
    a->undo_hotkeys = a->hotkeys;
    a->hotkeys = hotkeys_defaults();
    a->hotkeys.enabled = a->undo_hotkeys.enabled;
    app_hotkeys_changed(a);
    app_toast(a, false, UNDO_HOTKEYS, "Reset hotkeys to defaults");
}

// ---- light bar

static LightbarZones *bar_changed(App *a, Command c) {
    a->seq_lightbar = commands_push(c);
    a->tray_changed = a->dirty = true;
    return &a->lightbar.state.zones;
}

void app_lightbar_power(App *a, bool on) {
    LightbarZones *z = bar_changed(a, (Command){.kind = CMD_BAR_POWER, .on = on});
    z->front_on = on;
    z->rgb_on = on && z->rgb_on;
}
void app_lightbar_brightness(App *a, u8 percent) {
    LightbarZones *z = bar_changed(a, (Command){.kind = CMD_BAR_BRIGHTNESS, .number = percent});
    z->front_on = percent > 0;
    z->brightness = percent;
}
void app_lightbar_front(App *a, bool on, u8 brightness, u16 kelvin) {
    LightbarZones wanted = {.front_on = on, .brightness = brightness, .kelvin = kelvin};
    LightbarZones *z = bar_changed(a, (Command){.kind = CMD_BAR_FRONT, .zones = wanted});
    z->front_on = on;
    z->brightness = brightness;
    z->kelvin = kelvin;
}
void app_lightbar_rgb(App *a, bool on, Effect effect, u8 r, u8 g, u8 b) {
    LightbarZones wanted = {.rgb_on = on, .effect = effect, .r = r, .g = g, .b = b};
    LightbarZones *z = bar_changed(a, (Command){.kind = CMD_BAR_RGB, .zones = wanted});
    z->rgb_on = on;
    z->effect = effect;
    z->r = r;
    z->g = g;
    z->b = b;
}
void app_lightbar_preset_apply(App *a, const char *name) {
    app_send_text(a, CMD_BAR_PRESET_APPLY, name);
}
void app_lightbar_preset_save(App *a, const char *name) {
    app_send_text(a, CMD_BAR_PRESET_SAVE, name);
}
void app_lightbar_preset_reset(App *a, const char *name) {
    app_send_text(a, CMD_BAR_PRESET_RESET, name);
}

// ---- ProArt, ZenScreen, operating system

void app_fetch_color_report(App *a) {
    app_send(a, CMD_COLOR_REPORT);
}
void app_save_color_report(App *a, const char *serial, const char *path) {
    const ColorReport *report = NULL;
    Err err;
    for (size_t i = 0; i < a->monitor_count; i++) {
        const ColorReport *r = a->monitors[i].report;
        if (r && str_eq(r->serial, serial)) report = r;
    }
    if (!report)
        app_message(a, true, "Failed to save report: the monitor is not connected any more");
    else if (color_report_save(report, path, &err))
        app_message(a, false, "Saved color report to %s", path);
    else
        app_message(a, true, "Failed to save report: %s", err.msg);
}
void app_refresh_icc(App *a) {
    app_send(a, CMD_ICC_REFRESH);
}
void app_install_icc(App *a, const char *path) {
    app_send_path(a, CMD_ICC_INSTALL, path);
}
void app_launch_calibration(App *a) {
    app_send(a, CMD_CALIBRATION);
}
void app_refresh_dial(App *a) {
    app_send(a, CMD_DIAL_REFRESH);
}
void app_dial_mode(App *a, DialMode mode) {
    commands_push((Command){.kind = CMD_DIAL_MODE, .monitor = a->active, .number = mode});
}
void app_dial_vibration(App *a, bool on) {
    commands_push((Command){.kind = CMD_DIAL_VIBRATION, .monitor = a->active, .on = on});
}

void app_zenscreen_changed(App *a) {
    Command c = {.kind = CMD_ZENSCREEN};
    ZenConfig *copy = c.data = NEW(&c.arena, ZenConfig);
    *copy = a->zenscreen;
    a->seq_zenscreen = commands_push(c);
    a->dirty = true;
}

void app_os_refresh(App *a) {
    app_send(a, CMD_OS_REFRESH);
}
void app_os_hdr(App *a, bool on) {
    commands_push((Command){.kind = CMD_OS_HDR, .monitor = a->active, .on = on});
}
void app_os_rotate(App *a, u16 degrees) {
    commands_push((Command){.kind = CMD_OS_ROTATE, .monitor = a->active, .number = degrees});
}
void app_os_taskbar_autohide(App *a, bool on) {
    commands_push((Command){.kind = CMD_OS_TASKBAR, .monitor = a->active, .on = on});
}
void app_os_themes(App *a, bool system_light, bool app_light) {
    commands_push((Command){
        .kind = CMD_OS_THEMES, .monitor = a->active, .on = system_light, .keep = app_light});
}

// ---- the app's own settings

static bool same_settings(const Settings *a, const Settings *b) {
    return a->sync_brightness == b->sync_brightness && a->mode_sync == b->mode_sync
           && a->auto_rotate == b->auto_rotate && a->sleep_multiplier == b->sleep_multiplier
           && a->hotkeys_enabled == b->hotkeys_enabled && a->idle_dim_minutes == b->idle_dim_minutes
           && a->idle_dim_level == b->idle_dim_level && a->target_mode == b->target_mode
           && a->theme == b->theme && a->text_rendering == b->text_rendering
           && a->language == b->language && a->sync_osd_language == b->sync_osd_language
           && a->appsync_poll_ms == b->appsync_poll_ms
           && a->auto_check_updates == b->auto_check_updates;
}

void app_settings_changed(App *a) {
    a->dirty = true;
    if (same_settings(&a->settings, &a->sent_settings)) return;
    Err err;
    a->sent_settings = a->settings;
    if (!settings_save(&a->settings, &err))
        app_message(a, true, "Couldn't save settings: %s", err.msg);
    app_sync_theme(a);
    app_sync_target_mode(a);
    Command c = {.kind = CMD_SETTINGS};
    Settings *copy = c.data = NEW(&c.arena, Settings);
    *copy = a->settings;
    commands_push(c);
}

void app_set_language(App *a, Language l) {
    a->settings.language = l;
    app_settings_changed(a);
    if (a->settings.sync_osd_language && app_feature(a, "language"))
        write_setting(a, "language", language_id(l), false, false);
}

void app_set_autostart(App *a, bool on) {
    Err err;
    if (autostart_set(on, &err))
        a->autostart = autostart_enabled();
    else
        app_message(a, true, "Couldn't change launch at login: %s", err.msg);
    a->dirty = true;
}

void app_check_update(App *a) {
    if (a->update_checking || *a->update_applying) return;
    a->update_checking = a->dirty = true;
    commands_push((Command){.kind = CMD_UPDATE_CHECK, .on = true});
}

void app_apply_update(App *a) {
    if (*a->update_applying || !a->has_update) return;
    snprintf(a->update_applying, sizeof a->update_applying, "Downloading %.100s…", a->update.tag);
    Command c = {.kind = CMD_UPDATE_APPLY};
    UpdateInfo *copy = c.data = NEW(&c.arena, UpdateInfo);
    *copy = update_copy(&c.arena, &a->update);
    commands_push(c);
    a->dirty = true;
}

void app_dismiss_update(App *a) {
    if (a->has_update) copy_text(a->update_dismissed, sizeof a->update_dismissed, a->update.tag);
    a->dirty = true;
}
