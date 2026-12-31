#include "theme.h"
#include "base/process.h"
#include <string.h>

// ---- light and dark

OsThemes os_themes(void) {
    Arena t = {0};
    const char *scheme = run_command(
        &t,
        (const char *[]){"gsettings", "get", "org.gnome.desktop.interface", "color-scheme", NULL});
    bool light = !scheme || !strstr(scheme, "prefer-dark");
    arena_release(&t);
    return (OsThemes){.system_light = light, .app_light = light};
}

static bool set_theme(Arena *a, bool light) {
    const char *gnome = light ? "default" : "prefer-dark";
    const char *kde = light ? "org.kde.breeze.desktop" : "org.kde.breezedark.desktop";
    return run_command(a, (const char *[]){"gsettings", "set", "org.gnome.desktop.interface",
                                           "color-scheme", gnome, NULL})
           || run_command(a, (const char *[]){"plasma-apply-colorscheme", kde, NULL});
}
bool os_set_app_theme(bool light, Err *err) {
    Arena t = {0};
    bool ok = set_theme(&t, light);
    arena_release(&t);
    return ok
           || fail(err, "OS theme toggle requires GNOME gsettings or KDE plasma-apply-colorscheme");
}
bool os_set_system_theme(bool light, Err *err) {
    return os_set_app_theme(light, err);
}

// ---- taskbar

bool os_taskbar_autohide(UNUSED bool *on, Err *err) {
    return fail(err, "Taskbar auto-hide toggle is Windows-only");
}
bool os_set_taskbar_autohide(UNUSED bool on, Err *err) {
    return fail(err, "Taskbar auto-hide toggle is Windows-only");
}
