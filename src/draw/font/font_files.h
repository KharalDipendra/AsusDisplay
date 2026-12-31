// The system's font files: font_files_linux.c and font_files_windows.c.
#pragma once
#include "font.h"
#include "base/str_list.h"

// Full paths of all of them.
void font_files(Arena *a, StrList *out);
// Read-only memory mapping.
bool font_file_map(const char *path, FontData *out);
void font_file_unmap(FontData data);
