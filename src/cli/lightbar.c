// The light bar. A command does the same to every light bar that is plugged in.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/text.h"
#include "gadgets/lightbar.h"
#include "saved/lightbar_presets.h"

typedef struct {
    Hid at[LIGHTBAR_MAX];
    size_t count;
} Lightbars;

// ---- status

static const char *or_dash(const char *text) {
    return text ? text : "-";
}

static void print_state(const LightbarState *s) {
    const LightbarZones *z = &s->zones;
    out_fmt("%s (%s) FW=%s serial=%s\n", s->model ? s->model : "LightBar", s->path,
            or_dash(s->firmware), or_dash(s->serial));
    out_fmt("  front: %s (%u%% / %uK) · back RGB: %s (%s, %u,%u,%u) · overpower=%s\n",
            on_off(z->front_on), z->brightness, z->kelvin, on_off(z->rgb_on), glow_name(z->glow),
            z->r, z->g, z->b, s->overpower ? "true" : "false");
}

static void show_status(Arena *a, const Command *c, Lightbars *bars) {
    Json *list = json_array(a);
    for (size_t i = 0; i < bars->count; i++) {
        LightbarState state;
        lightbar_state(&bars->at[i], a, &state);
        json_add(list, lightbar_state_json(a, &state));
        if (!c->json) print_state(&state);
    }
    print_result(a, c, list, NULL);
}

// ---- changing

static bool set_white(Arena *a, const Command *c, Lightbars *bars, Err *err) {
    u8 brightness = c->lightbar_white.brightness;
    u16 kelvin = c->lightbar_white.kelvin;
    for (size_t i = 0; i < bars->count; i++)
        if (!lightbar_set_white(&bars->at[i], brightness, kelvin, err)) return false;
    Json *o = object_with(a, "ok", json_new_bool(a, true));
    json_set(o, "brightness", json_new_int(a, brightness));
    json_set(o, "kelvin", json_new_int(a, kelvin));
    print_result(a, c, o, NULL);
    return true;
}

static bool set_rgb(Arena *a, const Command *c, Lightbars *bars, Err *err) {
    u8 r = c->lightbar_rgb.r, g = c->lightbar_rgb.g, b = c->lightbar_rgb.b;
    Glow glow;
    if (!glow_parse(c->lightbar_rgb.effect, &glow))
        return fail(err, "effect is static, breath, strobe, cycle or rainbow");
    for (size_t i = 0; i < bars->count; i++)
        if (!lightbar_set_rgb(&bars->at[i], glow, r, g, b, err)) return false;
    Json *o = object_with(a, "ok", json_new_bool(a, true));
    json_set(o, "effect", json_new_str(a, glow_name(glow)));
    json_set(o, "r", json_new_int(a, r));
    json_set(o, "g", json_new_int(a, g));
    json_set(o, "b", json_new_int(a, b));
    print_result(a, c, o, NULL);
    return true;
}

typedef bool SwitchOff(Hid *h, Err *err);

static bool switch_off(Arena *a, const Command *c, Lightbars *bars, SwitchOff *off,
                       const char *action, Err *err) {
    for (size_t i = 0; i < bars->count; i++)
        if (!off(&bars->at[i], err)) return false;
    Json *o = object_with(a, "ok", json_new_bool(a, true));
    json_set(o, "action", json_new_str(a, action));
    print_result(a, c, o, NULL);
    return true;
}

// The presets are those of the first light bar.
static bool apply_preset(Arena *a, const Command *c, Lightbars *bars, Err *err) {
    const char *serial = *bars->at[0].serial ? bars->at[0].serial : NULL;
    LightbarPresets presets = lightbar_presets_load(a, serial);
    const LightbarPreset *preset = NULL;
    for (size_t i = 0; i < presets.count && !preset; i++)
        if (str_is(c->lightbar_preset.name, presets.at[i].name)) preset = &presets.at[i];
    if (!preset) return fail(err, "light bar preset '%s' not found", c->lightbar_preset.name);
    for (size_t i = 0; i < bars->count; i++)
        if (!lightbar_apply(&bars->at[i], &preset->zones, err)) return false;
    print_result(a, c, lightbar_preset_json(a, preset),
                 str_fmt(a, "applied light bar preset '%s'", preset->name));
    return true;
}

// ---- which is which

static bool run(Arena *a, const Command *c, Lightbars *bars, Err *err) {
    switch (c->id) {
    case CMD_LIGHTBAR_WHITE: return set_white(a, c, bars, err);
    case CMD_LIGHTBAR_RGB: return set_rgb(a, c, bars, err);
    case CMD_LIGHTBAR_FRONT_OFF:
        return switch_off(a, c, bars, lightbar_front_off, "front-off", err);
    case CMD_LIGHTBAR_RGB_OFF: return switch_off(a, c, bars, lightbar_rgb_off, "rgb-off", err);
    case CMD_LIGHTBAR_PRESET: return apply_preset(a, c, bars, err);
    case CMD_LIGHTBAR_OFF: return switch_off(a, c, bars, lightbar_off, "off", err);
    default: show_status(a, c, bars); return true;
    }
}

bool use_lightbars(Arena *a, const Command *c, Err *err) {
    Lightbars bars;
    bars.count = lightbar_find(bars.at);
    if (!bars.count && c->id == CMD_LIGHTBAR_STATUS && c->json) {
        print_json(a, json_array(a));
        return true;
    }
    if (!bars.count) return fail(err, "no light bar found (USB 0b05:1ac8)");
    bool ok = run(a, c, &bars, err);
    for (size_t i = 0; i < bars.count; i++)
        hid_close(&bars.at[i]);
    return ok;
}
