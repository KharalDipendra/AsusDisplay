// Finding out how long nobody has touched the computer, when nothing answers at first.
#include "base/clock.h"
#include "check.h"
#include "system/idle.h"
#include <sys/stat.h>
#include <unistd.h>

// ---- the clock

static u64 now = 1000000;

u64 now_us(void) {
    return now;
}
void sleep_ms(u32 ms) {
    enum { LONGEST_REAL_MS = 10 };
    now += ms * 1000ull;
    // The other program that is run needs real time to end.
    if (ms <= LONGEST_REAL_MS) usleep(ms * 1000);
}
LocalTime local_time(void) {
    return (LocalTime){0};
}

// ---- the test

static void install_xprintidle(Arena *a, const char *folder) {
    const char *path = path_join(a, folder, "xprintidle");
    CHECK(write_text(path, "#!/bin/sh\necho 1234\n", NULL) && chmod(path, 0755) == 0);
}

int main(void) {
    Arena a = {0};
    const char *home = use_private_home(&a);
    set_variable("PATH", home);
    set_variable("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nowhere");
    set_variable("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nowhere");
    IdleWatch *watch = idle_watch_start(&a);
    u64 idle_ms = 0;
    CHECK(!idle_time_ms(watch, &idle_ms));
    install_xprintidle(&a, home);
    // Looking for it costs something, so that is not done every time.
    sleep_ms(2000);
    CHECK(!idle_time_ms(watch, &idle_ms));
    sleep_ms(60000);
    CHECK(idle_time_ms(watch, &idle_ms) && idle_ms == 1234);
    idle_watch_stop(watch);
    remove_folder(&a, home);
    arena_release(&a);
    return failures != 0;
}
