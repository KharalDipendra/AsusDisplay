// System-wide shortcuts. They belong to the thread that registers them, which has to be the one
// that hears WM_HOTKEY.
#include "windows_desktop.h"
#include "base/error.h"
#include "desktop/shortcuts.h"

typedef struct {
    int id;
    // 0: only take away what the id stands for.
    UINT mods, virtual_key;
    DWORD error;
} ShortcutJob;

static void register_job(void *job) {
    ShortcutJob *j = job;
    HWND helper = desktop.window_thread.helper;
    UnregisterHotKey(helper, j->id);
    j->error = 0;
    if (j->virtual_key && !RegisterHotKey(helper, j->id, j->mods, j->virtual_key))
        j->error = GetLastError();
}

static UINT system_mods(u8 mods) {
    UINT out = 0;
    if (mods & MOD_CTRL) out |= MOD_CONTROL;
    if (mods & MOD_ALT) out |= HOTKEY_ALT;
    if (mods & MOD_SHIFT) out |= HOTKEY_SHIFT;
    if (mods & MOD_SUPER) out |= MOD_WIN;
    if (!(mods & SHORTCUT_REPEATS)) out |= MOD_NOREPEAT;
    return out;
}

bool shortcut_register(int id, u8 mods, int key, Err *err) {
    ShortcutJob j = {.id = id, .mods = system_mods(mods), .virtual_key = (UINT)key_to_virtual(key)};
    if (!j.virtual_key) return fail_shortcut(err, mods, key, "is not on this keyboard");
    run_on_window_thread(register_job, &j);
    if (j.error == ERROR_HOTKEY_ALREADY_REGISTERED)
        return fail_shortcut(err, mods, key, "is already used by another program");
    if (j.error) return fail_shortcut(err, mods, key, "cannot be used as a shortcut");
    return true;
}

void shortcut_unregister(int id) {
    run_on_window_thread(register_job, &(ShortcutJob){.id = id});
}
