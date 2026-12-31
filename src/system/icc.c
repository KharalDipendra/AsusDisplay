#include "icc.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf16.h"
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <icm.h>
#endif

StrList icc_directories(Arena *a) {
    StrList dirs = {.arena = a};
#ifdef _WIN32
    const char *root = env_get(a, "SystemRoot");
    list_push(&dirs, path_join(a, root ? root : "C:\\Windows", "System32\\spool\\drivers\\color"));
#else
    const char *home = env_get(a, "HOME");
    if (home) list_push(&dirs, path_join(a, home, ".local/share/icc"));
    list_push(&dirs, "/usr/share/color/icc");
#endif
    return dirs;
}

static bool is_profile_name(const char *name) {
    return (str_endsi(name, ".icc") || str_endsi(name, ".icm")) && strlen(name) > 4;
}

StrList icc_list(Arena *a) {
    StrList found = {.arena = a}, dirs = icc_directories(a);
    for (size_t d = 0; d < dirs.len; d++) {
        StrList names = list_dir(a, dirs.at[d]);
        for (size_t i = 0; i < names.len; i++) {
            char *path = path_join(a, dirs.at[d], names.at[i]);
            if (is_profile_name(names.at[i]) && path_is_file(path)) list_push(&found, path);
        }
    }
    list_sort(&found);
    return found;
}

#ifdef _WIN32

char *icc_install(Arena *a, const char *source, Err *err) {
    if (!path_is_file(source)) {
        fail(err, "ICC profile not found: %s", source);
        return NULL;
    }
    if (!InstallColorProfileW(NULL, utf16(a, source))) {
        fail_system(err, "InstallColorProfileW failed", (int)GetLastError());
        return NULL;
    }
    char *target = path_join(a, icc_directories(a).at[0], path_name(source));
    return path_exists(target) ? target : str_dup(a, source);
}

static char *calibration_from_registry(Arena *a) {
    wchar_t folder[512];
    DWORD size = sizeof folder;
    LSTATUS rc = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASUS\\AsusProArtCalibration",
                              L"InstallPath", RRF_RT_REG_SZ, NULL, folder, &size);
    char *exe = rc == ERROR_SUCCESS ? path_join(a, utf8_from16(a, folder), "ProArtCalibration.exe")
                                    : NULL;
    return exe && path_is_file(exe) ? exe : NULL;
}

char *proart_calibration_launch(Arena *a, const char *model, const char *serial, const char *preset,
                                Err *err) {
    static const char calicontrol[] =
        "C:\\Program Files (x86)\\ASUS\\ProArtCaliContrO\\ProArtCaliContrO.exe";
    if (path_is_file(calicontrol)) {
        const char *argv[8] = {calicontrol, "-m", model};
        size_t n = 3;
        if (serial) {
            argv[n++] = "-s";
            argv[n++] = serial;
        }
        if (preset) {
            argv[n++] = "-g";
            argv[n++] = preset;
        }
        if (proc_spawn(argv, err)) return str_dup(a, "Launched ASUS ProArt CaliContrO");
        fail_context(err, "failed to launch ProArtCaliContrO");
        return NULL;
    }
    const char *exe = calibration_from_registry(a);
    if (!exe) {
        fail(err, "ASUS ProArt Calibration / CaliContrO is not installed on this PC");
        return NULL;
    }
    if (proc_spawn((const char *[]){exe, NULL}, err))
        return str_dup(a, "Launched ASUS ProArt Calibration");
    fail_context(err, "failed to launch %s", exe);
    return NULL;
}

#else

char *icc_install(Arena *a, const char *source, Err *err) {
    if (!path_is_file(source)) {
        fail(err, "ICC profile not found: %s", source);
        return NULL;
    }
    const char *dir = icc_directories(a).at[0];
    char *dest = path_join(a, dir, path_name(source));
    Bytes profile;
    if (!make_dirs(dir, err)) return NULL;
    if (!read_bytes(a, source, &profile, err)) {
        fail_context(err, "%s", source);
        return NULL;
    }
    if (!write_bytes(dest, profile.ptr, profile.len, err)) {
        fail_context(err, "%s", dest);
        return NULL;
    }
    run_command(a, (const char *[]){"colormgr", "import-profile", dest, NULL});
    return dest;
}

char *proart_calibration_launch(UNUSED Arena *a, UNUSED const char *model,
                                UNUSED const char *serial, UNUSED const char *preset, Err *err) {
    fail(
        err,
        "ASUS ProArt Calibration external binary is Windows-only; use DisplayCAL / ArgyllCMS on Linux");
    return NULL;
}

#endif
