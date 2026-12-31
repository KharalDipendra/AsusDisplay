#include "calibration.h"
#include "base/file.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf16.h"
#include <windows.h>

static const char CALICONTRO[] =
    "C:\\Program Files (x86)\\ASUS\\ProArtCaliContrO\\ProArtCaliContrO.exe";

static bool start_calicontro(const char *model, const char *serial, const char *preset, Err *err) {
    const char *argv[8] = {CALICONTRO, "-m", model};
    size_t n = 3;
    if (serial) {
        argv[n++] = "-s";
        argv[n++] = serial;
    }
    if (preset) {
        argv[n++] = "-g";
        argv[n++] = preset;
    }
    return proc_spawn(argv, err) || fail_context(err, "failed to launch ProArtCaliContrO");
}

// NULL if it is not installed.
static char *find_proart_calibration(Arena *a) {
    wchar_t folder[512];
    DWORD size = sizeof folder;
    LSTATUS rc = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASUS\\AsusProArtCalibration",
                              L"InstallPath", RRF_RT_REG_SZ, NULL, folder, &size);
    if (rc != ERROR_SUCCESS) return NULL;
    char *exe = path_join(a, utf8_from16(a, folder), "ProArtCalibration.exe");
    return path_is_file(exe) ? exe : NULL;
}

char *proart_calibration_launch(Arena *a, const char *model, const char *serial, const char *preset,
                                Err *err) {
    if (path_is_file(CALICONTRO)) {
        if (!start_calicontro(model, serial, preset, err)) return NULL;
        return str_dup(a, "Launched ASUS ProArt CaliContrO");
    }
    const char *exe = find_proart_calibration(a);
    if (!exe) {
        fail(err, "ASUS ProArt Calibration / CaliContrO is not installed on this PC");
        return NULL;
    }
    if (proc_spawn((const char *[]){exe, NULL}, err))
        return str_dup(a, "Launched ASUS ProArt Calibration");
    fail_context(err, "failed to launch %s", exe);
    return NULL;
}
