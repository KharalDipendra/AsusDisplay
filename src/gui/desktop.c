#include "desktop.h"
#include <stdio.h>

// ---------------------------------------------------------------- the queue

static Event *event_at(EventQueue *q, size_t i) { return &q->at[(q->head + i) % COUNT(q->at)]; }

// Only the latest size and mouse position matter, so an old one makes way. A click must keep the position before it.
static Event *replaceable(EventQueue *q, EventKind kind) {
    if (kind == EV_MOUSE_MOVE && q->count && event_at(q, q->count - 1)->kind == kind) return event_at(q, q->count - 1);
    if (kind != EV_RESIZE && kind != EV_DISPLAYS) return NULL;
    for (size_t i = 0; i < q->count; i++) if (event_at(q, i)->kind == kind) return event_at(q, i);
    return NULL;
}

void queue_push(EventQueue *q, Event e) {
    Event *old = replaceable(q, e.kind);
    if (old) *old = e;
    else if (q->count < COUNT(q->at)) *event_at(q, q->count++) = e;
}

bool queue_pop(EventQueue *q, Event *out) {
    if (!q->count) return false;
    *out = q->at[q->head];
    q->head = (q->head + 1) % COUNT(q->at);
    q->count--;
    return true;
}

bool queue_have(const EventQueue *q, EventKind kind) {
    for (size_t i = 0; i < q->count; i++) if (q->at[(q->head + i) % COUNT(q->at)].kind == kind) return true;
    return false;
}

// ---------------------------------------------------------------- shortcuts

static void key_name(int key, char out[16]) {
    static const char *const names[] = {"Enter", "Escape", "Tab", "Backspace", "Delete", "Insert", "Up", "Down", "Left", "Right", "Home", "End",
                                        "Page Up", "Page Down"};
    if (key >= KEY_F1 && key <= KEY_F12) snprintf(out, 16, "F%d", key - KEY_F1 + 1);
    else if (key >= KEY_ENTER && key < KEY_F1) copy_text(out, 16, names[key - KEY_ENTER]);
    else if (key == KEY_SPACE) copy_text(out, 16, "Space");
    else snprintf(out, 16, "%c", key);
}

bool fail_shortcut(Err *err, u8 mods, int key, const char *why) {
#ifdef _WIN32
    const char *super = "Win+";
#else
    const char *super = "Super+";
#endif
    char name[16];
    key_name(key, name);
    return fail(err, "%s%s%s%s%s %s", mods & MOD_CTRL ? "Ctrl+" : "", mods & MOD_ALT ? "Alt+" : "", mods & MOD_SHIFT ? "Shift+" : "",
                mods & MOD_SUPER ? super : "", name, why);
}
