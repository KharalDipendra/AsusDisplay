// The programs on this computer: their names, their entries in the menu, and those that run.
#include "check.h"
#include "system/desktop_entry.h"

static void test_names(Arena *a) {
    static const char *const NAMES[][2] = {
        {"/usr/bin/Cyberpunk2077", "cyberpunk2077"},
        {"Z:\\games\\Cyberpunk 2077\\bin\\Cyberpunk2077.exe", "cyberpunk2077.exe"},
        {"   ", NULL},
        {"///", NULL},
        {" mpv ", "mpv"},
    };
    for (size_t i = 0; i < COUNT(NAMES); i++)
        CHECK_TEXT(exe_basename(a, NAMES[i][0]), NAMES[i][1]);
}

static void test_menu_entries(Arena *a) {
    static const struct {
        const char *text, *name, *process;
    } ENTRIES[] = {
        {"[Desktop Entry]\nName=Blender\nExec=\"/usr/bin/blender\" %f\n", "Blender", "blender"},
        {"[Desktop Entry]\r\nName=Game\r\nExec=env A=1 B=2 \"/opt/my games/run\" %U\r\n", "Game",
         "run"},
        {"[Desktop Entry]\nName=Hidden\nNoDisplay=true\nExec=/bin/foo\n", NULL, NULL},
        {"[Desktop Entry]\nName=Nothing to run\n", NULL, NULL},
        {"[Desktop Entry]\nExec=nameless\n", NULL, NULL},
    };
    for (size_t i = 0; i < COUNT(ENTRIES); i++) {
        InstalledApp app = {0};
        CHECK(desktop_entry_parse(a, ENTRIES[i].text, &app) == (ENTRIES[i].name != NULL));
        if (!ENTRIES[i].name) continue;
        CHECK_TEXT(app.name, ENTRIES[i].name);
        CHECK_TEXT(app.process, ENTRIES[i].process);
    }
}

// Whatever is running, this test is.
static void test_running(Arena *a) {
    StrList running = running_apps(a).processes;
    CHECK(list_has(&running, exe_basename(a, exe_path(a))));
    size_t count;
    InstalledApp *apps = installed_apps(a, &count);
    for (size_t i = 1; i < count; i++)
        CHECK(str_cmpi(apps[i - 1].name, apps[i].name) <= 0);
}

int main(void) {
    Arena a = {0};
    test_names(&a);
    test_menu_entries(&a);
    test_running(&a);
    arena_release(&a);
    return failures != 0;
}
