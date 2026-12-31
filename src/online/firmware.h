// Newer monitor firmware on the ASUS download server. ASUS publishes no list of versions. The file
// names follow a pattern, so the only way to find out is to ask for the next ones.
#pragma once
#include "base/json.h"

typedef struct {
    u16 version;
    // ProArt monitors with a calibration controller have a second number for that; 0 for none.
    u16 mcu;
} Firmware;
typedef struct {
    const char *model;
    Firmware installed;
    bool up_to_date;
    // Only when not up to date.
    Firmware newest;
    const char *url;
} FirmwareCheck;

// Asks the server, which takes seconds. `model` is kept, not copied.
FirmwareCheck firmware_check(Arena *a, const char *model, Firmware installed);
// `installed_label` is the installed version as ASUS writes it.
Json *firmware_json(Arena *a, const FirmwareCheck *check, const char *installed_label);
// Returns the path of the file, or NULL on error.
char *firmware_download(Arena *a, const char *url, const char *dir, Err *err);

// ---- for the tests as well

typedef struct {
    Firmware firmware;
    const char *url;
} FirmwareFile;
// The files to look for, newest first, so that the first one that exists is the newest version.
FirmwareFile *firmware_candidates(Arena *a, const char *model, Firmware installed, size_t *count);
char *firmware_url(Arena *a, const char *model, Firmware firmware);
// The last part of the address, without what follows ? or #. NULL for anything that could end up
// outside the chosen folder.
char *firmware_filename(Arena *a, const char *url, Err *err);
