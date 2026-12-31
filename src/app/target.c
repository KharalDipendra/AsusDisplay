#include "target.h"
#include "base/number.h"
#include "base/text.h"
#include <string.h>

bool target_store(Arena *arena, const Target *t, TargetKind value_kind, const char **profile,
                  i32 *value) {
    if (!t) return false;
    if (t->kind == value_kind) {
        *value = t->value;
        return true;
    }
    if (t->kind != TARGET_PROFILE || str_empty(t->profile)) return false;
    *profile = str_dup(arena, t->profile);
    return true;
}

u64 number_in_id(const char *id) {
    const char *dash = id ? strrchr(id, '-') : NULL;
    const char *digits = dash ? dash + 1 : id;
    i64 number;
    if (!digits || !is_digit((u8)*digits) || !parse_number(digits, &number)) return 0;
    return (u64)number;
}
