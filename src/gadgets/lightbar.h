// The USB light bar some ASUS monitors carry (0b05:1ac8): a white light towards the desk and a
// coloured one towards the wall. Presets and automatic switching are in saved/.
#pragma once
#include "base/fields.h"
#include "bus/hid.h"

enum { LIGHTBAR_VID = 0x0B05, LIGHTBAR_PID = 0x1AC8, LIGHTBAR_REPORT_LEN = 65, LIGHTBAR_MAX = 8 };

// How the coloured light moves. The numbers are the device's own.
typedef enum {
    EFFECT_STATIC = 1,
    EFFECT_BREATH,
    EFFECT_STROBE,
    EFFECT_CYCLE,
    EFFECT_RAINBOW,
} Effect;

// Everything a person can set: the white light in front, and the coloured one.
typedef struct {
    bool front_on, rgb_on;
    u8 brightness, r, g, b; // brightness in percent
    u16 kelvin;
    Effect effect;
} LightbarZones;

// Texts are NULL when unknown.
typedef struct {
    const char *path, *serial, *model, *firmware;
    bool overpower;
    LightbarZones zones;
} LightbarState;

// ---- the device

// Opens every light bar.
size_t lightbar_find(Hid out[LIGHTBAR_MAX]);
// What cannot be read keeps its default.
void lightbar_state(Hid *h, Arena *a, LightbarState *out);

bool lightbar_apply(Hid *h, const LightbarZones *zones, Err *err);
bool lightbar_off(Hid *h, Err *err);
bool lightbar_set_white(Hid *h, u8 brightness, u16 kelvin, Err *err);
bool lightbar_set_rgb(Hid *h, Effect effect, u8 r, u8 g, u8 b, Err *err);
bool lightbar_front_off(Hid *h, Err *err);
bool lightbar_rgb_off(Hid *h, Err *err);

// ---- the settings in words and JSON

LightbarZones lightbar_default_zones(void);
// A word a person may type, such as "breathing" or "color-cycle".
bool effect_parse(const char *word, Effect *out);
const char *effect_name(Effect effect); // "Static"

Json *lightbar_state_json(Arena *a, const LightbarState *state);
// The zones as members of an object, and back.
void zones_to_json(Arena *a, Json *object, const LightbarZones *zones);
LightbarZones zones_from_fields(Fields *f);

// ---- white light (for the tests as well)

// The front light mixes a cool and a warm row of LEDs. Their power, each 0 to 255.
void white_duty(u8 brightness, u16 kelvin, u8 *cool, u8 *warm);
// False when the light is off.
bool duty_to_white(u8 cool, u8 warm, u8 *brightness, u16 *kelvin);
