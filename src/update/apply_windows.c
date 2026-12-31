#include "apply.h"
#include "../platform/platform.h"
#include <windows.h>

// Windows cannot replace a program while it runs, so a small batch file waits for us to leave, does the work and deletes itself.
// Every path reaches it through the environment: nothing is pasted into the script, so no file name can be read as a command.
static const char INSTALLER_SCRIPT[] =
    "@echo off\r\n"
    "setlocal\r\n"
    "ping 127.0.0.1 -n 3 >nul\r\n"
    "\"%ASUS_UPD_EXE%\" /SILENT /SUPPRESSMSGBOXES /CLOSEAPPLICATIONS /NORESTART\r\n"
    "if errorlevel 1 goto cleanup\r\n"
    "if defined ASUS_UPD_DIR if exist \"%ASUS_UPD_DIR%\\asusdisplay-gui.exe\" start \"\" \"%ASUS_UPD_DIR%\\asusdisplay-gui.exe\"\r\n"
    ":cleanup\r\n"
    "del /F /Q \"%ASUS_UPD_EXE%\" >nul 2>&1\r\n"
    "(goto) 2>nul & del /F /Q \"%~f0\"\r\n";

static const char PORTABLE_SCRIPT[] =
    "@echo off\r\n"
    "setlocal\r\n"
    "ping 127.0.0.1 -n 3 >nul\r\n"
    "call :copy_retry asusdisplay.exe\r\n"
    "call :copy_retry asusdisplay-gui.exe\r\n"
    "if defined ASUS_UPD_EXE if exist \"%ASUS_UPD_EXE%\" start \"\" \"%ASUS_UPD_EXE%\"\r\n"
    "del /F /Q \"%ASUS_UPD_ZIP%\" >nul 2>&1\r\n"
    "rd /S /Q \"%ASUS_UPD_EXT%\" >nul 2>&1\r\n"
    "(goto) 2>nul & del /F /Q \"%~f0\"\r\n"
    "\r\n"
    ":copy_retry\r\n"
    "if not exist \"%ASUS_UPD_SRC%\\%~1\" exit /b 0\r\n"
    "for /L %%I in (1,1,10) do (\r\n"
    "  copy /Y \"%ASUS_UPD_SRC%\\%~1\" \"%ASUS_UPD_DIR%\\%~1\" >nul 2>&1 && exit /b 0\r\n"
    "  ping 127.0.0.1 -n 2 >nul\r\n"
    ")\r\n"
    "exit /b 1\r\n";

static const char UNZIP_COMMAND[] =
    "$ProgressPreference = 'SilentlyContinue'; "
    "try { Expand-Archive -LiteralPath $env:ASUS_UPD_ZIP -DestinationPath $env:ASUS_UPD_DIR -Force -ErrorAction Stop } "
    "catch { [Console]::Out.Write($_.Exception.Message); exit 1 }";

static bool win_fail(Err *err, DWORD code) {
    Arena t = {0};
    fail(err, "%s (os error %lu)", win_error_text(&t, code), code);
    arena_release(&t);
    return false;
}
static char *folder_of(Arena *a, const char *path) { return str_dupn(a, path, MAX((size_t)(path_name(path) - path), (size_t)1) - 1); }

static bool create_folder(const char *path, Err *err) {
    Err reason;
    return make_dirs(path, &reason) || fail(err, "cannot create %s", reason.msg);
}

// ---------------------------------------------------------------- staging folder

bool stage_make(const char *dir, bool *exists, Err *err) {
    Arena t = {0};
    bool ok = CreateDirectoryW(utf16(&t, dir), NULL);
    DWORD code = GetLastError();
    arena_release(&t);
    *exists = !ok && code == ERROR_ALREADY_EXISTS;
    return ok || win_fail(err, code);
}
char *stage_base(Arena *a, Err *err) {
    char *base = path_join(a, temp_dir(a), "asusdisplay-upd");
    return create_folder(base, err) ? base : NULL;
}
// Called before anything is unpacked, so there are only files in it.
void stage_remove(const char *dir) {
    Arena t = {0};
    StrList names = list_dir(&t, dir);
    for (size_t i = 0; i < names.len; i++) remove_file(path_join(&t, dir, names.at[i]));
    RemoveDirectoryW(utf16(&t, dir));
    arena_release(&t);
}

// ---------------------------------------------------------------- helpers

// Full path, so that a file called cmd.exe next to our program or in the current folder is not run instead.
static char *system_program(Arena *a, const char *name) {
    wchar_t folder[MAX_PATH];
    UINT n = GetSystemDirectoryW(folder, COUNT(folder));
    return n && n < COUNT(folder) ? path_join(a, utf8_from16(a, folder), name) : str_dup(a, path_name(name));
}
static void set_variable(Arena *a, const wchar_t *name, const char *value) { SetEnvironmentVariableW(name, value ? utf16(a, value) : NULL); }

static bool start_script(Arena *a, const char *script, const char *body, Err *err) {
    if (!write_text(script, body, err)) return fail_context(err, "failed to write %s", script);
    // With /S, cmd drops the outer quotes and nothing else, so the path may hold spaces, "&" and brackets.
    const char *cmd = system_program(a, "cmd.exe");
    wchar_t *command = utf16(a, str_fmt(a, "\"%s\" /D /S /C \"\"%s\"\"", cmd, script));
    STARTUPINFOW startup = {.cb = sizeof startup};
    PROCESS_INFORMATION process;
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, NULL, NULL, &startup, &process)) {
        win_fail(err, GetLastError());
        return fail_context(err, "failed to launch updater helper");
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

// ---------------------------------------------------------------- installer

static bool apply_installer(Arena *a, const UpdateInfo *u, const char *stage, const char *asset, bool relaunch_gui, UpdateOutcome *out, Err *err) {
    const char *exe = exe_path(a);
    set_variable(a, L"ASUS_UPD_EXE", asset);
    set_variable(a, L"ASUS_UPD_DIR", relaunch_gui && exe ? folder_of(a, exe) : NULL);
    return start_script(a, path_join(a, stage, "run-installer.cmd"), INSTALLER_SCRIPT, err)
        && updated(out, str_fmt(a, "Launched installer for AsusDisplay %s.", u->tag));
}

// ---------------------------------------------------------------- portable zip

static bool has_programs(Arena *a, const char *folder) {
    return path_is_file(path_join(a, folder, "asusdisplay.exe")) || path_is_file(path_join(a, folder, "asusdisplay-gui.exe"));
}
static const char *find_programs(Arena *a, const char *extracted) {
    if (has_programs(a, extracted)) return extracted;
    StrList names = list_dir(a, extracted);
    for (size_t i = 0; i < names.len; i++) {
        const char *folder = path_join(a, extracted, names.at[i]);
        if (path_is_dir(folder) && has_programs(a, folder)) return folder;
    }
    return NULL;
}
static bool unzip(Arena *a, const char *zip, const char *folder, Err *err) {
    if (!create_folder(folder, err)) return false;
    set_variable(a, L"ASUS_UPD_ZIP", zip);
    set_variable(a, L"ASUS_UPD_DIR", folder);
    const char *powershell = system_program(a, "WindowsPowerShell\\v1.0\\powershell.exe");
    ProcResult r = proc_run(a, (const char *[]){powershell, "-NoProfile", "-NonInteractive", "-Command", UNZIP_COMMAND, NULL}, 0);
    if (r.code == -1) return fail(err, "failed to run powershell.exe");
    return r.code == 0 || fail(err, "failed to extract update zip: %s", str_trim(a, utf8_clean(a, (const u8 *)r.out, strlen(r.out))));
}

static bool apply_portable(Arena *a, const UpdateInfo *u, const char *stage, const char *zip, bool relaunch_gui, UpdateOutcome *out, Err *err) {
    const char *extracted = path_join(a, stage, "extracted");
    if (!unzip(a, zip, extracted, err)) return false;
    const char *source = find_programs(a, extracted);
    if (!source) return fail(err, "extracted archive does not contain AsusDisplay executables");
    const char *exe = exe_path(a);
    if (!exe) return fail(err, "cannot locate current executable");
    const char *installed = folder_of(a, exe);
    set_variable(a, L"ASUS_UPD_ZIP", zip);
    set_variable(a, L"ASUS_UPD_DIR", installed);
    set_variable(a, L"ASUS_UPD_SRC", source);
    set_variable(a, L"ASUS_UPD_EXT", extracted);
    set_variable(a, L"ASUS_UPD_EXE", relaunch_gui ? path_join(a, installed, "asusdisplay-gui.exe") : NULL);
    return start_script(a, path_join(a, stage, "apply-update.cmd"), PORTABLE_SCRIPT, err)
        && updated(out, str_fmt(a, "Staged portable update for AsusDisplay %s.", u->tag));
}

bool apply_download(Arena *a, const UpdateInfo *u, const char *stage, const char *asset, bool relaunch_gui, UNUSED bool interactive,
                    UpdateOutcome *out, Err *err) {
    switch (u->kind) {
    case INSTALL_WINDOWS_SETUP: return apply_installer(a, u, stage, asset, relaunch_gui, out, err);
    case INSTALL_WINDOWS_PORTABLE: return apply_portable(a, u, stage, asset, relaunch_gui, out, err);
    default:
        return ask_for_manual_update(out, u, str_fmt(a, "Cannot automatically apply %s update on Windows. Download %s from %s.",
            install_label(u->kind), u->tag, u->release_url));
    }
}
