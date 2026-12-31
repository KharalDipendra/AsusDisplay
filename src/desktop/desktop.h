// What the Linux and the Windows side of the desktop share: the queue of events for the app, and
// what a shortcut is called.
#pragma once
#include "tray.h"
#include "window.h"
#include "base/error.h"

typedef struct {
    DesktopEvent at[256];
    size_t head, count;
} EventQueue;
// When the queue is full, new events are lost.
void queue_push(EventQueue *q, DesktopEvent e);
bool queue_pop(EventQueue *q, DesktopEvent *out);
bool queue_have(const EventQueue *q, DesktopEventKind kind);

// Puts "Ctrl+Alt+K is already used by another program" into `err`; `why` is the part after the
// name.
bool fail_shortcut(Err *err, u8 mods, int key, const char *why);
