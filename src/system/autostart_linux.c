// Starts the app at login with an entry in ~/.config/autostart.
#include "base/buf.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "service/worker.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>

static const char ENTRY[] = "[Desktop Entry]\n"
                            "Type=Application\n"
                            "Name=AsusDisplay\n"
                            "Comment=ASUS Monitor DDC/CI Control Daemon\n"
                            "Exec=%s --tray\n"
                            "Icon=asusdisplay\n"
                            "Terminal=false\n"
                            "Categories=Utility;HardwareSettings;Settings;\n"
                            "StartupNotify=false\n";

// The rules of the Exec key: % is doubled, and a path with special characters goes in quotes with
// its own escapes.
static char *escape_exec(Arena *a, const char *path) {
    char *text = str_replace(a, path, "%", "%%");
    if (!strpbrk(text, " \t\n\"'\\><~|&;$*?#()`")) return text;
    Buf out = {.arena = a};
    buf_putc(&out, '"');
    for (const char *c = text; *c; c++) {
        if (*c == '\\')
            buf_puts(
                &out,
                "\\\\\\"); // four in all: the file format halves them, and then the quoting does
        else if (strchr("\"$`", *c))
            buf_putc(&out, '\\');
        buf_putc(&out, *c);
    }
    buf_putc(&out, '"');
    return buf_str(&out);
}

static char *autostart_folder(Arena *a) {
    const char *config = env_get(a, "XDG_CONFIG_HOME"), *home = env_get(a, "HOME");
    if (config) return path_join(a, config, "autostart");
    return home ? path_join(a, home, ".config/autostart") : NULL;
}
static char *entry_path(Arena *a) {
    char *folder = autostart_folder(a);
    return folder ? path_join(a, folder, "asusdisplay.desktop") : NULL;
}

bool autostart_enabled(void) {
    Arena t = {0};
    char *path = entry_path(&t);
    bool enabled = path && path_exists(path);
    arena_release(&t);
    return enabled;
}

static bool remove_entry(const char *path, Err *err) {
    if (unlink(path) == 0 || errno == ENOENT) return true;
    return fail(err, "failed to remove autostart entry: %s (os error %d)", strerror(errno), errno);
}

static bool write_entry(Arena *t, const char *path, Err *err) {
    const char *program = env_get(
        t, "APPIMAGE"); // inside an AppImage, our own path is gone after we end
    if (!program) program = exe_path(t);
    if (str_empty(program)) return fail(err, "failed to locate executable");
    if (!make_dirs(autostart_folder(t), err))
        return fail_context(err, "failed to create autostart dir");
    char *text = str_fmt(t, ENTRY, escape_exec(t, program));
    return write_text(path, text, err) || fail_context(err, "failed to write autostart entry");
}

bool autostart_set(bool on, Err *err) {
    Arena t = {0};
    char *path = entry_path(&t);
    bool ok = !path ? fail(err, "HOME is not set")
              : on  ? write_entry(&t, path, err)
                    : remove_entry(path, err);
    arena_release(&t);
    return ok;
}
