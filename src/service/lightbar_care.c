// See lightbar_care.h.
#include "lightbar_care.h"
#include "base/clock.h"
#include "base/text.h"
#include "saved/program_rules.h"
#include <string.h>

// ---- telling the app

static LightbarState copy_state(Arena *a, const LightbarState *from) {
    LightbarState copy = *from;
    copy.path = str_dup(a, from->path);
    copy.serial = str_dup(a, from->serial);
    copy.model = str_dup(a, from->model);
    copy.firmware = str_dup(a, from->firmware);
    return copy;
}

static void publish(const LightbarCare *l, const char *active_preset) {
    Event e = {.kind = EVENT_LIGHTBAR};
    if (l->count) {
        e.lightbar = NEW(&e.arena, LightbarInfo);
        *e.lightbar = (LightbarInfo){
            .count = l->count,
            .state = copy_state(&e.arena, &l->state),
            .presets = lightbar_presets_copy(&e.arena, &l->presets),
            .active_preset = str_dup(&e.arena, active_preset),
        };
    }
    event_send(e);
}

static void publish_rules(const LightbarCare *l) {
    Event e = {.kind = EVENT_LIGHTBAR_RULES};
    e.lightbar_rules = lightbar_rules_copy(&e.arena, &l->rules);
    event_send(e);
}

// ---- finding it

static void close_devices(LightbarCare *l) {
    for (size_t i = 0; i < l->count; i++)
        hid_close(&l->devices[i]);
    l->count = 0;
}

static bool find(LightbarCare *l) {
    close_devices(l);
    l->count = lightbar_find(l->devices);
    return l->count > 0;
}

void lightbar_care_search(LightbarCare *l, bool also_none) {
    if (find(l)) {
        arena_reset(&l->arena);
        l->state = (LightbarState){0};
        lightbar_state(&l->devices[0], &l->arena, &l->state);
        l->presets = lightbar_presets_load(&l->arena, l->state.serial);
        // It may be another one, or have forgotten what it showed.
        l->chosen_preset[0] = 0;
    }
    if (l->count || also_none) publish(l, NULL);
}

void lightbar_care_open(LightbarCare *l) {
    *l = (LightbarCare){0};
    l->state.zones = lightbar_default_zones();
    l->presets = lightbar_presets_load(&l->arena, NULL);
    l->rules = lightbar_rules_load(&l->rules_arena);
    publish_rules(l);
}

void lightbar_care_close(LightbarCare *l) {
    close_devices(l);
    arena_release(&l->arena);
    arena_release(&l->rules_arena);
}

// ---- changing it

// LIGHT_OFF: both, whatever the zones say.
typedef enum { LIGHT_FRONT, LIGHT_GLOW, LIGHT_BOTH, LIGHT_OFF } Lights;

static bool write_one(Hid *device, const LightbarZones *z, Lights lights, Err *err) {
    switch (lights) {
    case LIGHT_FRONT:
        if (!z->front_on || !z->brightness) return lightbar_front_off(device, err);
        return lightbar_set_white(device, z->brightness, z->kelvin, err);
    case LIGHT_GLOW:
        if (!z->rgb_on) return lightbar_rgb_off(device, err);
        return lightbar_set_rgb(device, z->glow, z->r, z->g, z->b, err);
    case LIGHT_BOTH: return lightbar_apply(device, z, err);
    case LIGHT_OFF: return lightbar_off(device, err);
    }
    return false;
}

static bool write_all(LightbarCare *l, Lights lights, Err *err) {
    for (size_t i = 0; i < l->count; i++)
        if (!write_one(&l->devices[i], &l->state.zones, lights, err)) return false;
    return true;
}

// Has the light bars show `state.zones`. One that was unplugged and came back has to be found again
// first.
static bool show_zones(LightbarCare *l, Lights lights, Err *err) {
    if (!l->count && !find(l)) return fail(err, "Light bar not found");
    if (write_all(l, lights, NULL)) return true;
    if (!find(l)) return fail(err, "Light bar disconnected");
    if (write_all(l, lights, err)) return true;
    close_devices(l);
    return fail_context(err, "Light bar update failed");
}

// Tells the app what came of it. `preset` is the name of what is shown, or NULL.
static void apply(LightbarCare *l, Lights lights, const char *preset) {
    Err err;
    bool ok = show_zones(l, lights, &err);
    publish(l, ok ? preset : NULL);
    if (!ok) event_message(true, "%s", err.msg);
}

// The same for a change that nobody asked for just now, which is tried again until it works: that
// it does not is told once.
static bool apply_by_itself(LightbarCare *l, Lights lights, const char *preset) {
    Err err;
    bool ok = show_zones(l, lights, &err);
    // Switched off with the screen, it still is set to what the app shows.
    if (!ok || lights != LIGHT_OFF) publish(l, ok ? preset : NULL);
    if (!ok && !l->has_complained) event_message(true, "%s", err.msg);
    l->has_complained = !ok;
    return ok;
}

// ---- presets

static LightbarPreset *preset_named(LightbarPresets presets, const char *name) {
    for (size_t i = 0; i < presets.count; i++)
        if (str_eqi(presets.at[i].name, name)) return &presets.at[i];
    return NULL;
}

static void apply_preset(LightbarCare *l, const char *name) {
    const LightbarPreset *preset = preset_named(l->presets, name);
    if (!preset) return;
    l->state.zones = preset->zones;
    apply(l, LIGHT_BOTH, preset->name);
}

static void save_preset(LightbarCare *l, const char *name) {
    LightbarPreset *preset = preset_named(l->presets, name);
    Err err;
    if (!preset) {
        event_message(true, "There is no Light Bar preset \"%s\"", name);
        return;
    }
    preset->zones = l->state.zones;
    if (!lightbar_presets_save(l->state.serial, &l->presets, &err)) {
        event_message(true, "Couldn't save preset: %s", err.msg);
        return;
    }
    publish(l, name);
    event_message(false, "Updated Light Bar preset \"%s\"", name);
}

static void reset_preset(LightbarCare *l, const char *name) {
    Arena t = {0};
    const LightbarPreset *original = preset_named(lightbar_default_presets(&t), name);
    LightbarPreset *preset = preset_named(l->presets, name);
    if (original && preset) {
        Err err;
        preset->zones = original->zones;
        if (!lightbar_presets_save(l->state.serial, &l->presets, &err))
            event_message(true, "Couldn't save preset: %s", err.msg);
        apply_preset(l, name);
    }
    arena_release(&t);
}

// ---- what it does by itself

bool lightbar_care_has_rules(const LightbarCare *l) {
    return l->count && (l->rules.trigger != BAR_BY_HAND || l->rules.off == BAR_OFF_WITH_SCREEN);
}
bool lightbar_care_needs_programs(const LightbarCare *l) {
    return l->count && l->rules.trigger == BAR_BY_PROGRAM;
}

static bool all_screens_are_off(const Desk *d) {
    for (size_t i = 0; i < d->found_count; i++)
        if (!monitor_is_off(&d->found[i])) return false;
    return true;
}

static void follow_screens(LightbarCare *l, const Desk *d) {
    if (l->rules.off != BAR_OFF_WITH_SCREEN || !d->found_count) return;
    bool off = all_screens_are_off(d);
    if (off == l->is_off_with_screen) return;
    // When it does not work, the next look tries again.
    if (apply_by_itself(l, off ? LIGHT_OFF : LIGHT_BOTH, NULL)) l->is_off_with_screen = off;
}

static bool runs(const RunningApps *running, const char *wanted) {
    return (running->foreground && program_matches(running->foreground, wanted))
           || any_program_matches(&running->processes, wanted);
}

static const char *wanted_preset(const LightbarRules *rules, const RunningApps *running) {
    if (rules->trigger == BAR_BY_TIME) {
        LocalTime now = local_time();
        const LightbarSlot *slot = lightbar_active_slot(rules, now.hour, now.minute);
        return slot ? slot->preset : NULL;
    }
    if (rules->trigger != BAR_BY_PROGRAM || !running) return NULL;
    for (size_t i = 0; i < rules->program_count; i++) {
        const LightbarProgram *program = &rules->programs[i];
        if (program->enabled && runs(running, program->process)) return program->preset;
    }
    return NULL;
}

void lightbar_care_follow_rules(LightbarCare *l, const Desk *d, const RunningApps *running) {
    if (!l->count) return;
    follow_screens(l, d);
    if (l->is_off_with_screen) return;
    const char *preset = wanted_preset(&l->rules, running);
    if (!preset || str_eq(preset, l->chosen_preset)) return;
    const LightbarPreset *found = preset_named(l->presets, preset);
    if (found) l->state.zones = found->zones;
    if (!found || apply_by_itself(l, LIGHT_BOTH, found->name))
        copy_text(l->chosen_preset, sizeof l->chosen_preset, preset);
}

static void set_rules(LightbarCare *l, const LightbarRules *rules) {
    Err err;
    if (!lightbar_rules_save(rules, &err)) {
        event_message(true, "Couldn't save Light Bar automation: %s", err.msg);
        // The app shows the new ones already.
        publish_rules(l);
        return;
    }
    arena_reset(&l->rules_arena);
    l->rules = lightbar_rules_copy(&l->rules_arena, rules);
    l->chosen_preset[0] = 0;
    if (rules->off != BAR_OFF_WITH_SCREEN) {
        // Nobody else would switch it on again.
        if (l->is_off_with_screen && l->count) apply(l, LIGHT_BOTH, NULL);
        l->is_off_with_screen = false;
    }
    publish_rules(l);
}

// ---- requests

static void change_front(LightbarCare *l, bool on, u8 brightness, u16 kelvin) {
    LightbarZones *z = &l->state.zones;
    z->front_on = on && brightness;
    z->brightness = MIN(brightness, 100);
    z->kelvin = kelvin;
    apply(l, LIGHT_FRONT, NULL);
}

bool lightbar_care_request(LightbarCare *l, const Request *r) {
    LightbarZones *z = &l->state.zones;
    switch (r->kind) {
    case REQUEST_FIND_LIGHTBAR: lightbar_care_search(l, true); return true;
    case REQUEST_LIGHTBAR_POWER:
        z->front_on = r->lightbar_power.on;
        z->rgb_on = r->lightbar_power.on && z->rgb_on;
        apply(l, LIGHT_BOTH, NULL);
        return true;
    case REQUEST_LIGHTBAR_BRIGHTNESS:
        change_front(l, true, r->lightbar_brightness.percent, z->kelvin);
        return true;
    case REQUEST_LIGHTBAR_FRONT:
        change_front(l, r->lightbar_front.on, r->lightbar_front.brightness,
                     CLAMP(r->lightbar_front.kelvin, 2700, 6500));
        return true;
    case REQUEST_LIGHTBAR_GLOW:
        z->rgb_on = r->lightbar_glow.on;
        z->glow = r->lightbar_glow.glow;
        z->r = r->lightbar_glow.r;
        z->g = r->lightbar_glow.g;
        z->b = r->lightbar_glow.b;
        apply(l, LIGHT_GLOW, NULL);
        return true;
    case REQUEST_APPLY_LIGHTBAR_PRESET: apply_preset(l, r->lightbar_preset.name); return true;
    case REQUEST_SAVE_LIGHTBAR_PRESET: save_preset(l, r->lightbar_preset.name); return true;
    case REQUEST_RESET_LIGHTBAR_PRESET: reset_preset(l, r->lightbar_preset.name); return true;
    case REQUEST_LIGHTBAR_RULES: set_rules(l, &r->lightbar_rules); return true;
    default: return false;
    }
}
