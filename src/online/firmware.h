// Looks for newer monitor firmware on the ASUS download server.
#pragma once
#include "base/json.h"
#include "monitor/monitor.h"

typedef struct {
    const char *model;
    u16 current, latest, current_mcu, latest_mcu; // see the flags
    bool has_current, has_latest, has_current_mcu, has_latest_mcu;
    const char *url; // NULL when there is nothing to download
    bool up_to_date;
} FirmwareCheck;
typedef struct {
    u16 version, mcu;
    bool has_mcu;
    const char *url;
} FirmwareCandidate;

u16 firmware_normalize(u16 version);
char *firmware_url(Arena *a, const char *model, u16 version, const u16 *mcu);
FirmwareCandidate *firmware_candidates(Arena *a, const char *model, ProductLine line, u16 version,
                                       const u16 *mcu, size_t *count);
bool firmware_check(Arena *a, Monitor *m, FirmwareCheck *out, Err *err);
Json *firmware_json(Arena *a, const FirmwareCheck *c);
char *firmware_filename(Arena *a, const char *url, Err *err);
char *firmware_download(Arena *a, const char *url, const char *dir, Err *err); // path of the file
