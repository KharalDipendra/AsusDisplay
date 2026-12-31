#include "clock.h"
#include <errno.h>
#include <time.h>

u64 now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000;
}

void sleep_ms(u32 ms) {
    struct timespec left = {ms / 1000, (long)(ms % 1000) * 1000000};
    // A signal ends the sleep early and leaves the rest in `left`.
    while (nanosleep(&left, &left) && errno == EINTR) {
    }
}

LocalTime local_time(void) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    return (LocalTime){
        .year = t.tm_year + 1900,
        .month = t.tm_mon + 1,
        .day = t.tm_mday,
        .hour = t.tm_hour,
        .minute = t.tm_min,
        .second = t.tm_sec,
        .weekday = t.tm_wday,
    };
}
