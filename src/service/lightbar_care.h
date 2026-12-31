// The light bar while the app runs: finding it, changing it, and the preset that its rules want.
#pragma once
#include "desk.h"

typedef struct {
    // Several light bars all show the same, so the first speaks for them.
    Hid devices[LIGHTBAR_MAX];
    size_t count;
    // `zones` in it is what they are meant to show.
    LightbarState state;
    LightbarPresets presets;
    LightbarRules rules;
    // The preset that the rules chose last, once the light bar shows it. Empty when none.
    char chosen_preset[96];
    // What the rules want could not be shown, and the user was told.
    bool has_complained;
    // The light went off with the screen.
    bool is_off_with_screen;
    // Of the state and the presets, and of the rules.
    Arena arena, rules_arena;
} LightbarCare;

// Loads what is saved and tells the app about the rules. Looks for no light bar.
void lightbar_care_open(LightbarCare *l);
void lightbar_care_close(LightbarCare *l);
// False when the request is not about the light bar.
bool lightbar_care_request(LightbarCare *l, const Request *r);

// Looks for it again. Tells the app what was found, and when there is none only if `also_none`.
void lightbar_care_search(LightbarCare *l, bool also_none);

bool lightbar_care_has_rules(const LightbarCare *l);
bool lightbar_care_needs_programs(const LightbarCare *l);
// `running` may be NULL when no rule needs the programs.
void lightbar_care_follow_rules(LightbarCare *l, const Desk *d, const RunningApps *running);
