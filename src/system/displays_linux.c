// Linux has no single interface for these, so each one asks the desktop's own tool: hyprctl
// (Hyprland), xrandr (X11) or kscreen-doctor (KDE Plasma).
#include "displays.h"
#include "base/number.h"
#include "base/process.h"
#include "base/str_list.h"
#include "base/text.h"
#include <math.h>
#include <string.h>

// ---- Hyprland

static u32 rounded_u32(double v) {
    return v >= UINT32_MAX ? UINT32_MAX : v > 0 ? (u32)round(v) : 0;
}

static bool hyprland_display(const Json *monitor, OsDisplay *out) {
    const char *name = json_str(json_get(monitor, "name"), NULL);
    i64 width = json_int(json_get(monitor, "width"), -1);
    i64 height = json_int(json_get(monitor, "height"), -1);
    if (!name || width < 0 || height < 0) return false;
    i64 transform = json_int(json_get(monitor, "transform"), 0); // 4 and up are mirrored
    ScreenRect area = {
        (i32)json_int(json_get(monitor, "x"), 0),
        (i32)json_int(json_get(monitor, "y"), 0),
        (i32)width,
        (i32)height,
    };
    *out = (OsDisplay){
        .id = name,
        .name = name,
        .bounds = area,
        .work_area = area,
        .width = (u32)width,
        .height = (u32)height,
        .refresh_hz = rounded_u32(json_double(json_get(monitor, "refreshRate"), 60.0)),
        .orientation = transform >= 1 && transform <= 3 ? (u16)(transform * 90) : 0,
        .primary = json_bool(json_get(monitor, "focused"), false),
    };
    return true;
}
// NULL when Hyprland is not running.
static OsDisplay *hyprland_displays(Arena *a, size_t *count) {
    char *text = run_command(a, (const char *[]){"hyprctl", "monitors", "-j", NULL});
    Json *monitors = text ? json_parse(a, text, NULL) : NULL;
    if (!json_is(monitors, JSON_ARRAY)) return NULL;
    OsDisplay *list = NEW_ARRAY(a, OsDisplay, monitors->count);
    JSON_EACH (monitor, monitors)
        if (hyprland_display(monitor, &list[*count])) ++*count;
    return list;
}

// ---- X11

static bool parse_i32(const char *s, i32 *out) {
    const char *digits = s + (*s == '-');
    i64 value;
    if (strspn(digits, "0123456789") != strlen(digits) || !parse_number(s, &value)
        || value < INT32_MIN || value > INT32_MAX)
        return false;
    *out = (i32)value;
    return true;
}
// "2560x1440+1920+0"
static bool parse_geometry(Arena *a, const char *word, ScreenRect *out) {
    StrList parts = str_split(a, word, '+');
    if (parts.len < 2) return false;
    StrList size = str_split(a, parts.at[0], 'x');
    ScreenRect r = {0};
    if (size.len != 2 || !parse_i32(size.at[0], &r.w) || !parse_i32(size.at[1], &r.h)) return false;
    parse_i32(parts.at[1], &r.x);
    if (parts.len > 2) parse_i32(parts.at[2], &r.y);
    *out = r;
    return true;
}
// "DP-1 connected primary 2560x1440+0+0 (normal left inverted right x axis y axis) 597mm x 336mm"
static OsDisplay xrandr_display(Arena *a, const char *line) {
    ScreenRect area = {0, 0, 1920, 1080}; // connected but switched off
    const char *name = "";
    bool found = false;
    StrList words = str_split(a, line, ' ');
    for (size_t i = 0; i < words.len && !found; i++) {
        if (!*name) name = words.at[i];
        found = parse_geometry(a, words.at[i], &area);
    }
    return (OsDisplay){
        .id = name,
        .name = name,
        .bounds = area,
        .work_area = area,
        .width = (u32)area.w,
        .height = (u32)area.h,
        .refresh_hz = 60,
        .primary = strstr(line, " primary ") != NULL,
    };
}

static OsDisplay *x11_displays(Arena *a, size_t *count) {
    char *text = run_command(a, (const char *[]){"xrandr", "--query", NULL});
    if (!text) return NULL;
    StrList lines = str_split(a, text, '\n');
    OsDisplay *list = NEW_ARRAY(a, OsDisplay, lines.len);
    for (size_t i = 0; i < lines.len; i++)
        if (strstr(lines.at[i], " connected")) list[(*count)++] = xrandr_display(a, lines.at[i]);
    return list;
}

// ---- both

OsDisplay *os_displays(Arena *a, size_t *count) {
    *count = 0;
    OsDisplay *list = hyprland_displays(a, count);
    return list ? list : x11_displays(a, count);
}

char *os_monitor_under_cursor(Arena *a) {
    char *text = run_command(a, (const char *[]){"hyprctl", "activeworkspace", "-j", NULL});
    Json *workspace = text ? json_parse(a, text, NULL) : NULL;
    return str_dup(a, json_str(json_get(workspace, "monitor"), NULL));
}

// ---- HDR and rotation

bool os_set_hdr(const char *id, bool on, Err *err) {
    Arena t = {0};
    const char *change = str_fmt(&t, "output.%s.hdr.%s", id, on ? "enable" : "disable");
    bool ok = run_command(&t, (const char *[]){"kscreen-doctor", change, NULL});
    arena_release(&t);
    return ok
           || fail(err, "OS HDR toggling on Linux currently requires KDE Plasma (kscreen-doctor)");
}

// What the tools call each quarter turn.
typedef struct {
    const char *xrandr, *kde, *hyprland;
} Turn;
static const Turn TURNS[] = {
    {"normal", "none", "0"},
    {"right", "right", "1"},
    {"inverted", "inverted", "2"},
    {"left", "left", "3"},
};

// The first tool that works has done it.
static bool rotate(Arena *a, const char *connector, const Turn *turn) {
    if (run_command(
            a, (const char *[]){"xrandr", "--output", connector, "--rotate", turn->xrandr, NULL}))
        return true;
    const char *kde = str_fmt(a, "output.%s.rotation.%s", connector, turn->kde);
    if (run_command(a, (const char *[]){"kscreen-doctor", kde, NULL})) return true;
    const char *hyprland = str_fmt(a, "%s,preferred,auto,1,transform,%s", connector,
                                   turn->hyprland);
    return run_command(a, (const char *[]){"hyprctl", "keyword", "monitor", hyprland, NULL});
}
bool os_rotate(UNUSED const char *id, const char *connector, u16 degrees, Err *err) {
    if (!connector) return fail(err, "missing connector name for Linux rotation");
    degrees %= 360;
    if (degrees % 90) return fail(err, "unsupported orientation: %u", degrees);
    Arena t = {0};
    bool ok = rotate(&t, connector, &TURNS[degrees / 90]);
    arena_release(&t);
    return ok || fail(err, "couldn't rotate %s (tried xrandr, kscreen-doctor, hyprctl)", connector);
}
