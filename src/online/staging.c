#include "staging.h"
#include "base/clock.h"
#include "base/file.h"
#include "base/random.h"
#include "base/text.h"

static char *random_name(Arena *a) {
    u64 random;
    if (!random_bytes(&random, sizeof random)) random = now_us();
    return str_fmt(a, "upd-%016llx", (unsigned long long)random);
}

char *stage_make(Arena *a, Err *err) {
    enum { ATTEMPTS = 16 };
    const char *parent = stage_parent(a, err);
    if (!parent) return NULL;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        char *folder = path_join(a, parent, random_name(a));
        switch (stage_make_folder(folder, err)) {
        case FOLDER_MADE: return folder;
        case FOLDER_EXISTS: break;
        case FOLDER_FAILED: fail_context(err, "cannot create %s", folder); return NULL;
        }
    }
    fail(err, "unable to allocate unique staging directory");
    return NULL;
}
