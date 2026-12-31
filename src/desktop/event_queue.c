// The queue of events that wait for the app. It never holds more than the app needs to know.
#include "desktop.h"
#include "base/types.h"

static DesktopEvent *event_at(EventQueue *q, size_t i) {
    return &q->at[(q->head + i) % COUNT(q->at)];
}

static DesktopEvent *last_event(EventQueue *q) {
    return q->count ? event_at(q, q->count - 1) : NULL;
}

// Events that say all there is to know however often they come.
static bool once_is_enough(DesktopEventKind kind) {
    switch (kind) {
    case EV_RESIZE:
    case EV_DISPLAYS:
    case EV_STATE:
    case EV_THEME:
    case EV_PAINT:
    case EV_CLOSE:
    case EV_QUIT: return true;
    default: return false;
    }
}

// Only the latest size and mouse position matter, so an old one makes way. A click must keep the
// position before it.
static DesktopEvent *replaceable(EventQueue *q, DesktopEventKind kind) {
    DesktopEvent *last = last_event(q);
    if (kind == EV_MOUSE_MOVE && last && last->kind == kind) return last;
    if (!once_is_enough(kind)) return NULL;
    for (size_t i = 0; i < q->count; i++)
        if (event_at(q, i)->kind == kind) return event_at(q, i);
    return NULL;
}

// A program that is busy for a while gets hundreds of small turns of a touchpad. They must not fill
// the queue, or the end of a click or a key press would be lost.
static bool joins_last_turn(EventQueue *q, const DesktopEvent *e) {
    DesktopEvent *last = last_event(q);
    bool filling_up = q->count >= COUNT(q->at) / 2;
    if (e->kind != EV_WHEEL || !filling_up || last->kind != EV_WHEEL) return false;
    if (last->wheel.mods != e->wheel.mods) return false;
    last->wheel.dx += e->wheel.dx;
    last->wheel.dy += e->wheel.dy;
    return true;
}

void queue_push(EventQueue *q, DesktopEvent e) {
    DesktopEvent *old = replaceable(q, e.kind);
    if (old) {
        *old = e;
        return;
    }
    if (joins_last_turn(q, &e) || q->count == COUNT(q->at)) return;
    *event_at(q, q->count++) = e;
}

bool queue_pop(EventQueue *q, DesktopEvent *out) {
    if (!q->count) return false;
    *out = q->at[q->head];
    q->head = (q->head + 1) % COUNT(q->at);
    q->count--;
    return true;
}

bool queue_have(const EventQueue *q, DesktopEventKind kind) {
    for (size_t i = 0; i < q->count; i++)
        if (q->at[(q->head + i) % COUNT(q->at)].kind == kind) return true;
    return false;
}
