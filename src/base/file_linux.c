#include "file.h"
#include "fd.h"
#include "text.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool fail_errno(Err *err) {
    return fail_system(err, NULL, errno);
}

// ---- reading

// Reads up to the end of the file. False with the reason in errno.
static bool read_to_end(Arena *a, int fd, size_t expected, Bytes *out) {
    // One byte more than expected, so that the read that finds the end needs no more memory.
    size_t cap = expected + 1, len = 0;
    u8 *data = arena_alloc(a, cap + 1);
    for (;;) {
        if (len == cap) {
            u8 *bigger = arena_alloc(a, cap * 2 + 1);
            memcpy(bigger, data, len);
            data = bigger;
            cap *= 2;
        }
        ssize_t n = read(fd, data + len, cap - len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return false;
        if (n == 0) break;
        len += (size_t)n;
    }
    data[len] = 0;
    *out = (Bytes){data, len};
    return true;
}

bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return fail_errno(err);
    // Files in /proc and /sys have any length, but say 0 or 4096.
    struct stat st;
    bool has_size = fstat(fd, &st) == 0 && st.st_size > 0;
    bool ok = read_to_end(a, fd, has_size ? (size_t)st.st_size : 4095, out);
    if (!ok) fail_errno(err);
    close(fd);
    return ok;
}

StrList list_dir(Arena *a, const char *path) {
    StrList names = {.arena = a};
    DIR *dir = opendir(path);
    if (!dir) return names;
    for (struct dirent *entry; (entry = readdir(dir));) {
        const char *name = entry->d_name;
        if (!str_eq(name, ".") && !str_eq(name, "..")) list_push(&names, str_dup(a, name));
    }
    closedir(dir);
    list_sort(&names);
    return names;
}

// ---- writing

static bool write_file(const char *path, const void *data, size_t len, int flags, mode_t mode,
                       Err *err) {
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | flags, mode);
    if (fd < 0) return fail_errno(err);
    bool ok = write_fd(fd, data, len);
    if (!ok) fail_errno(err);
    // A full disk may only show here.
    if (close(fd) && ok) return fail_errno(err);
    return ok;
}

bool write_bytes(const char *path, const void *data, size_t len, Err *err) {
    return write_file(path, data, len, O_TRUNC, 0644, err);
}

// Writes a file beside the old one and gives it the old one's name.
static bool replace_file(const char *path, const void *data, size_t len, mode_t mode, Err *err) {
    char temp[PATH_MAX];
    int n = snprintf(temp, sizeof temp, "%s.%d.tmp", path, (int)getpid());
    if (n >= (int)sizeof temp) return fail(err, "path too long");
    unlink(temp);
    bool ok = write_file(temp, data, len, O_EXCL, mode, err);
    if (ok && rename(temp, path)) ok = fail_errno(err);
    if (!ok) unlink(temp);
    return ok;
}

bool write_atomic(const char *path, const void *data, size_t len, bool private_file, Err *err) {
    return replace_file(path, data, len, private_file ? 0600 : 0644, err);
}

static bool folder_is_writable(const char *path) {
    Arena t = {0};
    bool ok = access(path_folder(&t, path), W_OK) == 0;
    arena_release(&t);
    return ok;
}

// Whether a new file can take the place of this one without anybody noticing. Not so for a device,
// somebody else's file, one with several names, and one whose name leaves no room for that of the
// temporary file.
static bool is_replaceable(const char *path, const struct stat *st) {
    enum { ROOM_FOR_SUFFIX = 16 };
    return S_ISREG(st->st_mode) && st->st_uid == geteuid() && st->st_nlink == 1
           && access(path, W_OK) == 0 && folder_is_writable(path)
           && strlen(path_name(path)) <= NAME_MAX - ROOM_FOR_SUFFIX;
}

bool save_text(const char *path, const char *text, Err *err) {
    // A link stays a link, and the file behind it is replaced. A new file has nothing to lose.
    char real[PATH_MAX];
    struct stat st;
    if (realpath(path, real) && stat(real, &st) == 0 && is_replaceable(real, &st))
        return replace_file(real, text, strlen(text), st.st_mode & 0777, err);
    return write_text(path, text, err);
}

bool remove_file(const char *path) {
    return unlink(path) == 0;
}

bool rename_file(const char *from, const char *to) {
    return rename(from, to) == 0;
}

// The folders above `path`, from the root down.
static bool make_parents(char *path, Err *err) {
    for (char *c = path + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        // Going on below something that is no folder fails at the next step, which has the reason.
        bool ok = mkdir(path, 0755) == 0 || path_exists(path) || fail_errno(err);
        *c = '/';
        if (!ok) return false;
    }
    return true;
}

bool make_dirs(const char *path, Err *err) {
    char copy[PATH_MAX];
    size_t len = strlen(path);
    if (len >= sizeof copy) return fail_system(err, path, ENAMETOOLONG);
    memcpy(copy, path, len + 1);
    bool ok = !len || make_parents(copy, err);
    if (ok && mkdir(copy, 0755) && !path_is_dir(copy)) ok = fail_errno(err);
    return ok || fail_context(err, "%s", path);
}

// ---- asking

bool path_exists(const char *path) {
    return access(path, F_OK) == 0;
}

bool path_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool path_is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

// ---- paths

char *path_join(Arena *a, const char *dir, const char *name) {
    return str_fmt(a, "%s%s%s", dir, str_ends(dir, "/") ? "" : "/", name);
}

const char *path_name(const char *path) {
    const char *separator = strrchr(path, '/');
    return separator ? separator + 1 : path;
}
