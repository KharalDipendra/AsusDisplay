#include "lightbar.h"
#include "base/text.h"
#include "base/utf8.h"
#include <math.h>

enum { DEFAULT_KELVIN = 4600 };

LightbarZones lightbar_default_zones(void) {
    return (LightbarZones){
        .brightness = 70,
        .kelvin = DEFAULT_KELVIN,
        .effect = EFFECT_STATIC,
        .r = 196,
        .g = 167,
        .b = 231,
    };
}

// ---- white light

enum { WARM_KELVIN = 2700, COOL_KELVIN = 6500, KELVIN_RANGE = COOL_KELVIN - WARM_KELVIN };
// Both rows of LEDs together never get more than 70% of full power.
static const double MAX_POWER = 0.7;

void white_duty(u8 brightness, u16 kelvin, u8 *cool, u8 *warm) {
    int total = (int)round(MIN(brightness, 100) * MAX_POWER / 100.0 * 255.0);
    int above_warm = CLAMP(kelvin, WARM_KELVIN, COOL_KELVIN) - WARM_KELVIN;
    *cool = (u8)round((double)total * above_warm / KELVIN_RANGE);
    *warm = (u8)(total - *cool);
}

bool duty_to_white(u8 cool, u8 warm, u8 *brightness, u16 *kelvin) {
    int total = cool + warm;
    if (!total) {
        *brightness = 0;
        *kelvin = DEFAULT_KELVIN;
        return false;
    }
    double percent = round(total * 100.0 / (MAX_POWER * 255.0));
    *brightness = (u8)CLAMP(percent, 1.0, 100.0);
    *kelvin = (u16)round(WARM_KELVIN + (double)cool / total * KELVIN_RANGE);
    return true;
}

// ---- setting the lights

enum { REPORT_ID = 0xEC };
typedef enum { LIGHT_RGB = 0x00, LIGHT_FRONT = 0x01 } Light;

// The levels are red, green and blue, or cool and warm for the front light. What the other bytes
// mean is not known.
static bool send_light(Hid *h, Light light, Effect effect, const u8 levels[3], Err *err) {
    enum { SET_LIGHT = 0x35 };
    u8 report[LIGHTBAR_REPORT_LEN] = {REPORT_ID,  SET_LIGHT,       (u8)light, [5] = (u8)effect,
                                      [8] = 0x01, [9] = levels[0], levels[1], levels[2]};
    return hid_write(h, report, sizeof report, err);
}

bool lightbar_set_white(Hid *h, u8 brightness, u16 kelvin, Err *err) {
    u8 cool, warm;
    white_duty(brightness, kelvin, &cool, &warm);
    return send_light(h, LIGHT_FRONT, EFFECT_STATIC, (u8[]){cool, warm, 0}, err);
}
bool lightbar_set_rgb(Hid *h, Effect effect, u8 r, u8 g, u8 b, Err *err) {
    return send_light(h, LIGHT_RGB, effect, (u8[]){r, g, b}, err);
}
bool lightbar_front_off(Hid *h, Err *err) {
    return send_light(h, LIGHT_FRONT, EFFECT_STATIC, (u8[]){0, 0, 0}, err);
}
bool lightbar_rgb_off(Hid *h, Err *err) {
    return send_light(h, LIGHT_RGB, EFFECT_STATIC, (u8[]){0, 0, 0}, err);
}
bool lightbar_off(Hid *h, Err *err) {
    return lightbar_front_off(h, err) && lightbar_rgb_off(h, err);
}

static bool apply_front(Hid *h, const LightbarZones *z, Err *err) {
    if (!z->front_on || !z->brightness) return lightbar_front_off(h, err);
    return lightbar_set_white(h, z->brightness, z->kelvin, err);
}
static bool apply_rgb(Hid *h, const LightbarZones *z, Err *err) {
    if (!z->rgb_on) return lightbar_rgb_off(h, err);
    return lightbar_set_rgb(h, z->effect, z->r, z->g, z->b, err);
}
bool lightbar_apply(Hid *h, const LightbarZones *zones, Err *err) {
    return apply_front(h, zones, err) && apply_rgb(h, zones, err);
}

// ---- reading the device

size_t lightbar_find(Hid out[LIGHTBAR_MAX]) {
    static const HidFilter FILTER = {
        .vid = LIGHTBAR_VID, .pid = LIGHTBAR_PID, .min_output_len = LIGHTBAR_REPORT_LEN};
    return hid_find(&FILTER, out, LIGHTBAR_MAX);
}

typedef enum {
    ASK_FIRMWARE = 0x02,
    ASK_MODEL = 0x08,
    ASK_COLORS = 0x31,
    ASK_EFFECT = 0x32,
    ASK_OVERPOWER = 0x42,
} Question;
// Where things stand in an answer.
enum { ANSWER_AT = 2, EFFECT_AT = 6, LEVELS_AT = 10 };

// The device answers after it has seen the question twice, the second time with the top bit set.
static bool ask(Hid *h, Question question, u8 part, u8 answer[LIGHTBAR_REPORT_LEN]) {
    enum { SECOND_TIME = 0x80, ANSWER_TIMEOUT_MS = 500 };
    u8 report[LIGHTBAR_REPORT_LEN] = {REPORT_ID, (u8)question, part};
    hid_flush(h);
    if (!hid_set_output(h, report, sizeof report, NULL)) return false;
    report[1] |= SECOND_TIME;
    return hid_set_output(h, report, sizeof report, NULL)
           && hid_read_exact(h, answer, LIGHTBAR_REPORT_LEN, ANSWER_TIMEOUT_MS, NULL);
}

static const char *read_text_answer(Hid *h, Arena *a, Question question) {
    u8 answer[LIGHTBAR_REPORT_LEN];
    if (!ask(h, question, 0, answer)) return NULL;
    const char *text = str_trim(a, utf8_clean(a, answer + ANSWER_AT, sizeof answer - ANSWER_AT));
    return *text ? text : NULL;
}
static bool read_overpower(Hid *h) {
    u8 answer[LIGHTBAR_REPORT_LEN];
    return ask(h, ASK_OVERPOWER, 1, answer) && answer[ANSWER_AT];
}

// A light that is off does not tell its brightness; the default stays for when it goes on again.
static void read_front(Hid *h, LightbarZones *z) {
    u8 answer[LIGHTBAR_REPORT_LEN], brightness;
    u16 kelvin;
    if (!ask(h, ASK_COLORS, LIGHT_FRONT, answer)) return;
    z->front_on = duty_to_white(answer[LEVELS_AT], answer[LEVELS_AT + 1], &brightness, &kelvin);
    if (!z->front_on) return;
    z->brightness = brightness;
    z->kelvin = kelvin;
}
static void read_effect(Hid *h, LightbarZones *z) {
    u8 answer[LIGHTBAR_REPORT_LEN];
    if (!ask(h, ASK_EFFECT, 0, answer)) return;
    u8 id = answer[EFFECT_AT];
    z->rgb_on = id != 0;
    if (id >= EFFECT_STATIC && id <= EFFECT_RAINBOW) z->effect = (Effect)id;
}
static void read_color(Hid *h, LightbarZones *z) {
    u8 answer[LIGHTBAR_REPORT_LEN];
    if (!ask(h, ASK_COLORS, LIGHT_RGB, answer)) return;
    const u8 *levels = answer + LEVELS_AT;
    if (!levels[0] && !levels[1] && !levels[2]) return;
    z->r = levels[0];
    z->g = levels[1];
    z->b = levels[2];
}

void lightbar_state(Hid *h, Arena *a, LightbarState *out) {
    *out = (LightbarState){
        .path = str_dup(a, h->path),
        .serial = *h->serial ? str_dup(a, h->serial) : NULL,
        .zones = lightbar_default_zones(),
    };
    out->model = read_text_answer(h, a, ASK_MODEL);
    out->firmware = read_text_answer(h, a, ASK_FIRMWARE);
    out->overpower = read_overpower(h);
    read_front(h, &out->zones);
    read_effect(h, &out->zones);
    read_color(h, &out->zones);
}

// ---- words and JSON

// In the order of Effect, which starts at EFFECT_STATIC.
static const char *const EFFECT_NAMES[] = {"Static", "Breath", "Strobe", "Cycle", "Rainbow"};

const char *effect_name(Effect effect) {
    return EFFECT_NAMES[effect - EFFECT_STATIC];
}

bool effect_parse(const char *word, Effect *out) {
    static const struct {
        const char *word;
        Effect effect;
    } WORDS[] = {
        {"static", EFFECT_STATIC},     {"breath", EFFECT_BREATH},   {"breathing", EFFECT_BREATH},
        {"strobe", EFFECT_STROBE},     {"strobing", EFFECT_STROBE}, {"cycle", EFFECT_CYCLE},
        {"color-cycle", EFFECT_CYCLE}, {"rainbow", EFFECT_RAINBOW},
    };
    for (size_t i = 0; i < COUNT(WORDS); i++) {
        if (!str_is(word, WORDS[i].word)) continue;
        *out = WORDS[i].effect;
        return true;
    }
    return false;
}

void zones_to_json(Arena *a, Json *object, const LightbarZones *z) {
    json_set(object, "front_on", json_new_bool(a, z->front_on));
    json_set(object, "brightness", json_new_int(a, z->brightness));
    json_set(object, "kelvin", json_new_int(a, z->kelvin));
    json_set(object, "rgb_on", json_new_bool(a, z->rgb_on));
    json_set(object, "effect", json_new_str(a, effect_name(z->effect)));
    json_set(object, "r", json_new_int(a, z->r));
    json_set(object, "g", json_new_int(a, z->g));
    json_set(object, "b", json_new_int(a, z->b));
}

LightbarZones zones_from_fields(Fields *f) {
    int effect = field_choice(f, "effect", EFFECT_NAMES, COUNT(EFFECT_NAMES));
    return (LightbarZones){
        .front_on = field_bool(f, "front_on"),
        .brightness = (u8)field_int(f, "brightness", 0, UINT8_MAX),
        .kelvin = (u16)field_int(f, "kelvin", 0, UINT16_MAX),
        .rgb_on = field_bool(f, "rgb_on"),
        .effect = (Effect)(EFFECT_STATIC + effect),
        .r = (u8)field_int(f, "r", 0, UINT8_MAX),
        .g = (u8)field_int(f, "g", 0, UINT8_MAX),
        .b = (u8)field_int(f, "b", 0, UINT8_MAX),
    };
}

Json *lightbar_state_json(Arena *a, const LightbarState *s) {
    Json *j = json_object(a);
    json_set(j, "path", json_new_str(a, s->path));
    json_set(j, "serial", json_new_str(a, s->serial));
    json_set(j, "model", json_new_str(a, s->model));
    json_set(j, "firmware", json_new_str(a, s->firmware));
    json_set(j, "overpower", json_new_bool(a, s->overpower));
    zones_to_json(a, j, &s->zones);
    return j;
}
