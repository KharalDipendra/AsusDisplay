// What time it is, how much time has passed, and waiting.
#pragma once
#include "types.h"

// Time since some moment in the past. Goes on evenly when somebody sets the computer's clock.
u64 now_us(void);
static inline u64 now_ms(void) {
    return now_us() / 1000;
}

void sleep_ms(u32 ms);

// What the clock on the wall says. Weekday 0 is Sunday.
typedef struct {
    int year, month, day;
    int hour, minute, second;
    int weekday;
} LocalTime;
LocalTime local_time(void);
