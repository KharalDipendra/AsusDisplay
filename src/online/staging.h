// The folder an update is downloaded to and unpacked in: a new one each time and private to this
// user, since what is in it gets installed.
#pragma once
#include "base/arena.h"
#include "base/error.h"

// Returns the path of the new folder, or NULL.
char *stage_make(Arena *a, Err *err);
// With everything in it.
void stage_remove(const char *folder);

// ---- what each system does for it (staging_linux.c, staging_windows.c)

// The folder all of them go in. Made if missing.
char *stage_parent(Arena *a, Err *err);
typedef enum { FOLDER_MADE, FOLDER_EXISTS, FOLDER_FAILED } FolderResult;
FolderResult stage_make_folder(const char *path, Err *err);
