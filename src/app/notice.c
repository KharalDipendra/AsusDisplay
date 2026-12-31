#include "notice.h"
#include "base/buf.h"
#include "base/text.h"

// A text that is too long is cut between two characters.
static Notice notice(NoticeKind kind, Undo undo, const char *fmt, va_list args) {
    Notice n = {.kind = kind, .undo = undo};
    Arena t = {0};
    Buf text = {.arena = &t};
    buf_vfmt(&text, fmt, args);
    copy_text(n.text, sizeof n.text, buf_str(&text));
    arena_release(&t);
    return n;
}

Notice notice_done(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Notice n = notice(NOTICE_DONE, UNDO_NOTHING, fmt, args);
    va_end(args);
    return n;
}

Notice notice_error(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Notice n = notice(NOTICE_ERROR, UNDO_NOTHING, fmt, args);
    va_end(args);
    return n;
}

Notice notice_with_undo(Undo undo, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Notice n = notice(NOTICE_DONE, undo, fmt, args);
    va_end(args);
    return n;
}

// ---- while it is shown

void toast_show(Toast *t, const Notice *notice, u64 now) {
    // Errors take longer to read, and Undo needs time to decide.
    enum { SHORT_MS = 4000, LONG_MS = 8000 };
    bool takes_longer = notice->kind == NOTICE_ERROR || notice->undo;
    t->notice = *notice;
    t->until = now + (takes_longer ? LONG_MS : SHORT_MS);
}

bool toast_tick(Toast *t, u64 now) {
    if (!t->notice.kind || now < t->until) return false;
    *t = (Toast){0};
    return true;
}

u64 toast_next_tick(const Toast *t) {
    return t->notice.kind ? t->until : UINT64_MAX;
}
