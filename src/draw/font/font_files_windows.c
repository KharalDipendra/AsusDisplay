#include "font_files.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/utf16.h"
#include <windows.h>

void font_files(Arena *a, StrList *out) {
    const char *windows = env_get(a, "WINDIR");
    const char *folder = path_join(a, windows ? windows : "C:\\Windows", "Fonts");
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(utf16(a, path_join(a, folder, "*")), &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        const char *name = utf8_from16(a, found.cFileName);
        if (font_has_file_name(name)) list_push(out, path_join(a, folder, name));
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

bool font_file_map(const char *path, FontData *out) {
    Arena scratch = {0};
    HANDLE file = CreateFileW(utf16(&scratch, path), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    arena_release(&scratch);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {0};
    HANDLE mapping = NULL;
    const void *data = NULL;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0)
        mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (mapping) {
        data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(mapping); // the view keeps the mapping and the file open
    }
    CloseHandle(file);
    if (!data) return false;
    *out = (FontData){data, (size_t)size.QuadPart};
    return true;
}

void font_file_unmap(FontData data) {
    UnmapViewOfFile(data.ptr);
}
