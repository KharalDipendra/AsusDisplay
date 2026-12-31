#include "process.h"
#include "text.h"
#include "utf8.h"
#include <string.h>

// Tools such as gsettings answer at once. One that hangs must not take the app with it.
enum { COMMAND_LIMIT_MS = 15000 };

char *run_command(Arena *a, const char *const *argv) {
    ProcResult result = proc_run(a, argv, COMMAND_LIMIT_MS);
    if (result.code != 0) return NULL;
    return str_trim(a, utf8_clean(a, (const u8 *)result.out, strlen(result.out)));
}
