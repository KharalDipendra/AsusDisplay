#include "clock.h"
#include <windows.h>

u64 now_us(void) {
    LARGE_INTEGER per_second, ticks;
    QueryPerformanceFrequency(&per_second);
    QueryPerformanceCounter(&ticks);
    // Whole seconds and the rest apart, so that the multiplication cannot overflow.
    u64 seconds = (u64)(ticks.QuadPart / per_second.QuadPart);
    u64 rest = (u64)(ticks.QuadPart % per_second.QuadPart);
    return seconds * 1000000 + rest * 1000000 / (u64)per_second.QuadPart;
}

void sleep_ms(u32 ms) {
    Sleep(ms);
}

LocalTime local_time(void) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return (LocalTime){
        .year = t.wYear,
        .month = t.wMonth,
        .day = t.wDay,
        .hour = t.wHour,
        .minute = t.wMinute,
        .second = t.wSecond,
        .weekday = t.wDayOfWeek,
    };
}
