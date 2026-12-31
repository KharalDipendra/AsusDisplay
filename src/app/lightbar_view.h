// The light bar: its light, its presets, and when it changes its preset by itself.
//
// While there is no light bar, everything a person could do to it does nothing.
#pragma once
#include "service/channel.h"

typedef struct {
    // Until the service has looked for it.
    bool is_known;
    // NULL when there is none.
    LightbarInfo *bar;
    LightbarRules rules;
    // Answers from before these are old.
    u32 light_request, rules_request;
    Arena bar_arena, rules_arena;
} LightbarView;

// The light and the rules.
void lightbar_take(LightbarView *v, Event *e);
void lightbar_release(LightbarView *v);

// ---- the light. Shows the new state at once

void lightbar_set_power(LightbarView *v, bool on);
void lightbar_set_brightness(LightbarView *v, u8 percent);
void lightbar_set_front(LightbarView *v, bool on, u8 brightness, u16 kelvin);
void lightbar_set_glow(LightbarView *v, bool on, Glow glow, u8 r, u8 g, u8 b);
void lightbar_apply_preset(const LightbarView *v, const char *name);
// Stores the light as it is now under that name.
void lightbar_save_preset(const LightbarView *v, const char *name);
void lightbar_reset_preset(const LightbarView *v, const char *name);

// ---- the rules. The service saves each change and acts on it

void lightbar_set_trigger(LightbarView *v, LightbarTrigger trigger);
void lightbar_set_off(LightbarView *v, LightbarOff off);
// False when there is no name.
bool lightbar_add_program(LightbarView *v, const char *process, const char *preset);
void lightbar_remove_program(LightbarView *v, size_t program);
// 22:00 to 06:00.
void lightbar_add_night(LightbarView *v, const char *preset);
void lightbar_remove_slot(LightbarView *v, size_t slot);
