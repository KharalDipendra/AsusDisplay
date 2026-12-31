#include "file.h"
#include "text.h"
#include "utf16.h"
#include <windows.h>
#include <string.h>

static bool fail_code(Err *err, DWORD code) {
    return fail_system(err, NULL, (int)code);
}

// Callers ask system_error() why a function here has failed, so tidying up must not change the
// answer.
static void release_quietly(Arena *t) {
    DWORD code = GetLastError();
    arena_release(t);
    SetLastError(code);
}

static void close_quietly(HANDLE file) {
    DWORD code = GetLastError();
    CloseHandle(file);
    SetLastError(code);
}

// INVALID_FILE_ATTRIBUTES if there is nothing at this path.
static DWORD attributes(const char *path) {
    Arena t = {0};
    DWORD found = GetFileAttributesW(wide_path(&t, path));
    release_quietly(&t);
    return found;
}

// ---- reading

static bool read_open_file(Arena *a, HANDLE file, Bytes *out) {
    enum { LARGEST = 1 << 30 };
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size)) return false;
    if (size.QuadPart >= LARGEST) {
        SetLastError(ERROR_FILE_TOO_LARGE);
        return false;
    }
    size_t expected = (size_t)size.QuadPart, len = 0;
    u8 *data = arena_alloc(a, expected + 1);
    while (len < expected) {
        DWORD n = 0;
        if (!ReadFile(file, data + len, (DWORD)(expected - len), &n, NULL)) return false;
        if (!n) break;
        len += n;
    }
    *out = (Bytes){data, len};
    return true;
}

bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err) {
    Arena t = {0};
    DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE file = CreateFileW(wide_path(&t, path), GENERIC_READ, share, NULL, OPEN_EXISTING, 0,
                              NULL);
    release_quietly(&t);
    if (file == INVALID_HANDLE_VALUE) return fail_code(err, GetLastError());
    bool ok = read_open_file(a, file, out);
    close_quietly(file);
    return ok || fail_code(err, GetLastError());
}

StrList list_dir(Arena *a, const char *path) {
    StrList names = {.arena = a};
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(wide_path(a, path_join(a, path, "*")), &entry);
    if (search == INVALID_HANDLE_VALUE) return names;
    do {
        const char *name = utf8_from16(a, entry.cFileName);
        if (!str_eq(name, ".") && !str_eq(name, "..")) list_push(&names, name);
    } while (FindNextFileW(search, &entry));
    FindClose(search);
    list_sort(&names);
    return names;
}

// ---- writing

bool write_bytes(const char *path, const void *data, size_t len, Err *err) {
    Arena t = {0};
    HANDLE file = CreateFileW(wide_path(&t, path), GENERIC_WRITE, FILE_SHARE_READ, NULL,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    release_quietly(&t);
    if (file == INVALID_HANDLE_VALUE) return fail_code(err, GetLastError());
    DWORD written = 0;
    bool ok = WriteFile(file, data, (DWORD)len, &written, NULL) && written == len;
    close_quietly(file);
    return ok || fail_code(err, GetLastError());
}

// The folder that settings are in is readable only by this user, so there is nothing to do for a
// private file.
bool write_atomic(const char *path, const void *data, size_t len, bool private_file UNUSED,
                  Err *err) {
    Arena t = {0};
    const char *temp = str_fmt(&t, "%s.%lu.tmp", path, GetCurrentProcessId());
    bool ok = write_bytes(temp, data, len, err);
    if (ok && !rename_file(temp, path)) {
        ok = fail_code(err, GetLastError());
        remove_file(temp);
    }
    arena_release(&t);
    return ok;
}

bool save_text(const char *path, const char *text, Err *err) {
    // These are written in place, or refuse it: a link, a device and a file that must not change.
    DWORD in_place = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_DIRECTORY
                     | FILE_ATTRIBUTE_READONLY;
    DWORD found = attributes(path);
    bool is_new = found == INVALID_FILE_ATTRIBUTES;
    // Another program may hold the old file open, or no new one may be made in the folder. Then
    // writing over it is better than not saving.
    if (!is_new && !(found & in_place) && write_atomic(path, text, strlen(text), false, NULL))
        return true;
    return write_text(path, text, err);
}

bool remove_file(const char *path) {
    Arena t = {0};
    bool ok = DeleteFileW(wide_path(&t, path));
    release_quietly(&t);
    return ok;
}

bool rename_file(const char *from, const char *to) {
    Arena t = {0};
    bool ok = MoveFileExW(wide_path(&t, from), wide_path(&t, to), MOVEFILE_REPLACE_EXISTING);
    release_quietly(&t);
    return ok;
}

static bool is_folder(DWORD found) {
    return found != INVALID_FILE_ATTRIBUTES && found & FILE_ATTRIBUTE_DIRECTORY;
}

static wchar_t *last_separator(wchar_t *path) {
    wchar_t *c = path + wcslen(path);
    while (c > path && *c != '\\' && *c != '/')
        c--;
    return c;
}

// Starts at the end and goes up only as far as folders are missing, because on the way there may be
// a server or a drive that nobody can create.
static bool make_folder(wchar_t *path, Err *err) {
    if (CreateDirectoryW(path, NULL)) return true;
    DWORD code = GetLastError();
    if (is_folder(GetFileAttributesW(path))) return true;
    wchar_t *end_of_parent = last_separator(path);
    if (code != ERROR_PATH_NOT_FOUND || end_of_parent == path) return fail_code(err, code);
    wchar_t separator = *end_of_parent;
    *end_of_parent = 0;
    bool ok = make_folder(path, err);
    *end_of_parent = separator;
    if (!ok) return false;
    // With a separator at the end of the path, the step above has made this very folder.
    if (CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
    return fail_code(err, GetLastError());
}

bool make_dirs(const char *path, Err *err) {
    Arena t = {0};
    bool ok = make_folder(wide_path(&t, path), err);
    arena_release(&t);
    return ok || fail_context(err, "%s", path);
}

// ---- asking

bool path_exists(const char *path) {
    return attributes(path) != INVALID_FILE_ATTRIBUTES;
}

bool path_is_dir(const char *path) {
    return is_folder(attributes(path));
}

bool path_is_file(const char *path) {
    DWORD found = attributes(path);
    return found != INVALID_FILE_ATTRIBUTES && !is_folder(found);
}

// ---- paths

static bool is_separator(char c) {
    return c == '\\' || c == '/';
}

char *path_join(Arena *a, const char *dir, const char *name) {
    size_t len = strlen(dir);
    bool has_separator = len && is_separator(dir[len - 1]);
    return str_fmt(a, "%s%s%s", dir, has_separator ? "" : "\\", name);
}

const char *path_name(const char *path) {
    const char *name = path;
    for (; *path; path++)
        if (is_separator(*path)) name = path + 1;
    return name;
}
