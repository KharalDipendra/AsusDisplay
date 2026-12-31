// The ASUS Dial on ProArt monitors (0b05:1ce0): what turning and pressing it does.
#pragma once
#include "monitor.h"
#include "../transport/hid.h"

typedef enum { DIAL_MICROSOFT = 1, DIAL_ASUS, DIAL_OSD, DIAL_CALIBRATION } DialMode;
typedef struct { DialMode mode; bool vibration, has_firmware, has_uuid; char firmware[32], uuid[24]; } DialInfo;
typedef enum { DIAL_NONE, DIAL_LEFT, DIAL_RIGHT, DIAL_PRESS } DialTurn;

bool dial_mode_parse(const char *s, DialMode *out);
const char *dial_mode_label(DialMode m);
bool dial_open(Hid *out);                         // the first one found
bool dial_info(Hid *h, DialInfo *out, Err *err);
bool dial_set_mode(Hid *h, DialMode m, Err *err);
bool dial_set_vibration(Hid *h, bool on, Err *err);
int dial_read_action(Hid *h, u32 timeout_ms, Err *err);  // action number of the next event, -1 if none; see dial.c
bool dial_claim(Monitor *m);                      // hands the dial of this monitor to the computer
