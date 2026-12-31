// What the test programs share. Each is a program of its own that returns `failures != 0`.
#pragma once
#include "base/environment.h"
#include "base/file.h"
#include "base/random.h"
#include "base/text.h"
#include "base/utf16.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// Something else in base/keys.h, and free for the tests' own functions.
#undef MOD_ALT
#undef MOD_SHIFT
#undef near
#else
#include <unistd.h>
#endif

// ---- saying what is wrong

static int failures;

#define CHECK(ok) check(__FILE__, __LINE__, ok, #ok)
// With a name, for the rows of a table and for what the expression doesn't say.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)
static inline void check(const char *file, int line, bool ok, const char *what) {
    if (ok) return;
    failures++;
    printf("%s:%d: %s\n", file, line, what);
}

// NULL is a text too, and equal only to itself.
#define CHECK_TEXT(got, want) check_text(__FILE__, __LINE__, got, want)
#define CHECK_TEXT_CASE(got, want, name) check_text_case(__FILE__, __LINE__, got, want, name)
static inline void check_text_case(const char *file, int line, const char *got, const char *want,
                                   const char *name) {
    if (str_eq(got, want)) return;
    failures++;
    printf("%s:%d: %s\n  got  %s\n  want %s\n", file, line, name, got ? got : "(null)",
           want ? want : "(null)");
}
static inline void check_text(const char *file, int line, const char *got, const char *want) {
    check_text_case(file, line, got, want, "");
}

// ---- numbers that are the same in every run

static inline u32 random_below(u32 n) {
    static u64 state = 1;
    state = state * 6364136223846793005u + 1442695040888963407u;
    return (u32)(state >> 33) % n;
}

// ---- a computer of its own for each test

// NULL removes the variable.
static inline void set_variable(const char *name, const char *value) {
#ifdef _WIN32
    Arena t = {0};
    SetEnvironmentVariableW(utf16(&t, name), value ? utf16(&t, value) : NULL);
    arena_release(&t);
#else
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
#endif
}

// With everything in it. A link is removed, but not what it leads to.
static inline void remove_folder(Arena *a, const char *path) {
    StrList names = list_dir(a, path);
    for (size_t i = 0; i < names.len; i++) {
        const char *entry = path_join(a, path, names.at[i]);
        if (!remove_file(entry)) remove_folder(a, entry);
    }
#ifdef _WIN32
    RemoveDirectoryW(wide_path(a, path));
#else
    rmdir(path);
#endif
}

// Makes an empty folder and has the program keep its settings and everything else there. The test
// ends with remove_folder().
static inline const char *use_private_home(Arena *a) {
    static const char *const HOMES[] = {"HOME",           "USERPROFILE", "XDG_CONFIG_HOME",
                                        "XDG_CACHE_HOME", "APPDATA",     "LOCALAPPDATA"};
    u32 number;
    random_bytes(&number, sizeof number);
    const char *folder = path_join(a, temp_dir(a), str_fmt(a, "asusdisplay-test-%08x", number));
    Err err;
    if (path_exists(folder) || !make_dirs(folder, &err)) {
        printf("no folder for the test: %s\n", folder);
        exit(1);
    }
    for (size_t i = 0; i < COUNT(HOMES); i++)
        set_variable(HOMES[i], folder);
    return folder;
}
