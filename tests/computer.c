// The settings of the operating system, and the profiles on this computer.
#include "desk_stand_in.h"
#include "saved/profiles.h"
#include "service/computer.h"
#include "service/profiles.h"

// ---- the operating system

static bool is_broken;

OsDisplay *os_displays(Arena *a, size_t *count) {
    *count = 2;
    return NEW_ARRAY(a, OsDisplay, 2);
}
char *os_monitor_under_cursor(Arena *a) {
    (void)a;
    return NULL;
}
bool os_set_hdr(const char *id, bool on, Err *err) {
    note("hdr %s %d", id, on);
    return !is_broken || fail(err, "no HDR on %s", id);
}
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err) {
    (void)connector;
    note("rotate %s %u", id, degrees);
    return !is_broken || fail(err, "it is bolted down");
}
OsThemes os_themes(void) {
    return (OsThemes){0};
}
bool os_set_system_theme(bool light, Err *err) {
    (void)err;
    note("system %d", light);
    return true;
}
bool os_set_app_theme(bool light, Err *err) {
    note("apps %d", light);
    return !is_broken || fail(err, "no theme");
}
bool os_taskbar_autohide(bool *on, Err *err) {
    *on = false;
    return fail(err, "no taskbar");
}
bool os_set_taskbar_autohide(bool on, Err *err) {
    note("taskbar %d", on);
    return fail(err, "no taskbar");
}
InstalledApp *installed_apps(Arena *a, size_t *count) {
    *count = 1;
    return NEW(a, InstalledApp);
}
RunningApps running_apps(Arena *a) {
    return (RunningApps){.processes.arena = a};
}

// ---- the desk

static Arena arena;
#define EXPECT(want) CHECK_TEXT(take_notes(&arena), want)

static void request(Request r) {
    CHECK(computer_request(&desk, &r) || profiles_request(&desk, &r));
}

static void test_system(void) {
    request((Request){.kind = REQUEST_READ_COMPUTER, .monitor = NO_MONITOR});
    EXPECT("computer 2; ");
    request((Request){.kind = REQUEST_HDR, .hdr.on = true});
    EXPECT("hdr a 1; computer 2; read 0; ");
    seats[0].is_read = false; // its turn comes anyway
    request((Request){.kind = REQUEST_HDR});
    EXPECT("hdr a 0; computer 2; ");
    seats[0].is_read = true;
    request((Request){.kind = REQUEST_ROTATE, .rotate.degrees = 90});
    EXPECT("rotate a 90; computer 2; ");
    request((Request){.kind = REQUEST_THEME, .theme.system_light = true});
    EXPECT("system 1; apps 0; computer 2; ");
    request((Request){.kind = REQUEST_TASKBAR, .taskbar.on = true});
    EXPECT("taskbar 1; error no taskbar; ");
    is_broken = true;
    request((Request){.kind = REQUEST_HDR, .hdr.on = true});
    EXPECT("hdr a 1; error no HDR on a; ");
    request((Request){.kind = REQUEST_ROTATE});
    EXPECT("rotate a 0; error it is bolted down; ");
    request((Request){.kind = REQUEST_THEME});
    EXPECT("system 0; apps 0; error no theme; ");
    is_broken = false;
    request((Request){.kind = REQUEST_HDR, .monitor = 5});
    request((Request){.kind = REQUEST_ROTATE, .monitor = NO_MONITOR});
    request((Request){.kind = REQUEST_CALIBRATE, .monitor = 5});
    EXPECT("");
    request((Request){.kind = REQUEST_LIST_PROGRAMS});
    EXPECT("programs 1; ");
    static const Request APPLY = {.kind = REQUEST_APPLY_PROFILE};
    CHECK(!computer_request(&desk, &APPLY) && !profiles_request(&desk, &APPLY));
}

static void test_color_profiles(const char *home) {
    const char *file = path_join(&arena, home, "missing.icc");
    request((Request){.kind = REQUEST_INSTALL_COLOR_PROFILE, .install_color_profile.path = file});
    CHECK(str_starts(take_notes(&arena), "error ICC install failed: "));
}

static void test_profiles(const char *home) {
    const char *file = path_join(&arena, home, "exported.json");
    Request save = {.kind = REQUEST_SAVE_PROFILE, .profile.name = "Day"};
    wires[0].values[VCP_BRIGHTNESS].current = 42;
    request(save);
    EXPECT("profiles 1; message Saved profile \"Day\"; ");
    // The monitor's own buttons change it too, so it is read anew each time.
    wires[0].values[VCP_BRIGHTNESS].current = 43;
    request(save);
    take_notes(&arena);
    Profile day;
    CHECK(profile_load(&arena, "Day", &day, NULL) && day.values.value[VCP_BRIGHTNESS] == 43);
    wires[0].is_silent = true;
    request(save);
    CHECK(str_starts(take_notes(&arena), "error Couldn't save profile: "));
    wires[0].is_silent = false;
    save.monitor = 5;
    request(save);
    EXPECT("");

    Request export = {.kind = REQUEST_EXPORT_PROFILE,
                      .export_profile = {.name = "Day", .path = file}};
    request(export);
    CHECK_TEXT(take_notes(&arena), str_fmt(&arena, "message Exported \"Day\" to %s; ", file));
    CHECK(path_exists(file));
    request((Request){.kind = REQUEST_DELETE_PROFILE, .profile.name = "Day"});
    EXPECT("profiles 0; ");
    request((Request){.kind = REQUEST_IMPORT_PROFILE, .import_profile.path = file});
    EXPECT("profiles 1; message Imported profile \"Day\"; ");
    export.export_profile.for_displaywidget = true;
    request(export);
    CHECK_TEXT(take_notes(&arena), str_fmt(&arena, "message Exported \"Day\" to %s; ", file));
    request((Request){.kind = REQUEST_DELETE_PROFILE, .profile.name = "Day"});
    take_notes(&arena);
    request((Request){.kind = REQUEST_RESTORE_PROFILE, .restore_profile = &day});
    EXPECT("profiles 1; ");

    request((Request){.kind = REQUEST_DELETE_PROFILE, .profile.name = "Night"});
    CHECK(str_starts(take_notes(&arena), "error Couldn't delete profile: "));
    export.export_profile.name = "Night";
    request(export);
    CHECK(str_starts(take_notes(&arena), "error Export failed: "));
    file = path_join(&arena, home, "missing.json");
    request((Request){.kind = REQUEST_IMPORT_PROFILE, .import_profile.path = file});
    CHECK(str_starts(take_notes(&arena), "error Import failed: "));
}

int main(void) {
    const char *home = use_private_home(&arena);
    open_desk();
    add_monitor("a", "XG27ACDMS", "(model(XG27ACDMS)vcp(10 12 EF))",
                "10=50/100 12=70/100 EF=177/535");
    test_system();
    test_color_profiles(home);
    test_profiles(home);
    clear_desk();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
