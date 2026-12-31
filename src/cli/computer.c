// What the operating system decides about the screens: HDR, rotation, light or dark, the taskbar,
// colour profiles. And the power, of the computer and of portable monitors.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/str_list.h"
#include "base/text.h"
#include "monitor/codes.h"
#include "system/displays.h"
#include "system/icc.h"
#include "system/power.h"
#include "system/theme.h"

// ---- power

enum { NOTHING = UNREADABLE };

static const char *with_unit(Arena *a, i32 value, const char *unit) {
    return value == NOTHING ? "-" : str_fmt(a, "%d%s", value, unit);
}
static Json *number_or_null(Arena *a, i32 value) {
    return value == NOTHING ? json_null(a) : json_new_int(a, value);
}

bool show_power(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    (void)err;
    i32 battery = monitor_battery(m);
    i32 watts_in = monitor_value_of_code(m, VCP_PD_IN);
    i32 watts_out = monitor_value_of_code(m, VCP_PD_OUT);
    PowerSource host = power_source();
    i32 host_battery = host.has_battery ? host.percent : NOTHING;
    if (!c->json) {
        out_fmt("%s (%s)\n", m->model.name, m->id);
        out_fmt("  monitor battery (0xD5): %s\n", with_unit(a, battery, "%"));
        out_fmt("  USB-C PD-In (0xD8):     %s\n", with_unit(a, watts_in, " W"));
        out_fmt("  USB-C PD-Out (0xD9):    %s\n", with_unit(a, watts_out, " W"));
        out_fmt("  host power:             %s (%s)\n", host.on_battery ? "Battery" : "AC",
                with_unit(a, host_battery, "%"));
    }
    *result = about_monitor(a, m);
    json_set(*result, "battery_percent", number_or_null(a, battery));
    json_set(*result, "pd_in_watts", number_or_null(a, watts_in));
    json_set(*result, "pd_out_watts", number_or_null(a, watts_out));
    json_set(*result, "host_on_ac", json_new_bool(a, !host.on_battery));
    json_set(*result, "host_battery_percent", number_or_null(a, host_battery));
    return true;
}

// ---- one screen

bool set_hdr(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    bool on;
    if (!parse_on_off(c->os_hdr.state, &on, err) || !os_set_hdr(m->id, on, err)) return false;
    if (!c->json) out_fmt("%s HDR %s\n", m->model.name, on ? "enabled" : "disabled");
    *result = about_monitor(a, m);
    json_set(*result, "hdr", json_new_bool(a, on));
    return true;
}

bool rotate(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    u16 degrees = c->os_rotate.degrees;
    if (degrees > 270 || degrees % 90) return fail(err, "degrees must be 0, 90, 180, or 270");
    if (!os_rotate(m->id, m->connector, degrees, err)) return false;
    if (!c->json) out_fmt("rotated %s to %u°\n", m->model.name, degrees);
    *result = about_monitor(a, m);
    json_set(*result, "degrees", json_new_int(a, degrees));
    return true;
}

// ---- the whole desktop

static Json *themes_json(Arena *a, OsThemes themes) {
    Json *o = object_with(a, "system_light", json_new_bool(a, themes.system_light));
    json_set(o, "app_light", json_new_bool(a, themes.app_light));
    return o;
}

static void print_display(size_t index, const OsDisplay *d) {
    out_fmt("%zu: %s (%s) %ux%u@%uHz rot=%u° hdr=%s/%s primary=%s\n", index, d->name, d->id,
            d->width, d->height, d->refresh_hz, d->orientation,
            d->hdr_supported ? "supported" : "no", on_off(d->hdr_enabled),
            d->primary ? "true" : "false");
}

bool show_system(Arena *a, const Command *c, Err *err) {
    (void)err;
    size_t count;
    const OsDisplay *displays = os_displays(a, &count);
    OsThemes themes = os_themes();
    bool hides = false, knows_taskbar = os_taskbar_autohide(&hides, NULL);
    if (c->json) {
        Json *list = json_array(a), *o = object_with(a, "displays", list);
        for (size_t i = 0; i < count; i++)
            json_add(list, os_display_json(a, &displays[i]));
        json_set(o, "themes", themes_json(a, themes));
        json_set(o, "taskbar_autohide", knows_taskbar ? json_new_bool(a, hides) : json_null(a));
        print_json(a, o);
        return true;
    }
    for (size_t i = 0; i < count; i++)
        print_display(i, &displays[i]);
    out_fmt("themes: system=%s, app=%s\n", themes.system_light ? "light" : "dark",
            themes.app_light ? "light" : "dark");
    if (knows_taskbar) out_fmt("taskbar auto-hide: %s\n", on_off(hides));
    return true;
}

bool set_theme(Arena *a, const Command *c, Err *err) {
    const char *target = c->os_theme.target;
    bool light = str_is(c->os_theme.mode, "light"), both = str_is(target, "both");
    bool system = both || str_is(target, "system");
    bool app = both || str_is(target, "app") || str_is(target, "apps");
    if (!light && !str_is(c->os_theme.mode, "dark"))
        return fail(err, "mode must be 'light' or 'dark'");
    if (!system && !app) return fail(err, "target must be 'system', 'app', or 'both'");
    if (system && !os_set_system_theme(light, err)) return false;
    if (app && !os_set_app_theme(light, err)) return false;
    print_result(a, c, c->json ? themes_json(a, os_themes()) : NULL, "theme updated");
    return true;
}

bool set_taskbar(Arena *a, const Command *c, Err *err) {
    bool on;
    if (!parse_on_off(c->os_taskbar.state, &on, err) || !os_set_taskbar_autohide(on, err))
        return false;
    print_result(a, c, object_with(a, "taskbar_autohide", json_new_bool(a, on)),
                 on ? "taskbar auto-hide enabled" : "taskbar auto-hide disabled");
    return true;
}

// ---- colour profiles

bool list_color_profiles(Arena *a, const Command *c, Err *err) {
    (void)err;
    StrList files = icc_list(a);
    Json *list = json_array(a);
    for (size_t i = 0; i < files.len; i++) {
        json_add(list, json_new_str(a, files.at[i]));
        if (!c->json) out_fmt("%s\n", files.at[i]);
    }
    print_result(a, c, list, files.len ? NULL : "no installed .icc/.icm profiles found");
    return true;
}

bool install_color_profile(Arena *a, const Command *c, Err *err) {
    const char *path = icc_install(a, c->icc_install.file, err);
    if (!path) return false;
    print_result(a, c, object_with(a, "installed", json_new_str(a, path)),
                 str_fmt(a, "installed ICC profile to %s", path));
    return true;
}
