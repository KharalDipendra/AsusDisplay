// The ProArt dial. What is changed shows when the service has asked the dial again.
#pragma once
#include "service/channel.h"

typedef struct {
    // Until the service has looked for it.
    bool is_known;
    // NULL when there is none.
    DialInfo *info;
    Arena arena;
} DialView;

void dial_take(DialView *v, Event *e);
void dial_release(DialView *v);

void dial_find_again(void);
void dial_choose_mode(DialMode mode);
void dial_choose_vibration(bool on);
