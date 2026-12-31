// lightbar_presets.json: named settings of the light bar, kept for each light bar by serial number.
#pragma once
#include "base/json.h"
#include "gadgets/lightbar.h"

typedef struct {
    const char *name;
    LightbarZones zones;
} LightbarPreset;
typedef struct {
    LightbarPreset *at;
    size_t count;
} LightbarPresets;

LightbarPresets lightbar_default_presets(Arena *a);
// The defaults when nothing is saved for this light bar. `serial` may be NULL.
LightbarPresets lightbar_presets_load(Arena *a, const char *serial);
bool lightbar_presets_save(const char *serial, const LightbarPresets *presets, Err *err);
LightbarPresets lightbar_presets_copy(Arena *a, const LightbarPresets *presets);
Json *lightbar_preset_json(Arena *a, const LightbarPreset *preset);
