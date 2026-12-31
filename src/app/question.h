// The question before a setting that interrupts the picture.
#pragma once
#include "service/channel.h"

typedef struct {
    bool is_shown;
    MonitorHandle monitor;
    SettingId id;
    u16 value;
    char title[160], body[320], button[96];
} Question;

Question question_about(MonitorHandle monitor, const Setting *s, u16 value);
