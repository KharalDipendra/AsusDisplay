// The ASUS Dial on ProArt monitors (USB 0b05:1ce0): its settings, and what turning and pressing it
// asks for.
#pragma once
#include "base/json.h"
#include "bus/hid.h"

// ---- finding it

// Opens every dial that answers.
size_t dial_find(Hid *out, size_t max);
// Opens the first one found.
bool dial_open(Hid *out);

// ---- settings

// Whom the dial talks to. The numbers are the device's own.
typedef enum { DIAL_MICROSOFT = 1, DIAL_ASUS, DIAL_OSD, DIAL_CALIBRATION } DialMode;
typedef struct {
    DialMode mode;
    bool vibration, has_firmware, has_uuid;
    char firmware[40], uuid[24];
} DialInfo;

bool dial_info(Hid *h, DialInfo *out, Err *err);
bool dial_set_mode(Hid *h, DialMode mode, Err *err);
bool dial_set_vibration(Hid *h, bool on, Err *err);

// A word a person may type, such as "asus-radial" or "ms".
bool dial_mode_parse(const char *word, DialMode *out);
const char *dial_mode_label(DialMode mode); // "ASUS Radial"
const char *dial_mode_name(DialMode mode);  // "AsusRadial", as in JSON
Json *dial_info_json(Arena *a, const Hid *h, const DialInfo *info);

// ---- input

// What the person wants. The numbers are those the monitor's on-screen menu understands
// (VCP_OSD_OPERATE), so an action can be sent on as it is. Turning the ring is right or left.
typedef enum {
    DIAL_CLOSE = 0,
    DIAL_UP = 2,
    DIAL_DOWN = 3,
    DIAL_RIGHT = 4,
    DIAL_LEFT = 5,
    DIAL_ENTER = 6,
    DIAL_INPUT = 8,
    DIAL_SHORTCUT_1 = 10,
    DIAL_SHORTCUT_2 = 11,
} DialAction;

// One input report can hold several actions. Returns how many; 0 for a report that is not input.
enum { DIAL_REPORT_LEN = 32, DIAL_MAX_ACTIONS = 10 };
size_t dial_parse_report(const u8 *report, size_t len, DialAction actions[DIAL_MAX_ACTIONS]);
