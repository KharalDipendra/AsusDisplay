// The ASUS Dial on ProArt monitors (0b05:1ce0): what turning and pressing it does.
#pragma once
#include "../base/json.h"
#include "../transport/hid.h"
#include "monitor.h"

typedef enum { DIAL_MICROSOFT = 1, DIAL_ASUS, DIAL_OSD, DIAL_CALIBRATION } DialMode;
typedef struct { DialMode mode; bool vibration, has_firmware, has_uuid; char firmware[40], uuid[24]; } DialInfo;

// What an input report asks for, as the number the monitor's on-screen menu understands (VCP_OSD_OPERATE).
// Turning the ring is right or left.
enum {
    DIAL_CLOSE = 0, DIAL_UP = 2, DIAL_DOWN = 3, DIAL_RIGHT = 4, DIAL_LEFT = 5, DIAL_ENTER = 6, DIAL_INPUT = 8,
    DIAL_SHORTCUT_1 = 10, DIAL_SHORTCUT_2 = 11,
};
enum { DIAL_MAX_ACTIONS = 10 };
size_t dial_parse_report(const u8 *report, size_t len, u8 actions[DIAL_MAX_ACTIONS]);

bool dial_mode_parse(const char *s, DialMode *out);
const char *dial_mode_label(DialMode m);          // "ASUS Radial"
const char *dial_mode_name(DialMode m);           // "AsusRadial", as in JSON
size_t dial_find(Hid *out, size_t max);           // every dial that answers
bool dial_open(Hid *out);                         // the first one found
bool dial_info(Hid *h, DialInfo *out, Err *err);
Json *dial_info_json(Arena *a, const Hid *h, const DialInfo *info);
bool dial_set_mode(Hid *h, DialMode m, Err *err);
bool dial_set_vibration(Hid *h, bool on, Err *err);
// The next action, or -1 if there is none within the time; `err` is written only when reading fails. One report can hold several
// actions: the others are kept for the next calls, so read until -1. Only for the dial opened last, and from one thread.
int dial_read_action(Hid *h, u32 timeout_ms, Err *err);
bool dial_claim(Monitor *m);                      // hands the dial of this monitor to the computer
