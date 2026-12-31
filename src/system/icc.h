// ICC colour profiles: which ones the system has, and adding one.
#pragma once
#include "base/error.h"
#include "base/str_list.h"

// The paths of all installed profiles, sorted.
StrList icc_list(Arena *a);
// Returns where the profile was put, or NULL on error.
char *icc_install(Arena *a, const char *source, Err *err);

// ---- one version per system

// Where the system looks for profiles. New ones go into the first.
StrList icc_directories(Arena *a);
// Puts an existing file in place, for icc_install().
char *icc_install_file(Arena *a, const char *source, Err *err);
