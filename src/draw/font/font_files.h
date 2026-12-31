// The system's font files: font_files_linux.c and font_files_windows.c.
#pragma once
#include "font.h"
#include "base/str_list.h"

void font_files(Arena *a, StrList *out);             // full paths of all of them
bool font_file_map(const char *path, FontData *out); // read-only memory mapping
void font_file_unmap(FontData data);
