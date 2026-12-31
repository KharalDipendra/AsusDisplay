// The USB light bar some ASUS monitors carry (0b05:1ac8).
#pragma once
#include "../base/json.h"
#include "../transport/hid.h"

enum { LIGHTBAR_VID = 0x0B05, LIGHTBAR_PID = 0x1AC8, LIGHTBAR_REPORT_LEN = 65, LIGHTBAR_MAX = 8 };
typedef enum { EFFECT_STATIC = 1, EFFECT_BREATH, EFFECT_STROBE, EFFECT_CYCLE, EFFECT_RAINBOW } Effect;
typedef struct { bool front_on, rgb_on; u8 brightness, r, g, b; u16 kelvin; Effect effect; } LightbarZones;
typedef struct { const char *path, *serial, *model, *firmware; bool overpower; LightbarZones zones; } LightbarState;  // NULL = unknown
typedef struct { const char *name; LightbarZones zones; } LightbarPreset;
typedef struct { LightbarPreset *at; size_t count; } LightbarPresets;

bool effect_parse(const char *s, Effect *out);
const char *effect_name(Effect e);          // "Static"
LightbarZones lightbar_default_zones(void);
void white_duty(u8 brightness, u16 kelvin, u8 *cool, u8 *warm);
bool duty_to_white(u8 cool, u8 warm, u8 *brightness, u16 *kelvin);  // false when the light is off
void rgb_report(Effect e, u8 r, u8 g, u8 b, u8 out[LIGHTBAR_REPORT_LEN]);
void white_report(u8 cool, u8 warm, u8 out[LIGHTBAR_REPORT_LEN]);

size_t lightbar_find(Hid out[LIGHTBAR_MAX]);
void lightbar_state(Hid *h, Arena *a, LightbarState *out);
Json *lightbar_state_json(Arena *a, const LightbarState *s);
Json *lightbar_preset_json(Arena *a, const LightbarPreset *p);
bool lightbar_set_white(Hid *h, u8 brightness, u16 kelvin, Err *err);
bool lightbar_set_rgb(Hid *h, Effect e, u8 r, u8 g, u8 b, Err *err);
bool lightbar_front_off(Hid *h, Err *err);
bool lightbar_rgb_off(Hid *h, Err *err);
bool lightbar_apply(Hid *h, const LightbarZones *z, Err *err);
bool lightbar_off(Hid *h, Err *err);

LightbarPresets lightbar_default_presets(Arena *a);
LightbarPresets lightbar_presets_load(Arena *a, const char *serial);  // serial may be NULL
bool lightbar_presets_save(const char *serial, const LightbarPresets *p, Err *err);

typedef enum { BAR_AUTO_NONE, BAR_AUTO_APPS, BAR_AUTO_SCHEDULE } LightbarAuto;
typedef enum { BAR_OFF_NONE, BAR_OFF_WITH_SCREEN, BAR_OFF_WITH_SUSPEND } LightbarAutoOff;
typedef struct { const char *process, *preset; bool enabled; } LightbarAppRule;
typedef struct { u8 start_hour, start_minute, end_hour, end_minute; const char *preset; bool enabled; } LightbarSlot;
typedef struct {
    LightbarAuto mode;
    LightbarAutoOff auto_off;
    LightbarAppRule *rules;
    LightbarSlot *slots;
    size_t rule_count, slot_count;
} LightbarConfig;
LightbarConfig lightbar_config_load(Arena *a);
bool lightbar_config_save(const LightbarConfig *c, Err *err);
bool slot_contains(const LightbarSlot *s, int minute_of_day);
const LightbarSlot *lightbar_active_slot(const LightbarConfig *c, int hour, int minute);  // NULL if none
