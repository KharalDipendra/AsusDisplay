// What the desktop layers of both systems share: the queue of events for the app, and names for
// shortcuts.
#pragma once
#include "window.h"
#include "base/error.h"

typedef struct {
    Event at[256];
    size_t head, count;
} EventQueue;
void queue_push(EventQueue *q, Event e); // when it is full, new events are lost
bool queue_pop(EventQueue *q, Event *out);
bool queue_have(const EventQueue *q, EventKind kind);

bool fail_shortcut(Err *err, u8 mods, int key,
                   const char *why); // "Ctrl+Alt+K is already used by another program"
