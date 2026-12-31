// The clipboard: whoever copied last owns it and hands the text over on request. We do both sides.
// How it goes is in the "Inter-Client Communication Conventions Manual", under selections.
#include "x11.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/text.h"
#include "base/utf8.h"
#include <poll.h>
#include <stdlib.h>
#include <string.h>

// ---- giving

static bool is_text(u32 target) {
    return target == atom(A_UTF8_STRING) || target == atom(A_TEXT_PLAIN_UTF8)
           || target == atom(A_TEXT_PLAIN) || target == atom(A_TEXT) || target == ATOM_STRING;
}

static void put_targets(u32 requestor, u32 property) {
    const u32 targets[] = {
        atom(A_TARGETS),    atom(A_TIMESTAMP), atom(A_UTF8_STRING), atom(A_TEXT_PLAIN_UTF8),
        atom(A_TEXT_PLAIN), atom(A_TEXT),      ATOM_STRING};
    x_change_property_words(requestor, property, ATOM_ATOM, targets, COUNT(targets));
}

// Puts what is asked for into a property of the window that asks. False when we don't have it.
static bool put_selection(const XSelectionRequestEvent *e, u32 property) {
    const char *owned = x11.clipboard.owned;
    if (!owned || e->selection != atom(A_CLIPBOARD)) return false;
    if (e->target == atom(A_TARGETS)) {
        put_targets(e->requestor, property);
        return true;
    }
    if (e->target == atom(A_TIMESTAMP)) {
        x_change_property_words(e->requestor, property, ATOM_INTEGER, &x11.time, 1);
        return true;
    }
    size_t len = strlen(owned);
    if (!is_text(e->target) || len + X_IMAGE_OVERHEAD > x11.connection.max_request) return false;
    u32 type = e->target == atom(A_TEXT) ? atom(A_UTF8_STRING) : e->target;
    x_change_property_text(e->requestor, property, type, owned, len);
    return true;
}

static void answer_request(const XSelectionRequestEvent *e) {
    // Very old programs leave the property out.
    u32 property = e->property ? e->property : e->target;
    XSelectionEvent answer = {.type = X_SELECTION_NOTIFY,
                              .time = e->time,
                              .requestor = e->requestor,
                              .selection = e->selection,
                              .target = e->target,
                              .property = put_selection(e, property) ? property : 0};
    x_send_event(e->requestor, 0, &answer);
    x_flush();
}

void x11_clipboard_forget(void) {
    free(x11.clipboard.owned);
    x11.clipboard.owned = NULL;
}

void x11_clipboard_set(const char *text) {
    x11_clipboard_forget();
    x11.clipboard.owned = strdup(text);
    x_set_selection_owner(x11.helper_window, atom(A_CLIPBOARD));
    if (x_get_selection_owner(atom(A_CLIPBOARD)) != x11.helper_window) x11_clipboard_forget();
}

// ---- receiving

// The text is in a property of our helper window. A long one comes in parts, each put there after
// we removed the one before; an empty one ends it.
static void take_part(void) {
    enum { LARGEST = 64 << 20 };
    typeof(x11.clipboard.incoming) *in = &x11.clipboard.incoming;
    XProperty p = x_get_property(x11.helper_window, atom(A_CLIP_DATA), true);
    if (p.type == atom(A_INCR)) {
        in->in_parts = true;
        return;
    }
    if (p.len) buf_putn(&in->text, p.data, p.len);
    if (!in->in_parts || !p.len || in->text.len > LARGEST) in->waiting = false;
}

static void owner_answered(const XSelectionEvent *e) {
    typeof(x11.clipboard.incoming) *in = &x11.clipboard.incoming;
    // Not the late answer to an earlier question that we no longer waited for.
    if (!in->waiting || e->selection != atom(A_CLIPBOARD) || e->target != in->target) return;
    if (e->property) {
        take_part();
    } else {
        in->refused = true;
        in->waiting = false;
    }
}

static void property_changed(const XPropertyEvent *e) {
    enum { NEW_VALUE = 0 };
    if (!x11.clipboard.incoming.in_parts || e->state != NEW_VALUE) return;
    if (e->window == x11.helper_window && e->atom == atom(A_CLIP_DATA)) take_part();
}

void x11_clipboard_event(const XEvent *e) {
    switch (x_event_type(e)) {
    case X_SELECTION_CLEAR: x11_clipboard_forget(); break;
    case X_SELECTION_REQUEST: answer_request(&e->selection_request); break;
    case X_SELECTION_NOTIFY: owner_answered(&e->selection); break;
    case X_PROPERTY_NOTIFY: property_changed(&e->property); break;
    default: break;
    }
}

// Handles what the server sends, or waits for that until `deadline`. What it means for the app
// stays in the queue meanwhile, so pump_events(), which returns while there is something in there,
// would not wait.
static void wait_for_server(u64 deadline) {
    x_flush();
    if (x11_handle_events()) return;
    i64 left = (i64)deadline - (i64)now_ms();
    struct pollfd p = {.fd = x11_socket(), .events = POLLIN};
    if (left > 0) poll(&p, 1, (int)left);
}

// Asks the owner for the clipboard in one form and waits, as long as more of it keeps coming.
static bool ask_for(u32 target, Arena *a) {
    enum { PATIENCE_MS = 1000 };
    typeof(x11.clipboard.incoming) *in = &x11.clipboard.incoming;
    *in = (typeof(*in)){.waiting = true, .target = target, .text = {.arena = a}};
    x_convert_selection(x11.helper_window, atom(A_CLIPBOARD), target, atom(A_CLIP_DATA), x11.time);
    size_t had = 0;
    u64 deadline = now_ms() + PATIENCE_MS;
    while (in->waiting && !x11_gone() && now_ms() < deadline) {
        wait_for_server(deadline);
        if (in->text.len != had) deadline = now_ms() + PATIENCE_MS;
        had = in->text.len;
    }
    bool ok = !in->waiting && !in->refused;
    in->waiting = in->in_parts = false;
    return ok;
}

static char *utf8_from_latin1(Arena *a, const Buf *text) {
    Buf out = {.arena = a};
    for (size_t i = 0; i < text->len && text->ptr[i]; i++) {
        char c[4];
        buf_putn(&out, c, (size_t)utf8_put(c, (u8)text->ptr[i]));
    }
    return buf_str(&out);
}

char *x11_clipboard_get(Arena *a) {
    Buf *text = &x11.clipboard.incoming.text;
    if (x11.clipboard.owned) return str_dup(a, x11.clipboard.owned);
    if (ask_for(atom(A_UTF8_STRING), a)) return utf8_clean(a, (const u8 *)buf_str(text), text->len);
    // Only a refusal means that the owner knows no UTF-8.
    if (!x11.clipboard.incoming.refused || !ask_for(ATOM_STRING, a)) return NULL;
    return utf8_from_latin1(a, text);
}
