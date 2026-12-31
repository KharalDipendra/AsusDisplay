#include "dial_view.h"

void dial_take(DialView *v, Event *e) {
    v->is_known = true;
    v->info = e->dial;
    arena_move(&v->arena, &e->arena);
}

void dial_release(DialView *v) {
    arena_release(&v->arena);
}

void dial_find_again(void) {
    request_send((Request){.kind = REQUEST_FIND_DIAL});
}

void dial_choose_mode(DialMode mode) {
    request_send((Request){.kind = REQUEST_DIAL_MODE, .dial_mode = mode});
}

void dial_choose_vibration(bool on) {
    request_send((Request){.kind = REQUEST_DIAL_VIBRATION, .dial_vibration = {.on = on}});
}
