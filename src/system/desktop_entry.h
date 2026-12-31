// .desktop files: how Linux menus describe a program.
#pragma once
#include "programs.h"
#include "base/arena.h"

// False if the entry is hidden from menus, or lacks a name or a program.
bool desktop_entry_parse(Arena *a, const char *text, InstalledApp *out);
