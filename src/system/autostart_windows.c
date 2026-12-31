// Starts the app at login with a value in the user's Run key.
#include "base/environment.h"
#include "base/error.h"
#include "base/text.h"
#include "base/utf16.h"
#include "service/worker.h"
#include <windows.h>

static const wchar_t RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t VALUE[] = L"AsusDisplay";

bool autostart_enabled(void) {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL)
           == ERROR_SUCCESS;
}

static bool add_value(Err *err) {
    HKEY key;
    LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL,
                                     &key, NULL);
    if (status != ERROR_SUCCESS) return fail(err, "RegOpenKeyExW failed (%ld)", status);
    Arena t = {0};
    wchar_t *command = utf16(&t, str_fmt(&t, "\"%s\" --tray", exe_path(&t)));
    status = RegSetValueExW(key, VALUE, 0, REG_SZ, (const BYTE *)command,
                            (DWORD)((wcslen(command) + 1) * sizeof *command));
    arena_release(&t);
    RegCloseKey(key);
    return status == ERROR_SUCCESS || fail(err, "RegSetValueExW failed (%ld)", status);
}

static bool remove_value(Err *err) {
    LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, VALUE);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND
           || fail(err, "RegDeleteValueW failed (%ld)", status);
}

bool autostart_set(bool on, Err *err) {
    return on ? add_value(err) : remove_value(err);
}
