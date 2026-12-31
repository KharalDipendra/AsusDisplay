#include "utf16.h"
#include <windows.h>

wchar_t *utf16(Arena *a, const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = NEW_ARRAY(a, wchar_t, n + 1);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

char *utf8_from16n(Arena *a, const wchar_t *w, size_t n) {
    int len = n ? WideCharToMultiByte(CP_UTF8, 0, w, (int)n, NULL, 0, NULL, NULL) : 0;
    char *s = arena_alloc(a, (size_t)len + 1);
    if (len) WideCharToMultiByte(CP_UTF8, 0, w, (int)n, s, len, NULL, NULL);
    return s;
}

char *utf8_from16(Arena *a, const wchar_t *w) {
    return utf8_from16n(a, w, wcslen(w));
}

// From about 260 characters on, a path has to be complete and begin with \\?\, or with \\?\UNC\ if
// it is on a server.
wchar_t *wide_path(Arena *a, const char *path) {
    enum { SHORT_ENOUGH = 248 };
    static const wchar_t ON_DISK[] = L"\\\\?\\", ON_SERVER[] = L"\\\\?\\UNC\\";
    wchar_t *given = utf16(a, path);
    if (wcslen(given) < SHORT_ENOUGH || !wcsncmp(given, ON_DISK, wcslen(ON_DISK))) return given;
    DWORD room = GetFullPathNameW(given, 0, NULL, NULL);
    wchar_t *complete = NEW_ARRAY(a, wchar_t, room + 1);
    if (!room || !GetFullPathNameW(given, room, complete, NULL)) return given;
    bool on_server = complete[0] == '\\' && complete[1] == '\\';
    wchar_t *prefixed = NEW_ARRAY(a, wchar_t, room + COUNT(ON_SERVER));
    wcscpy(prefixed, on_server ? ON_SERVER : ON_DISK);
    return wcscat(prefixed, on_server ? complete + 2 : complete);
}
