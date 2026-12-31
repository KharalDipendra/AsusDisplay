// Commands that need no monitor: light bar, dial, colour profiles, saved profiles, the operating
// system and updates.
#include "commands.h"
#include "base/console.h"
#include "base/json.h"
#include "base/str_list.h"
#include "base/text.h"
#include "gadgets/dial.h"
#include "gadgets/lightbar.h"
#include "online/update.h"
#include "saved/lightbar_presets.h"
#include "saved/profiles.h"
#include "system/displays.h"
#include "system/icc.h"
#include "system/theme.h"
#include <string.h>

// Prints `result` with --json, or else one line of text.
static void answer(Arena *a, const Args *args, Json *result, const char *text) {
    if (args->json)
        print_json(a, result);
    else if (text)
        out_fmt("%s\n", text);
}

static Json *object_with(Arena *a, const char *key, Json *value) {
    Json *o = json_object(a);
    json_set(o, key, value);
    return o;
}

// ---- light bar

static const char *or_dash(const char *s) {
    return s ? s : "-";
}

static void lightbar_status(Arena *a, Hid *bars, size_t count, bool json) {
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        LightbarState s;
        lightbar_state(&bars[i], a, &s);
        const LightbarZones *z = &s.zones;
        json_add(list, lightbar_state_json(a, &s));
        if (json) continue;
        out_fmt("%s (%s) FW=%s serial=%s\n", s.model ? s.model : "LightBar", s.path,
                or_dash(s.firmware), or_dash(s.serial));
        out_fmt("  front: %s (%u%% / %uK) · back RGB: %s (%s, %u,%u,%u) · overpower=%s\n",
                on_off(z->front_on), z->brightness, z->kelvin, on_off(z->rgb_on),
                effect_name(z->effect), z->r, z->g, z->b, s.overpower ? "true" : "false");
    }
    if (json) print_json(a, list);
}

static bool lightbar_preset(Arena *a, Hid *bars, size_t count, const Args *args, Err *err) {
    const char *serial = *bars[0].serial ? bars[0].serial : NULL,
               *name = str_trim(a, args->text[0]);
    LightbarPresets presets = lightbar_presets_load(a, serial);
    const LightbarPreset *preset = NULL;
    for (size_t i = 0; i < presets.count && !preset; i++)
        if (str_eqi(presets.at[i].name, name)) preset = &presets.at[i];
    if (!preset) return fail(err, "light bar preset '%s' not found", args->text[0]);
    for (size_t i = 0; i < count; i++)
        if (!lightbar_apply(&bars[i], &preset->zones, err)) return false;
    if (args->json)
        print_json(a, lightbar_preset_json(a, preset));
    else
        out_fmt("applied light bar preset '%s'\n", preset->name);
    return true;
}

static bool set_lightbar(Hid *bar, const Args *args, Effect effect, Err *err) {
    const u32 *n = args->number;
    switch (args->command) {
    case CMD_LIGHTBAR_WHITE: return lightbar_set_white(bar, (u8)n[0], (u16)n[1], err);
    case CMD_LIGHTBAR_RGB: return lightbar_set_rgb(bar, effect, (u8)n[1], (u8)n[2], (u8)n[3], err);
    case CMD_LIGHTBAR_FRONT_OFF: return lightbar_front_off(bar, err);
    case CMD_LIGHTBAR_RGB_OFF: return lightbar_rgb_off(bar, err);
    default: return lightbar_off(bar, err);
    }
}

static Json *lightbar_change_json(Arena *a, const Args *args, Effect effect) {
    Json *o = object_with(a, "ok", json_new_bool(a, true));
    switch (args->command) {
    case CMD_LIGHTBAR_WHITE:
        json_set(o, "brightness", json_new_int(a, args->number[0]));
        json_set(o, "kelvin", json_new_int(a, args->number[1]));
        break;
    case CMD_LIGHTBAR_RGB:
        json_set(o, "effect", json_new_str(a, effect_name(effect)));
        json_set(o, "r", json_new_int(a, args->number[1]));
        json_set(o, "g", json_new_int(a, args->number[2]));
        json_set(o, "b", json_new_int(a, args->number[3]));
        break;
    case CMD_LIGHTBAR_FRONT_OFF: json_set(o, "action", json_new_str(a, "front-off")); break;
    case CMD_LIGHTBAR_RGB_OFF: json_set(o, "action", json_new_str(a, "rgb-off")); break;
    default: json_set(o, "action", json_new_str(a, "off")); break;
    }
    return o;
}

static bool use_lightbars(Arena *a, Hid *bars, size_t count, const Args *args, Err *err) {
    if (args->command == CMD_LIGHTBAR_STATUS) {
        lightbar_status(a, bars, count, args->json);
        return true;
    }
    if (args->command == CMD_LIGHTBAR_PRESET) return lightbar_preset(a, bars, count, args, err);
    Effect effect = EFFECT_STATIC;
    if (args->command == CMD_LIGHTBAR_RGB && !effect_parse(args->text[0], &effect)) {
        return fail(err, "effect is static, breath, strobe, cycle or rainbow");
    }
    for (size_t i = 0; i < count; i++)
        if (!set_lightbar(&bars[i], args, effect, err)) return false;
    answer(a, args, lightbar_change_json(a, args, effect), NULL);
    return true;
}

// What a status command says without a device: an empty list with --json, an error otherwise.
static bool no_device(Arena *a, const Args *args, bool is_status, const char *reason, Err *err) {
    if (!is_status || !args->json) return fail(err, "%s", reason);
    print_json(a, json_array(a));
    return true;
}

bool lightbar_command(Arena *a, const Args *args, Err *err) {
    Hid bars[LIGHTBAR_MAX];
    size_t count = lightbar_find(bars);
    if (!count)
        return no_device(a, args, args->command == CMD_LIGHTBAR_STATUS,
                         "no light bar found (USB 0b05:1ac8)", err);
    bool ok = use_lightbars(a, bars, count, args, err);
    for (size_t i = 0; i < count; i++)
        hid_close(&bars[i]);
    return ok;
}

// ---- dial

static bool dial_status(Arena *a, Hid *dials, size_t count, bool json, Err *err) {
    DialInfo *infos = NEW_ARRAY(a, DialInfo, count);
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        if (!dial_info(&dials[i], &infos[i], err)) return false;
        json_add(list, dial_info_json(a, &dials[i], &infos[i]));
    }
    if (json) {
        print_json(a, list);
        return true;
    }
    for (size_t i = 0; i < count; i++) {
        const DialInfo *d = &infos[i];
        out_fmt("%s · mode: %s · vibration: %s · FW: %s · UUID: %s\n", dials[i].path,
                dial_mode_label(d->mode), on_off(d->vibration), d->has_firmware ? d->firmware : "-",
                d->has_uuid ? d->uuid : "-");
    }
    return true;
}

static bool set_dial_mode(Arena *a, Hid *dials, size_t count, const Args *args, Err *err) {
    DialMode mode;
    if (!dial_mode_parse(args->text[0], &mode))
        return fail(err, "mode is ms, asus, osd (calicontrol), or calibration");
    for (size_t i = 0; i < count; i++)
        if (!dial_set_mode(&dials[i], mode, err)) return false;
    answer(a, args, object_with(a, "mode", json_new_str(a, dial_mode_name(mode))),
           str_fmt(a, "dial mode set to %s", dial_mode_label(mode)));
    return true;
}

static bool set_dial_vibration(Arena *a, Hid *dials, size_t count, const Args *args, Err *err) {
    bool on;
    if (!parse_on_off(args->text[0], &on, err)) return false;
    for (size_t i = 0; i < count; i++)
        if (!dial_set_vibration(&dials[i], on, err)) return false;
    answer(a, args, object_with(a, "vibration", json_new_bool(a, on)),
           on ? "dial vibration enabled" : "dial vibration disabled");
    return true;
}

bool dial_command(Arena *a, const Args *args, Err *err) {
    Hid dials[8];
    size_t count = dial_find(dials, COUNT(dials));
    if (!count)
        return no_device(a, args, args->command == CMD_DIAL_STATUS,
                         "no CaliContrO MCA02 dial found (USB 0b05:1ce0)", err);
    bool ok = args->command == CMD_DIAL_STATUS ? dial_status(a, dials, count, args->json, err)
              : args->command == CMD_DIAL_MODE ? set_dial_mode(a, dials, count, args, err)
                                               : set_dial_vibration(a, dials, count, args, err);
    for (size_t i = 0; i < count; i++)
        hid_close(&dials[i]);
    return ok;
}

// ---- colour profiles of the system

static void list_icc(Arena *a, bool json) {
    StrList files = icc_list(a);
    Json *list = json_array(a);
    for (size_t i = 0; i < files.len; i++) {
        json_add(list, json_new_str(a, files.at[i]));
        if (!json) out_fmt("%s\n", files.at[i]);
    }
    if (json)
        print_json(a, list);
    else if (!files.len)
        out_puts("no installed .icc/.icm profiles found\n");
}

bool icc_command(Arena *a, const Args *args, Err *err) {
    if (args->command == CMD_ICC_LIST) {
        list_icc(a, args->json);
        return true;
    }
    const char *path = icc_install(a, args->text[0], err);
    if (!path) return false;
    answer(a, args, object_with(a, "installed", json_new_str(a, path)),
           str_fmt(a, "installed ICC profile to %s", path));
    return true;
}

// ---- saved profiles

static void list_profiles(Arena *a, bool json) {
    Profiles profiles = profiles_list(a);
    Json *list = json_array(a);
    for (size_t i = 0; i < profiles.count; i++) {
        const Profile *p = &profiles.at[i];
        json_add(list, profile_json(a, p));
        if (json) continue;
        print_padded(p->name, 24);
        out_puts(" ");
        print_padded(p->model, 14);
        out_fmt(" (%zu settings)\n", p->value_count);
    }
    if (json)
        print_json(a, list);
    else if (!profiles.count)
        out_puts("no saved profiles\n");
}

static bool export_profile(Arena *a, const Args *args, Err *err) {
    const char *file = args->text[1];
    Profile p;
    if (!profile_load(a, args->text[0], &p, err)) return false;
    if (args->dwc ? !profile_export_dwc(&p, product_line(p.model), file, err)
                  : !profile_export(&p, file, err))
        return false;
    Json *o = object_with(a, "exported", json_new_str(a, p.name));
    json_set(o, "file", json_new_str(a, file));
    json_set(o, "dwc", json_new_bool(a, args->dwc));
    answer(a, args, o, str_fmt(a, "exported profile '%s' to %s", p.name, file));
    return true;
}

static bool import_profile(Arena *a, const Args *args, Err *err) {
    Profile p;
    if (!profile_import(a, args->text[0], &p, err)) return false;
    if (args->json)
        print_json(a, profile_json(a, &p));
    else
        out_fmt("imported profile '%s' (%zu settings)\n", p.name, p.value_count);
    return true;
}

bool profile_file_command(Arena *a, const Args *args, Err *err) {
    const char *name = args->text[0];
    switch (args->command) {
    case CMD_PROFILE_LIST: list_profiles(a, args->json); return true;
    case CMD_PROFILE_EXPORT: return export_profile(a, args, err);
    case CMD_PROFILE_IMPORT: return import_profile(a, args, err);
    default:
        if (!profile_delete(name, err)) return false;
        answer(a, args, object_with(a, "deleted", json_new_str(a, name)),
               str_fmt(a, "deleted profile '%s'", name));
        return true;
    }
}

// ---- operating system

static Json *themes_json(Arena *a, OsThemes themes) {
    Json *o = object_with(a, "system_light", json_new_bool(a, themes.system_light));
    json_set(o, "app_light", json_new_bool(a, themes.app_light));
    return o;
}

static const char *light_dark(bool light) {
    return light ? "light" : "dark";
}

static void os_info(Arena *a, bool json) {
    size_t count;
    const OsDisplay *displays = os_displays(a, &count);
    OsThemes themes = os_themes();
    bool autohide = false, knows_autohide = os_taskbar_autohide(&autohide, NULL);
    if (json) {
        Json *list = json_array(a), *o = object_with(a, "displays", list);
        for (size_t i = 0; i < count; i++)
            json_add(list, os_display_json(a, &displays[i]));
        json_set(o, "themes", themes_json(a, themes));
        json_set(o, "taskbar_autohide", knows_autohide ? json_new_bool(a, autohide) : json_null(a));
        print_json(a, o);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        const OsDisplay *d = &displays[i];
        out_fmt("%zu: %s (%s) %ux%u@%uHz rot=%u° hdr=%s/%s primary=%s\n", i, d->name, d->id,
                d->width, d->height, d->refresh_hz, d->orientation,
                d->hdr_supported ? "supported" : "no", on_off(d->hdr_enabled),
                d->primary ? "true" : "false");
    }
    out_fmt("themes: system=%s, app=%s\n", light_dark(themes.system_light),
            light_dark(themes.app_light));
    if (knows_autohide) out_fmt("taskbar auto-hide: %s\n", on_off(autohide));
}

static bool set_theme(Arena *a, const Args *args, Err *err) {
    const char *target = str_trim(a, args->text[0]), *mode = str_trim(a, args->text[1]);
    bool light = str_eqi(mode, "light"), both = str_eqi(target, "both");
    bool system = both || str_eqi(target, "system"),
         app = both || str_eqi(target, "app") || str_eqi(target, "apps");
    if (!light && !str_eqi(mode, "dark")) return fail(err, "mode must be 'light' or 'dark'");
    if (!system && !app) return fail(err, "target must be 'system', 'app', or 'both'");
    if (system && !os_set_system_theme(light, err)) return false;
    if (app && !os_set_app_theme(light, err)) return false;
    if (args->json)
        print_json(a, themes_json(a, os_themes()));
    else
        out_puts("theme updated\n");
    return true;
}

bool os_command(Arena *a, const Args *args, Err *err) {
    if (args->command == CMD_OS_INFO) {
        os_info(a, args->json);
        return true;
    }
    if (args->command == CMD_OS_THEME) return set_theme(a, args, err);
    bool on;
    if (!parse_on_off(args->text[0], &on, err) || !os_set_taskbar_autohide(on, err)) return false;
    answer(a, args, object_with(a, "taskbar_autohide", json_new_bool(a, on)),
           on ? "taskbar auto-hide enabled" : "taskbar auto-hide disabled");
    return true;
}

// ---- updates

static void print_update(const UpdateInfo *u) {
    out_fmt("Update available: %s -> %s (%s)\nRelease: %s\n", u->current, u->latest,
            install_label(u->kind), u->release_url);
}

static void print_download(const UpdateInfo *u) {
    if (!u->asset_name) return;
    out_fmt("Downloading %s", u->asset_name);
    if (u->asset_size) out_fmt(" (%.1f MB)", (double)u->asset_size / (1024 * 1024));
    out_puts("...\n");
    out_flush(); // the download takes a while
}

bool update_command(Arena *a, const Args *args, Err *err) {
    UpdateInfo u;
    if (!update_check(a, &u, err)) return false;
    if (args->check || !u.available) {
        if (args->json)
            print_json(a, update_json(a, &u));
        else if (u.available)
            print_update(&u);
        else
            out_fmt("AsusDisplay %s is up to date\n", u.current);
        return true;
    }
    if (!args->json) {
        print_update(&u);
        print_download(&u);
    }
    UpdateOutcome done;
    if (!update_apply(a, &u, false, true, &done, err)) return false;
    Json *o = object_with(a, "update", update_json(a, &u));
    json_set(o, "applied", json_new_bool(a, done.restarting));
    json_set(o, "message", json_new_str(a, done.message));
    answer(a, args, o, done.message);
    if (!args->json && !done.restarting && done.url && !strstr(done.message, done.url))
        out_fmt("Download: %s\n", done.url);
    return true;
}
