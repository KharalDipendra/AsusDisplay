// Commands that work on a monitor: reading and changing settings, reports, saving and applying
// profiles.
#include "commands.h"
#include "base/console.h"
#include "base/json.h"
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"
#include "monitor/battery_care.h"
#include "monitor/firmware_version.h"
#include "online/color_report.h"
#include "online/firmware.h"
#include "remote/report.h"
#include "saved/profiles.h"
#include "system/displays.h"

// ---- JSON pieces

static void put_monitor(Arena *a, Json *o, const Monitor *m) {
    json_set(o, "model", json_new_str(a, m->model));
    json_set(o, "id", json_new_str(a, m->id));
}

// How most results start.
static Json *about_monitor(Arena *a, const Monitor *m) {
    Json *o = json_object(a);
    put_monitor(a, o, m);
    return o;
}

// The answer to a command that changes something.
static Json *changed(Arena *a, const Monitor *m) {
    Json *o = json_object(a);
    json_set(o, "ok", json_new_bool(a, true));
    put_monitor(a, o, m);
    return o;
}

static Json *hex_code(Arena *a, u8 code) {
    return json_new_str(a, str_fmt(a, "0x%02X", code));
}

static Json *reading_json(Arena *a, const Feature *f, const Reading *r) {
    Json *o = json_object(a);
    json_set(o, "key", json_new_str(a, f->key));
    json_set(o, "label", json_new_str(a, f->label));
    json_set(o, "code", hex_code(a, f->code));
    json_set(o, "current", json_new_int(a, r->current));
    json_set(o, "max", json_new_int(a, r->max));
    json_set(o, "text", json_new_str(a, r->text));
    json_set(o, "unavailable", json_new_bool(a, r->unavailable));
    json_set(o, "on", r->is_toggle ? json_new_bool(a, r->on) : json_null(a));
    json_set(o, "selected", json_new_str(a, r->selected));
    return o;
}

static Json *failed_reading_json(Arena *a, const Feature *f, const Err *error) {
    Json *o = json_object(a);
    json_set(o, "key", json_new_str(a, f->key));
    json_set(o, "label", json_new_str(a, f->label));
    json_set(o, "group", json_new_str(a, f->group));
    json_set(o, "code", hex_code(a, f->code));
    json_set(o, "error", json_new_str(a, error->msg));
    return o;
}

static Json *feature_json(Arena *a, const Feature *f) {
    Json *o = json_object(a), *choices = json_array(a);
    for (size_t i = 0; i < f->choice_count; i++) {
        Json *choice = json_object(a);
        json_set(choice, "raw", json_new_int(a, f->choices[i].raw));
        json_set(choice, "name", json_new_str(a, f->choices[i].name));
        json_set(choice, "label", json_new_str(a, f->choices[i].label));
        json_add(choices, choice);
    }
    json_set(o, "key", json_new_str(a, f->key));
    json_set(o, "label", json_new_str(a, f->label));
    json_set(o, "code", json_new_int(a, f->code));
    json_set(o, "kind", json_new_str(a, kind_name(f->kind)));
    json_set(o, "group", json_new_str(a, f->group));
    json_set(o, "choices", choices);
    json_set(o, "force", json_new_bool(a, f->force));
    json_set(o, "note", json_new_str(a, f->note));
    return o;
}

// ---- list

static const char *serial_of(const Monitor *m) {
    return m->has_edid && m->edid.has_serial ? m->edid.serial : NULL;
}

void list_monitors(Arena *a, const Monitor *monitors, size_t count, bool json) {
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        const Monitor *m = &monitors[i];
        if (!json) {
            print_monitor_row((i64)i, m->model, m->id, m->connector, serial_of(m));
            continue;
        }
        Json *o = json_object(a);
        json_set(o, "index", json_new_int(a, (i64)i));
        put_monitor(a, o, m);
        json_set(o, "connector", json_new_str(a, m->connector));
        json_set(o, "manufacturer", json_new_str(a, m->has_edid ? m->edid.manufacturer : NULL));
        json_set(o, "serial", json_new_str(a, serial_of(m)));
        json_set(o, "product_line", json_new_str(a, product_line_name(m->line)));
        json_set(o, "is_asus", json_new_bool(a, m->is_asus));
        json_set(o, "is_oled", json_new_bool(a, m->is_oled));
        json_add(list, o);
    }
    if (json) print_json(a, list);
}

// ---- settings

static Json *status_json(Arena *a, const Monitor *m, const Feature *const *features,
                         const Reading *readings, const Err *errors, size_t count) {
    Json *o = about_monitor(a, m), *list = json_array(a);
    json_set(o, "connector", json_new_str(a, m->connector));
    json_set(o, "product_line", json_new_str(a, product_line_name(m->line)));
    json_set(o, "is_oled", json_new_bool(a, m->is_oled));
    json_set(o, "features", list);
    for (size_t i = 0; i < count; i++) {
        const Feature *f = features[i];
        Json *item = *errors[i].msg ? failed_reading_json(a, f, &errors[i])
                                    : reading_json(a, f, &readings[i]);
        if (!*errors[i].msg) json_set(item, "group", json_new_str(a, f->group));
        json_add(list, item);
    }
    return o;
}

static void print_status(const Monitor *m, const Feature *const *features, const Reading *readings,
                         const Err *errors, size_t count) {
    out_fmt("%s (%s, %s)\n", m->model, m->id, product_line_name(m->line));
    const char *group = "";
    for (size_t i = 0; i < count; i++) {
        if (!str_eq(features[i]->group, group)) out_fmt("\n  %s\n", group = features[i]->group);
        bool failed = *errors[i].msg;
        out_fmt("    %-24s %s%s%s\n", features[i]->key, failed ? "<" : "",
                failed ? errors[i].msg : readings[i].text, failed ? ">" : "");
    }
}

// Reads everything before showing anything: settings that share a code are read once.
static void status(Arena *a, Monitor *m, const Args *args, Json **result) {
    const Feature *features[MAX_FEATURES];
    size_t all = monitor_features(m, args->all, features), count = 0;
    Reading *readings = NEW_ARRAY(a, Reading, all);
    Err *errors = NEW_ARRAY(a, Err, all);
    ReadCache cache = {.arena = a};
    for (size_t i = 0; i < all; i++) {
        if (features[i]->kind == KIND_ACTION) continue;
        features[count] = features[i];
        monitor_read(m, features[count], &cache, &readings[count], &errors[count]);
        count++;
    }
    if (args->json)
        *result = status_json(a, m, features, readings, errors, count);
    else
        print_status(m, features, readings, errors, count);
}

static void print_feature(Arena *a, const Feature *f) {
    const char *code = f->kind == KIND_TOGGLE ? str_fmt(a, "0x%02X/%04X", f->code, f->bit)
                                              : str_fmt(a, "0x%02X", f->code);
    out_fmt("%-24s %-12s %s%s\n", f->key, code, f->label, f->force ? " (needs --force)" : "");
    if (!f->choice_count) return;
    StrList names = {.arena = a};
    for (size_t i = 0; i < f->choice_count; i++)
        list_push(&names, f->choices[i].name);
    out_fmt("%-37s %s\n", "", list_join(a, &names, ", "));
}

static void show_features(Arena *a, Monitor *m, const Args *args, Json **result) {
    const Feature *features[MAX_FEATURES];
    size_t count = monitor_features(m, args->all, features);
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        if (args->json)
            json_add(list, feature_json(a, features[i]));
        else
            print_feature(a, features[i]);
    }
    *result = about_monitor(a, m);
    json_set(*result, "features", list);
}

static const Feature *named_feature(Monitor *m, const char *name, Err *err) {
    const Feature *f = monitor_feature(m, name);
    if (!f) fail(err, "unknown feature '%s', see 'features --all'", name);
    return f;
}

static bool get(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    const Feature *f = named_feature(m, args->text[0], err);
    Reading reading;
    if (!f || !monitor_read(m, f, NULL, &reading, err)) return false;
    if (!args->json) {
        out_fmt("%s\n", reading.text);
        return true;
    }
    *result = reading_json(a, f, &reading);
    put_monitor(a, *result, m);
    return true;
}

static bool set(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    const Feature *f = named_feature(m, args->text[0], err);
    if (!f || !monitor_write(m, f, args->text[1], args->force, err)) return false;
    *result = changed(a, m);
    json_set(*result, "key", json_new_str(a, f->key));
    json_set(*result, "value", json_new_str(a, args->text[1]));
    return true;
}

static void debug(Arena *a, Monitor *m, const Args *args, Json **result) {
    const Feature *features[MAX_FEATURES];
    size_t count = monitor_features(m, true, features);
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        const Feature *f = features[i];
        const char *reason = monitor_unsupported(m, f, a);
        if (!reason) continue;
        Json *item = feature_json(a, f);
        json_set(item, "reason", json_new_str(a, reason));
        json_add(list, item);
        if (!args->json) out_fmt("%-24s 0x%02X  %s\n", f->key, f->code, reason);
    }
    if (!args->json && !list->count) out_puts("every known setting is supported on this monitor\n");
    *result = about_monitor(a, m);
    json_set(*result, "unsupported", list);
}

static bool caps(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    const Caps *c = monitor_caps(m, err);
    if (!c) return false;
    Json *codes = json_object(a);
    if (!args->json) out_fmt("%s\n\n", c->raw);
    for (int code = 0; code < 256; code++) {
        if (!caps_has(c, (u8)code)) continue;
        size_t count;
        const u16 *values = caps_values(c, (u8)code, &count);
        StrList shown = {.arena = a};
        for (size_t i = 0; i < count; i++)
            list_push(&shown, str_fmt(a, args->json ? "0x%02X" : "%02X", values[i]));
        if (!args->json) {
            out_fmt("0x%02X %s\n", code, list_join(a, &shown, " "));
            continue;
        }
        Json *list = json_array(a);
        for (size_t i = 0; i < shown.len; i++)
            json_add(list, json_new_str(a, shown.at[i]));
        json_set(codes, str_fmt(a, "0x%02X", code), list);
    }
    *result = about_monitor(a, m);
    json_set(*result, "raw", json_new_str(a, c->raw));
    json_set(*result, "vcp", codes);
    return true;
}

static bool raw(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    i64 code, value;
    if (!parse_number(args->text[0], &code) || code < 0 || code > UINT8_MAX)
        return fail(err, "code must be 0-255 (0xE2 or 226)");
    if (args->text[1]) {
        if (!parse_number(args->text[1], &value) || value < 0 || value > UINT16_MAX)
            return fail(err, "value must be 0-65535");
        if (!monitor_set(m, (u8)code, (u16)value, err)) return false;
        *result = changed(a, m);
        json_set(*result, "code", hex_code(a, (u8)code));
        json_set(*result, "value", json_new_int(a, value));
        return true;
    }
    Vcp vcp;
    if (!monitor_get(m, (u8)code, &vcp, err)) return false;
    *result = about_monitor(a, m);
    json_set(*result, "code", hex_code(a, (u8)code));
    json_set(*result, "current", json_new_int(a, vcp.current));
    json_set(*result, "max", json_new_int(a, vcp.max));
    if (!args->json)
        out_fmt("current %u (0x%04X), max %u (0x%04X)\n", vcp.current, vcp.current, vcp.max,
                vcp.max);
    return true;
}

// ---- profiles

static bool save_profile(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    Profile p;
    if (!profile_capture(a, m, args->text[0], &p, err)) return false;
    const char *path = profile_save(a, &p, err);
    if (!path) return false;
    if (!args->json)
        out_fmt("saved profile '%s' (%zu settings) to %s\n", p.name, p.value_count, path);
    *result = about_monitor(a, m);
    json_set(*result, "name", json_new_str(a, p.name));
    json_set(*result, "settings", json_new_int(a, (i64)p.value_count));
    json_set(*result, "path", json_new_str(a, path));
    return true;
}

static bool apply_profile(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    Profile p;
    if (!profile_load(a, args->text[0], &p, err)) return false;
    int written = profile_apply(m, &p, err);
    if (written < 0) return false;
    if (!args->json) out_fmt("applied profile '%s' (%d settings)\n", p.name, written);
    *result = about_monitor(a, m);
    json_set(*result, "profile", json_new_str(a, p.name));
    json_set(*result, "applied", json_new_int(a, written));
    return true;
}

// ---- reports

static void report(Arena *a, Monitor *m, const Args *args, Json **result) {
    const char *markdown = device_report(a, m);
    if (!args->json) out_puts(markdown);
    *result = about_monitor(a, m);
    json_set(*result, "markdown", json_new_str(a, markdown));
}

static void print_firmware(Arena *a, const FirmwareCheck *c, const char *saved) {
    char installed[12], newest[12];
    firmware_label(c->installed.version, installed);
    out_fmt("%s installed: %s (MCU: %s)\n", c->model, installed,
            c->installed.mcu ? str_fmt(a, "%u", c->installed.mcu) : "-");
    if (c->up_to_date) {
        out_puts("firmware is up to date\n");
        return;
    }
    firmware_label(c->newest.version, newest);
    out_fmt("update available: %s (%s)\n", newest, c->url);
    if (saved) out_fmt("downloaded firmware to %s\n", saved);
}

static bool check_firmware(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    Firmware installed;
    if (!monitor_firmware_versions(m, &installed.version, &installed.mcu, err)) return false;
    FirmwareCheck c = firmware_check(a, m->model, installed);
    const char *saved = NULL;
    if (args->download && c.url && !(saved = firmware_download(a, c.url, args->download, err)))
        return false;
    if (!args->json) print_firmware(a, &c, saved);
    *result = json_object(a);
    char label[12];
    firmware_label(installed.version, label);
    json_set(*result, "result", firmware_json(a, &c, label));
    json_set(*result, "downloaded", json_new_str(a, saved));
    return true;
}

static bool color_report(Arena *a, const Monitor *m, const Args *args, Json **result, Err *err) {
    const char *serial = serial_of(m);
    if (str_empty(serial)) return fail(err, "monitor %s has no EDID serial number", m->model);
    ColorReport r;
    if (!color_report_fetch(a, serial, &r, err)) return false;
    if (args->out && !color_report_save(&r, args->out, err)) return false;
    if (!args->json) {
        out_fmt("%s (%s) · Date: %s · Meter: %s\n", r.model, r.serial, r.date, r.color_meter);
        out_fmt("sRGB coverage: %.2f%% (%s) · Avg dE: %.2f · Max dE: %.2f · Gamma: %.2f\n",
                r.srgb_coverage, r.gamut_pass ? "pass" : "fail", r.delta_e_avg, r.delta_e_max,
                r.srgb_gamma);
        if (args->out) out_fmt("saved HTML report to %s\n", args->out);
    }
    *result = json_object(a);
    json_set(*result, "report", color_report_json(a, &r));
    json_set(*result, "saved_html", json_new_str(a, args->out));
    return true;
}

// ---- power and the operating system

static OptU16 read_code(Monitor *m, u8 code) {
    Vcp vcp;
    return monitor_get(m, code, &vcp, NULL) ? SOME_U16(vcp.current) : (OptU16){0};
}

static const char *with_unit(Arena *a, OptU16 value, const char *unit) {
    return value.ok ? str_fmt(a, "%u%s", value.v, unit) : "-";
}
static Json *optional_int(Arena *a, OptU16 value) {
    return value.ok ? json_new_int(a, value.v) : json_null(a);
}

static void zenscreen(Arena *a, Monitor *m, const Args *args, Json **result) {
    OptU16 battery = read_code(m, VCP_BATTERY), pd_in = read_code(m, VCP_PD_IN),
           pd_out = read_code(m, VCP_PD_OUT);
    if (battery.v > 100) battery.ok = false;
    HostPower host = host_power();
    OptU16 host_battery = {host.has_battery, host.percent};
    if (!args->json) {
        out_fmt("%s (%s)\n", m->model, m->id);
        out_fmt("  monitor battery (0xD5): %s\n", with_unit(a, battery, "%"));
        out_fmt("  USB-C PD-In (0xD8):     %s\n", with_unit(a, pd_in, " W"));
        out_fmt("  USB-C PD-Out (0xD9):    %s\n", with_unit(a, pd_out, " W"));
        out_fmt("  host power:             %s (%s)\n", host.on_ac ? "AC" : "Battery",
                with_unit(a, host_battery, "%"));
    }
    *result = about_monitor(a, m);
    json_set(*result, "battery_percent", optional_int(a, battery));
    json_set(*result, "pd_in_watts", optional_int(a, pd_in));
    json_set(*result, "pd_out_watts", optional_int(a, pd_out));
    json_set(*result, "host_on_ac", json_new_bool(a, host.on_ac));
    json_set(*result, "host_battery_percent", optional_int(a, host_battery));
}

static bool set_hdr(Arena *a, const Monitor *m, const Args *args, Json **result, Err *err) {
    bool on;
    if (!parse_on_off(args->text[0], &on, err) || !os_set_hdr(m->id, on, err)) return false;
    if (!args->json) out_fmt("%s HDR %s\n", m->model, on ? "enabled" : "disabled");
    *result = about_monitor(a, m);
    json_set(*result, "hdr", json_new_bool(a, on));
    return true;
}

static bool rotate(Arena *a, const Monitor *m, const Args *args, Json **result, Err *err) {
    u32 degrees = args->number[0];
    if (degrees > 270 || degrees % 90) return fail(err, "degrees must be 0, 90, 180, or 270");
    if (!os_rotate(m->id, m->connector, (u16)degrees, err)) return false;
    if (!args->json) out_fmt("rotated %s to %u°\n", m->model, degrees);
    *result = about_monitor(a, m);
    json_set(*result, "degrees", json_new_int(a, degrees));
    return true;
}

// ---- which is which

bool monitor_command(Arena *a, Monitor *m, const Args *args, Json **result, Err *err) {
    switch (args->command) {
    case CMD_STATUS: status(a, m, args, result); return true;
    case CMD_FEATURES: show_features(a, m, args, result); return true;
    case CMD_GET: return get(a, m, args, result, err);
    case CMD_SET: return set(a, m, args, result, err);
    case CMD_DEBUG: debug(a, m, args, result); return true;
    case CMD_CAPS: return caps(a, m, args, result, err);
    case CMD_RAW: return raw(a, m, args, result, err);
    case CMD_PROFILE_SAVE: return save_profile(a, m, args, result, err);
    case CMD_PROFILE_APPLY: return apply_profile(a, m, args, result, err);
    case CMD_REPORT: report(a, m, args, result); return true;
    case CMD_FIRMWARE_CHECK: return check_firmware(a, m, args, result, err);
    case CMD_COLOR_REPORT: return color_report(a, m, args, result, err);
    case CMD_ZENSCREEN: zenscreen(a, m, args, result); return true;
    case CMD_OS_HDR: return set_hdr(a, m, args, result, err);
    case CMD_OS_ROTATE: return rotate(a, m, args, result, err);
    default: return fail(err, "this command needs no monitor");
    }
}
