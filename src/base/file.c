// What reading and writing files has in common on both systems.
#include "file.h"
#include "text.h"
#include <string.h>

char *read_text(Arena *a, const char *path) {
    Bytes contents;
    return read_bytes(a, path, &contents, NULL) ? (char *)contents.ptr : NULL;
}

bool write_text(const char *path, const char *text, Err *err) {
    return write_bytes(path, text, strlen(text), err);
}

char *path_folder(Arena *a, const char *path) {
    size_t len = (size_t)(path_name(path) - path);
    bool is_root = len == 1;
    return str_dupn(a, path, len && !is_root ? len - 1 : len);
}
