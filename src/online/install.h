// Replaces this program by a downloaded release (install_linux.c, install_windows.c). update.c
// decides whether to and verifies the file.
#pragma once
#include "update.h"
#include "base/arena.h"
#include "base/error.h"

InstallKind install_kind(Arena *a);

typedef struct {
    const UpdateInfo *update;
    const char *stage; // the staging folder, for this update alone
    const char *file;  // in that folder; its checksum is right
    bool relaunch_gui, interactive;
} Download;
bool install_download(Arena *a, const Download *d, UpdateOutcome *out, Err *err);
