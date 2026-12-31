// Files, folders and their paths. A path is UTF-8 like any other string, on Windows too.
#pragma once
#include "arena.h"
#include "error.h"
#include "str_list.h"

// ---- reading

// NULL when the file cannot be read.
char *read_text(Arena *a, const char *path);
// A NUL that `len` does not count follows the last byte.
bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err);
// The names in a folder, sorted, without . and .. Empty when it cannot be read.
StrList list_dir(Arena *a, const char *path);

// ---- writing

bool write_bytes(const char *path, const void *data, size_t len, Err *err);
bool write_text(const char *path, const char *text, Err *err);
// For what the user must not lose: the old file stays whole until the new one is complete.
bool save_text(const char *path, const char *text, Err *err);
// Puts a new file in place of the old one in a single step. A private one is only for this user.
bool write_atomic(const char *path, const void *data, size_t len, bool private_file, Err *err);
bool remove_file(const char *path);
// Replaces `to` if it exists.
bool rename_file(const char *from, const char *to);
// Creates the folder and those above it that are missing. The error starts with the path.
bool make_dirs(const char *path, Err *err);

// ---- asking

bool path_exists(const char *path);
bool path_is_dir(const char *path);
bool path_is_file(const char *path);

// ---- taking paths apart and putting them together

char *path_join(Arena *a, const char *dir, const char *name);
// What follows the last separator.
const char *path_name(const char *path);
// What comes before the last separator: "/" for something in the root, empty without a separator.
char *path_folder(Arena *a, const char *path);
