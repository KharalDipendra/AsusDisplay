#include "lightbar_view.h"
#include "base/array.h"
#include "base/text.h"

// What was changed here since the service looked is kept, or a colour slider would jump back while
// it is dragged.
static void take_light(LightbarView *v, Event *e) {
    LightbarInfo *bar = e->lightbar;
    if (bar && v->bar && e->answers < v->light_request) bar->state.zones = v->bar->state.zones;
    v->is_known = true;
    v->bar = bar;
    arena_move(&v->bar_arena, &e->arena);
}

static void take_rules(LightbarView *v, Event *e) {
    if (e->answers < v->rules_request) return;
    v->rules = e->lightbar_rules;
    arena_move(&v->rules_arena, &e->arena);
}

void lightbar_take(LightbarView *v, Event *e) {
    if (e->kind == EVENT_LIGHTBAR)
        take_light(v, e);
    else
        take_rules(v, e);
}

void lightbar_release(LightbarView *v) {
    arena_release(&v->bar_arena);
    arena_release(&v->rules_arena);
}

// ---- the light

void lightbar_set_power(LightbarView *v, bool on) {
    if (!v->bar) return;
    LightbarZones *z = &v->bar->state.zones;
    v->light_request = request_send(
        (Request){.kind = REQUEST_LIGHTBAR_POWER, .lightbar_power = {.on = on}});
    z->front_on = on;
    z->rgb_on = on && z->rgb_on;
}

void lightbar_set_brightness(LightbarView *v, u8 percent) {
    if (!v->bar) return;
    LightbarZones *z = &v->bar->state.zones;
    v->light_request = request_send((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS,
                                              .lightbar_brightness = {.percent = percent}});
    z->front_on = percent > 0;
    z->brightness = percent;
}

void lightbar_set_front(LightbarView *v, bool on, u8 brightness, u16 kelvin) {
    if (!v->bar) return;
    LightbarZones *z = &v->bar->state.zones;
    v->light_request = request_send(
        (Request){.kind = REQUEST_LIGHTBAR_FRONT, .lightbar_front = {on, brightness, kelvin}});
    z->front_on = on;
    z->brightness = brightness;
    z->kelvin = kelvin;
}

void lightbar_set_glow(LightbarView *v, bool on, Glow glow, u8 r, u8 g, u8 b) {
    if (!v->bar) return;
    LightbarZones *z = &v->bar->state.zones;
    v->light_request = request_send(
        (Request){.kind = REQUEST_LIGHTBAR_GLOW, .lightbar_glow = {on, glow, r, g, b}});
    z->rgb_on = on;
    z->glow = glow;
    z->r = r;
    z->g = g;
    z->b = b;
}

// ---- presets

static void send_preset(const LightbarView *v, RequestKind kind, const char *name) {
    if (!v->bar) return;
    Request r = {.kind = kind};
    r.lightbar_preset.name = str_dup(&r.arena, name);
    request_send(r);
}

void lightbar_apply_preset(const LightbarView *v, const char *name) {
    send_preset(v, REQUEST_APPLY_LIGHTBAR_PRESET, name);
}

void lightbar_save_preset(const LightbarView *v, const char *name) {
    send_preset(v, REQUEST_SAVE_LIGHTBAR_PRESET, name);
}

void lightbar_reset_preset(const LightbarView *v, const char *name) {
    send_preset(v, REQUEST_RESET_LIGHTBAR_PRESET, name);
}

// ---- the rules

static void send_rules(LightbarView *v) {
    Request r = {.kind = REQUEST_LIGHTBAR_RULES};
    r.lightbar_rules = lightbar_rules_copy(&r.arena, &v->rules);
    v->rules_request = request_send(r);
}

void lightbar_set_trigger(LightbarView *v, LightbarTrigger trigger) {
    if (!v->bar) return;
    v->rules.trigger = trigger;
    send_rules(v);
}

void lightbar_set_off(LightbarView *v, LightbarOff off) {
    if (!v->bar) return;
    v->rules.off = off;
    send_rules(v);
}

bool lightbar_add_program(LightbarView *v, const char *process, const char *preset) {
    LightbarRules *rules = &v->rules;
    Arena *arena = &v->rules_arena;
    if (!v->bar || is_blank(process)) return false;
    size_t last = rules->program_count++;
    rules->programs = array_with_gap(arena, rules->programs, last, last, sizeof *rules->programs);
    rules->programs[last] = (LightbarProgram){
        .process = str_trim(arena, process), .preset = str_dup(arena, preset), .enabled = true};
    send_rules(v);
    return true;
}

void lightbar_remove_program(LightbarView *v, size_t program) {
    LightbarRules *rules = &v->rules;
    if (program >= rules->program_count) return;
    array_remove(rules->programs, rules->program_count--, program, sizeof *rules->programs);
    send_rules(v);
}

void lightbar_add_night(LightbarView *v, const char *preset) {
    enum { MOST_SLOTS = 10 };
    LightbarRules *rules = &v->rules;
    Arena *arena = &v->rules_arena;
    if (!v->bar || rules->slot_count >= MOST_SLOTS) return;
    size_t last = rules->slot_count++;
    rules->slots = array_with_gap(arena, rules->slots, last, last, sizeof *rules->slots);
    rules->slots[last] = (LightbarSlot){
        .start_hour = 22, .end_hour = 6, .preset = str_dup(arena, preset), .enabled = true};
    send_rules(v);
}

void lightbar_remove_slot(LightbarView *v, size_t slot) {
    LightbarRules *rules = &v->rules;
    if (slot >= rules->slot_count) return;
    array_remove(rules->slots, rules->slot_count--, slot, sizeof *rules->slots);
    send_rules(v);
}
