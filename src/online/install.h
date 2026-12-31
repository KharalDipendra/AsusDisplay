// Private to the updater: where downloads are staged and how each kind of installation is replaced.
// update.c decides and verifies; apply_linux.c and apply_windows.c do the work.
#pragma once
#include "update.h"
#include "base/arena.h"
#include "base/error.h"

char *stage_base(Arena *a, Err *err); // the folder that staging folders go in; made if missing
bool stage_make(const char *dir, bool *exists, Err *err); // one new folder, private to this user
void stage_remove(const char *dir);

bool ask_for_manual_update(UpdateOutcome *out, const UpdateInfo *u,
                           const char *message);       // returns true
bool updated(UpdateOutcome *out, const char *message); // returns true
// `asset` has been downloaded into `stage` and its checksum is right.
bool apply_download(Arena *a, const UpdateInfo *u, const char *stage, const char *asset,
                    bool relaunch_gui, bool interactive, UpdateOutcome *out, Err *err);
