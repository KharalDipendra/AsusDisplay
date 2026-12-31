// The short message in the corner of the window.
//
// An action that has something to tell the person returns a Notice, and whoever called it hands
// that to app_say(). A view does not know who shows it.
#pragma once
#include "base/error.h"

typedef enum { NOTICE_NOTHING, NOTICE_DONE, NOTICE_ERROR } NoticeKind;

// What the button "Undo" beside it brings back. The view that something was taken from keeps it.
typedef enum {
    UNDO_NOTHING,
    UNDO_DELETED_PROFILE,
    UNDO_SCHEDULE_ENTRY,
    UNDO_PROGRAM_RULE,
    UNDO_SHORTCUTS,
} Undo;

typedef struct {
    NoticeKind kind;
    Undo undo;
    char text[640];
} Notice;

Notice notice_done(const char *fmt, ...) PRINTF(1, 2);
Notice notice_error(const char *fmt, ...) PRINTF(1, 2);
Notice notice_with_undo(Undo undo, const char *fmt, ...) PRINTF(2, 3);

// The one that is shown now. Its kind is NOTICE_NOTHING when there is none.
typedef struct {
    Notice notice;
    u64 until;
} Toast;

void toast_show(Toast *t, const Notice *notice, u64 now);
// Hides it when its time is up. True when that changed something.
bool toast_tick(Toast *t, u64 now);
// UINT64_MAX when there is nothing to wait for.
u64 toast_next_tick(const Toast *t);
