#include "dial.h"
#include "base/clock.h"
#include "base/text.h"
#include "base/utf8.h"
#include <stdio.h>
#include <string.h>

// ---- modes

static const struct {
    const char *name, *label;
} MODES[] = {
    [DIAL_MICROSOFT] = {"MicrosoftRadial", "Microsoft Radial"},
    [DIAL_ASUS] = {"AsusRadial", "ASUS Radial"},
    [DIAL_OSD] = {"CaliContrO", "Monitor OSD (CaliContrO)"},
    [DIAL_CALIBRATION] = {"Calibration", "Calibration"},
};
const char *dial_mode_name(DialMode mode) {
    return MODES[mode].name;
}
const char *dial_mode_label(DialMode mode) {
    return MODES[mode].label;
}

bool dial_mode_parse(const char *word, DialMode *out) {
    static const struct {
        const char *word;
        DialMode mode;
    } WORDS[] = {
        {"ms", DIAL_MICROSOFT},
        {"microsoft", DIAL_MICROSOFT},
        {"microsoft-radial", DIAL_MICROSOFT},
        {"asus", DIAL_ASUS},
        {"asus-radial", DIAL_ASUS},
        {"osd", DIAL_OSD},
        {"calicontrol", DIAL_OSD},
        {"calicontro", DIAL_OSD},
        {"cal", DIAL_CALIBRATION},
        {"calibration", DIAL_CALIBRATION},
    };
    for (size_t i = 0; i < COUNT(WORDS); i++) {
        if (!str_is(word, WORDS[i].word)) continue;
        *out = WORDS[i].mode;
        return true;
    }
    return false;
}

// ---- settings

// A feature report: its number, SET or GET, the setting, and from VALUE_AT on the value.
enum { FEATURE_REPORT = 0x0A, FEATURE_LEN = 32, VALUE_AT = 3 };
enum { SET = 0xC0, GET = 0xC1 };
typedef enum { UUID = 0x01, FIRMWARE = 0x02, MODE = 0x03, VIBRATION = 0x05 } Setting;

// The dial needs this long to have its answer ready; through the Windows driver it takes longer.
#ifdef _WIN32
enum { ANSWER_DELAY_MS = 100 };
#else
enum { ANSWER_DELAY_MS = 50 };
#endif

static bool set_setting(Hid *h, Setting setting, u8 value, Err *err) {
    u8 report[FEATURE_LEN] = {FEATURE_REPORT, SET, (u8)setting, value};
    return hid_set_feature(h, report, sizeof report, err);
}
bool dial_set_mode(Hid *h, DialMode mode, Err *err) {
    return set_setting(h, MODE, (u8)mode, err);
}
bool dial_set_vibration(Hid *h, bool on, Err *err) {
    return set_setting(h, VIBRATION, on, err);
}

static bool get_setting(Hid *h, Setting setting, u8 answer[FEATURE_LEN], Err *err) {
    u8 question[FEATURE_LEN] = {FEATURE_REPORT, GET, (u8)setting};
    if (!hid_set_feature(h, question, sizeof question, err)) return false;
    sleep_ms(ANSWER_DELAY_MS);
    memset(answer, 0, FEATURE_LEN);
    answer[0] = FEATURE_REPORT;
    return hid_get_feature(h, answer, FEATURE_LEN, err);
}

static void read_firmware(Hid *h, DialInfo *out) {
    enum { TEXT_LEN = 13 };
    u8 answer[FEATURE_LEN];
    if (!get_setting(h, FIRMWARE, answer, NULL)) return;
    const u8 *text = answer + VALUE_AT, *end = text + TEXT_LEN;
    while (text < end && !*text)
        text++;
    Arena t = {0};
    const char *clean = str_trim(&t, utf8_clean(&t, text, (size_t)(end - text)));
    copy_text(out->firmware, sizeof out->firmware, clean);
    out->has_firmware = *out->firmware != 0;
    arena_release(&t);
}
static void read_uuid(Hid *h, DialInfo *out) {
    enum { UUID_LEN = 8 };
    u8 answer[FEATURE_LEN];
    if (!get_setting(h, UUID, answer, NULL)) return;
    out->has_uuid = true;
    for (size_t i = 0; i < UUID_LEN; i++)
        snprintf(out->uuid + i * 2, 3, "%02X", answer[VALUE_AT + i]);
}

bool dial_info(Hid *h, DialInfo *out, Err *err) {
    u8 answer[FEATURE_LEN];
    *out = (DialInfo){.mode = DIAL_OSD};
    if (!get_setting(h, MODE, answer, err)) return false;
    u8 mode = answer[VALUE_AT];
    if (mode >= DIAL_MICROSOFT && mode <= DIAL_CALIBRATION) out->mode = (DialMode)mode;
    // The dial works without these, so a failure only leaves them unknown.
    if (get_setting(h, VIBRATION, answer, NULL)) out->vibration = answer[VALUE_AT] != 0;
    read_firmware(h, out);
    read_uuid(h, out);
    return true;
}

Json *dial_info_json(Arena *a, const Hid *h, const DialInfo *info) {
    Json *j = json_object(a);
    json_set(j, "path", json_new_str(a, h->path));
    json_set(j, "firmware", json_new_str(a, info->has_firmware ? info->firmware : NULL));
    json_set(j, "uuid", json_new_str(a, info->has_uuid ? info->uuid : NULL));
    json_set(j, "mode", json_new_str(a, dial_mode_name(info->mode)));
    json_set(j, "vibration", json_new_bool(a, info->vibration));
    return j;
}

// ---- finding dials

// The dial has several USB interfaces, and only one of them takes settings.
static size_t keep_those_that_answer(Hid *list, size_t count) {
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        u8 answer[FEATURE_LEN];
        if (get_setting(&list[i], MODE, answer, NULL))
            list[kept++] = list[i];
        else
            hid_close(&list[i]);
    }
    return kept;
}

size_t dial_find(Hid *out, size_t max) {
    static const HidFilter FILTER = {
        .vid = 0x0B05,
        .pid = 0x1CE0,
        .usages = {{0xFFC0, 0x0E}, {0xFF00, 0x01}},
        .usage_count = 2,
        .min_feature_len = FEATURE_LEN,
    };
    size_t found = hid_find(&FILTER, out, max);
    return HID_CHECKS_USAGES ? found : keep_those_that_answer(out, found);
}

bool dial_open(Hid *out) {
    Hid dials[8];
    size_t found = dial_find(dials, COUNT(dials));
    for (size_t i = 1; i < found; i++)
        hid_close(&dials[i]);
    if (found) *out = dials[0];
    return found;
}

// ---- input

typedef struct {
    u8 bit;
    DialAction action;
} Button;

typedef struct {
    DialAction *at;
    size_t count;
} Actions;

static void add_pressed(Actions *out, const Button *buttons, size_t count, u8 bits) {
    for (size_t i = 0; i < count; i++)
        if (bits & buttons[i].bit) out->at[out->count++] = buttons[i].action;
}

// Input: the buttons around the middle, how far the ring was turned (2 bytes, signed) and the keys.
size_t dial_parse_report(const u8 *report, size_t len, DialAction actions[DIAL_MAX_ACTIONS]) {
    static const Button CENTER[] = {{0x01, DIAL_ENTER},
                                    {0x02, DIAL_UP},
                                    {0x04, DIAL_RIGHT},
                                    {0x08, DIAL_DOWN},
                                    {0x10, DIAL_LEFT}};
    static const Button KEYS[] = {
        {0x02, DIAL_INPUT}, {0x04, DIAL_SHORTCUT_2}, {0x08, DIAL_SHORTCUT_1}, {0x10, DIAL_CLOSE}};
    enum { INPUT_REPORT = 0x0B, INPUT_LEN = 4 };
    // Some systems leave out the report number.
    if (len > INPUT_LEN && report[0] == INPUT_REPORT) {
        report++;
        len--;
    }
    if (len < INPUT_LEN) return 0;
    Actions found = {.at = actions};
    i16 turned = (i16)(report[1] | report[2] << 8);
    add_pressed(&found, CENTER, COUNT(CENTER), report[0]);
    if (turned) actions[found.count++] = turned > 0 ? DIAL_RIGHT : DIAL_LEFT;
    add_pressed(&found, KEYS, COUNT(KEYS), report[3]);
    return found.count;
}
