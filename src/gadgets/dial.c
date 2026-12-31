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
const char *dial_mode_name(DialMode m) {
    return MODES[m].name;
}
const char *dial_mode_label(DialMode m) {
    return MODES[m].label;
}

bool dial_mode_parse(const char *s, DialMode *out) {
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
    for (size_t i = 0; i < COUNT(WORDS); i++)
        if (str_is(s, WORDS[i].word)) return *out = WORDS[i].mode, true;
    return false;
}

// ---- feature reports

enum { FEATURE_REPORT = 0x0A, FEATURE_LEN = 32, FEATURE_DATA = 3, SET = 0xC0, GET = 0xC1 };
enum { UUID = 0x01, FIRMWARE = 0x02, MODE = 0x03, VIBRATION = 0x05 };
#ifdef _WIN32
enum { ANSWER_DELAY_MS = 100 }; // how long the dial needs to have its answer ready
#else
enum { ANSWER_DELAY_MS = 50 };
#endif

static bool set_setting(Hid *h, u8 setting, u8 value, Err *err) {
    u8 report[FEATURE_LEN] = {FEATURE_REPORT, SET, setting, value};
    return hid_set_feature(h, report, sizeof report, err);
}
bool dial_set_mode(Hid *h, DialMode m, Err *err) {
    return set_setting(h, MODE, (u8)m, err);
}
bool dial_set_vibration(Hid *h, bool on, Err *err) {
    return set_setting(h, VIBRATION, on, err);
}

static bool get_setting(Hid *h, u8 setting, u8 answer[FEATURE_LEN], Err *err) {
    u8 report[FEATURE_LEN] = {FEATURE_REPORT, GET, setting};
    if (!hid_set_feature(h, report, sizeof report, err)) return false;
    sleep_ms(ANSWER_DELAY_MS);
    memset(answer, 0, FEATURE_LEN);
    answer[0] = FEATURE_REPORT;
    return hid_get_feature(h, answer, FEATURE_LEN, err);
}

static void read_firmware_text(const u8 answer[FEATURE_LEN], DialInfo *out) {
    enum { TEXT_LEN = 13 };
    const u8 *text = answer + FEATURE_DATA;
    size_t len = TEXT_LEN;
    while (len && !*text) {
        text++;
        len--;
    }
    Arena t = {0};
    copy_text(out->firmware, sizeof out->firmware, str_trim(&t, utf8_clean(&t, text, len)));
    out->has_firmware = *out->firmware != 0;
    arena_release(&t);
}

bool dial_info(Hid *h, DialInfo *out, Err *err) {
    u8 answer[FEATURE_LEN];
    *out = (DialInfo){.mode = DIAL_OSD};
    if (!get_setting(h, MODE, answer, err)) return false;
    u8 mode = answer[FEATURE_DATA];
    if (mode >= DIAL_MICROSOFT && mode <= DIAL_CALIBRATION) out->mode = (DialMode)mode;
    if (get_setting(h, VIBRATION, answer, NULL)) out->vibration = answer[FEATURE_DATA] != 0;
    if (get_setting(h, FIRMWARE, answer, NULL)) read_firmware_text(answer, out);
    if (get_setting(h, UUID, answer, NULL)) {
        out->has_uuid = true;
        for (size_t i = 0; i < 8; i++)
            snprintf(out->uuid + i * 2, 3, "%02X", answer[FEATURE_DATA + i]);
    }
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

size_t dial_find(Hid *out, size_t max) {
    static const HidFilter FILTER = {
        .vid = 0x0B05,
        .pid = 0x1CE0,
        .usages = {{0xFFC0, 0x0E}, {0xFF00, 0x01}},
        .usage_count = 2,
        .min_feature_len = FEATURE_LEN,
    };
    size_t found = hid_find(&FILTER, out, max);
#ifdef __linux__
    // hidraw lists one node per USB interface and does not tell their usages: the dial is the one
    // that answers.
    size_t dials = 0;
    for (size_t i = 0; i < found; i++) {
        u8 answer[FEATURE_LEN];
        if (get_setting(&out[i], MODE, answer, NULL))
            out[dials++] = out[i];
        else
            hid_close(&out[i]);
    }
    found = dials;
#endif
    return found;
}

// ---- input

static struct {
    u8 at[DIAL_MAX_ACTIONS];
    size_t next, count;
} g_waiting; // the rest of the last report

bool dial_open(Hid *out) {
    Hid dials[8];
    size_t found = dial_find(dials, COUNT(dials));
    for (size_t i = 1; i < found; i++)
        hid_close(&dials[i]);
    if (!found) return false;
    *out = dials[0];
    g_waiting.next = g_waiting.count = 0;
    return true;
}

typedef struct {
    u8 bit, action;
} ButtonBit;

static size_t add_pressed(const ButtonBit *map, size_t n, u8 bits, u8 *actions, size_t count) {
    for (size_t i = 0; i < n; i++)
        if (bits & map[i].bit) actions[count++] = map[i].action;
    return count;
}

size_t dial_parse_report(const u8 *report, size_t len, u8 actions[DIAL_MAX_ACTIONS]) {
    static const ButtonBit CENTER[] = {{0x01, DIAL_ENTER},
                                       {0x02, DIAL_UP},
                                       {0x04, DIAL_RIGHT},
                                       {0x08, DIAL_DOWN},
                                       {0x10, DIAL_LEFT}};
    static const ButtonBit KEYS[] = {
        {0x02, DIAL_INPUT}, {0x04, DIAL_SHORTCUT_2}, {0x08, DIAL_SHORTCUT_1}, {0x10, DIAL_CLOSE}};
    enum { INPUT_REPORT = 0x0B };
    if (len >= 5 && report[0] == INPUT_REPORT) {
        report++;
        len--;
    } // some systems leave out the report number
    if (len < 4) return 0;
    size_t count = add_pressed(CENTER, COUNT(CENTER), report[0], actions, 0);
    i16 turned = (i16)(report[1] | report[2] << 8);
    if (turned) actions[count++] = turned > 0 ? DIAL_RIGHT : DIAL_LEFT;
    return add_pressed(KEYS, COUNT(KEYS), report[3], actions, count);
}

int dial_read_action(Hid *h, u32 timeout_ms, Err *err) {
    if (g_waiting.next == g_waiting.count) {
        u8 report[32];
        Err problem; // hid_read also calls a timeout an error; here that only means nothing was
                     // turned or pressed
        int n = hid_read(h, report, sizeof report, timeout_ms, &problem);
        if (n < 0) fail(err, "%s", problem.msg);
        g_waiting.next = 0;
        g_waiting.count = n > 0 ? dial_parse_report(report, (size_t)n, g_waiting.at) : 0;
    }
    return g_waiting.next < g_waiting.count ? g_waiting.at[g_waiting.next++] : -1;
}

// ---- monitor side

bool dial_claim(Monitor *m) {
    enum { DIAL_OWNER = 0x0F, COMPUTER = 0x0101 };
    Vcp owner;
    if (!monitor_get(m, DIAL_OWNER, &owner, NULL)) return false;
    bool can_change = owner.max == COMPUTER, ours = (owner.current & 0xFF) == 1;
    if (!can_change || ours) return true;
    if (!monitor_set(m, DIAL_OWNER, COMPUTER, NULL)) return false;
    sleep_ms(100);
    return true;
}
