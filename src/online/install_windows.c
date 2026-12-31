#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf16.h"
#include "base/utf8.h"
#include "install.h"
#include <windows.h>
#include <string.h>

// Windows cannot replace a program while it runs, so a small batch file waits for us to leave, does
// the work and deletes itself. Every path reaches it through the environment: nothing is pasted
// into the script, so no file name can be read as a command.
// clang-format off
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
// clang-format on

// ---- how this copy was installed

InstallKind install_kind(Arena *a) {
    const char *exe = exe_path(a);
    if (!exe) return INSTALL_WINDOWS_PORTABLE;
    const char *uninstaller = path_join(a, path_folder(a, exe), "unins000.exe");
    return path_is_file(uninstaller) ? INSTALL_WINDOWS_SETUP : INSTALL_WINDOWS_PORTABLE;
}

// ---- running programs

// Full path, so that a file called cmd.exe next to our program or in the current folder is not run
// instead.
static char *system_program(Arena *a, const char *name) {
    wchar_t folder[MAX_PATH];
    UINT n = GetSystemDirectoryW(folder, COUNT(folder));
    if (!n || n >= COUNT(folder)) return str_dup(a, path_name(name));
    return path_join(a, utf8_from16(a, folder), name);
}

// For the programs started after this. NULL removes the variable.
static void set_variable(Arena *a, const wchar_t *name, const char *value) {
    SetEnvironmentVariableW(name, value ? utf16(a, value) : NULL);
}

static bool start_script(Arena *a, const char *script, const char *body, Err *err) {
    if (!write_text(script, body, err)) return fail_context(err, "failed to write %s", script);
    // With /S, cmd drops the outer quotes and nothing else, so the path may hold spaces, "&" and
    // brackets.
    const char *cmd = system_program(a, "cmd.exe");
    wchar_t *command = utf16(a, str_fmt(a, "\"%s\" /D /S /C \"\"%s\"\"", cmd, script));
    const DWORD flags = CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP;
    STARTUPINFOW startup = {.cb = sizeof startup};
    PROCESS_INFORMATION process;
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, flags, NULL, NULL, &startup, &process))
        return fail_system(err, "failed to launch updater helper", (int)GetLastError());
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

// ---- installer

static bool run_installer(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    const char *exe = exe_path(a);
    set_variable(a, L"ASUS_UPD_EXE", d->file);
    set_variable(a, L"ASUS_UPD_DIR", d->relaunch_gui && exe ? path_folder(a, exe) : NULL);
    const char *script = path_join(a, d->stage, "run-installer.cmd");
    if (!start_script(a, script, INSTALLER_SCRIPT, err)) return false;
    *out = (UpdateOutcome){
        .restarting = true,
        .message = str_fmt(a, "Launched installer for AsusDisplay %s.", d->update->tag),
    };
    return true;
}

// ---- portable zip

static bool has_programs(Arena *a, const char *folder) {
    return path_is_file(path_join(a, folder, "asusdisplay.exe"))
           || path_is_file(path_join(a, folder, "asusdisplay-gui.exe"));
}

// At the top of the archive, or in a folder there.
static const char *find_programs(Arena *a, const char *unpacked) {
    if (has_programs(a, unpacked)) return unpacked;
    StrList names = list_dir(a, unpacked);
    for (size_t i = 0; i < names.len; i++) {
        const char *folder = path_join(a, unpacked, names.at[i]);
        if (path_is_dir(folder) && has_programs(a, folder)) return folder;
    }
    return NULL;
}

static bool unzip(Arena *a, const char *zip, const char *folder, Err *err) {
    Err reason;
    if (!make_dirs(folder, &reason)) return fail(err, "cannot create %s", reason.msg);
    set_variable(a, L"ASUS_UPD_ZIP", zip);
    set_variable(a, L"ASUS_UPD_DIR", folder);
    const char *powershell = system_program(a, "WindowsPowerShell\\v1.0\\powershell.exe");
    const char *const command[] = {powershell, "-NoProfile",  "-NonInteractive",
                                   "-Command", UNZIP_COMMAND, NULL};
    ProcResult r = proc_run(a, command, 0);
    if (r.code == 0) return true;
    if (r.code == -1) return fail(err, "failed to run powershell.exe");
    char *problem = str_trim(a, utf8_clean(a, (const u8 *)r.out, strlen(r.out)));
    return fail(err, "failed to extract update zip: %s", problem);
}

static bool replace_programs(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    const char *unpacked = path_join(a, d->stage, "extracted");
    if (!unzip(a, d->file, unpacked, err)) return false;
    const char *source = find_programs(a, unpacked);
    if (!source) return fail(err, "extracted archive does not contain AsusDisplay executables");
    const char *exe = exe_path(a);
    if (!exe) return fail(err, "cannot locate current executable");
    const char *installed = path_folder(a, exe);
    const char *gui = path_join(a, installed, "asusdisplay-gui.exe");
    set_variable(a, L"ASUS_UPD_ZIP", d->file);
    set_variable(a, L"ASUS_UPD_DIR", installed);
    set_variable(a, L"ASUS_UPD_SRC", source);
    set_variable(a, L"ASUS_UPD_EXT", unpacked);
    set_variable(a, L"ASUS_UPD_EXE", d->relaunch_gui ? gui : NULL);
    const char *script = path_join(a, d->stage, "apply-update.cmd");
    if (!start_script(a, script, PORTABLE_SCRIPT, err)) return false;
    *out = (UpdateOutcome){
        .restarting = true,
        .message = str_fmt(a, "Staged portable update for AsusDisplay %s.", d->update->tag),
    };
    return true;
}

// ----

bool install_download(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    const UpdateInfo *u = d->update;
    switch (u->kind) {
    case INSTALL_WINDOWS_SETUP: return run_installer(a, d, out, err);
    case INSTALL_WINDOWS_PORTABLE: return replace_programs(a, d, out, err);
    case INSTALL_APPIMAGE:
    case INSTALL_DEB:
    case INSTALL_TARBALL:
    case INSTALL_PACKAGE_MANAGER: break;
    }
    const char *message = str_fmt(
        a, "Cannot automatically apply %s update on Windows. Download %s from %s.",
        install_label(u->kind), u->tag, u->release_url);
    *out = (UpdateOutcome){.message = message, .url = u->release_url};
    return true;
}
