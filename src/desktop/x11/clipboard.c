// The clipboard: whoever copied last owns it and hands the text over on request. We do both sides.
#include "base/buf.h"
#include "base/clock.h"
#include "base/text.h"
#include "base/utf8.h"
#include "desktop/desktop_linux.h"
#include <stdlib.h>
#include <string.h>

static char *owned; // our text while we own the clipboard

// Reading someone else's.
static struct {
    bool waiting, in_parts, failed;
    u32 target;
    Buf text;
} incoming;

enum { WAIT_MS = 1000, LARGEST = 64 << 20 };

// ---- giving

static bool is_text(u32 target) {
    const u32 *atom = desktop.atom;
    return target == atom[A_UTF8_STRING] || target == atom[A_TEXT_PLAIN_UTF8]
           || target == atom[A_TEXT_PLAIN] || target == atom[A_TEXT] || target == ATOM_STRING;
}

static void answer_request(const u8 *p) {
    X11 *x = &desktop.x;
    const u32 *atom = desktop.atom;
    u32 time = get32(p + 4), requestor = get32(p + 12), selection = get32(p + 16),
        target = get32(p + 20), property = get32(p + 24);
    if (!property) property = target; // very old programs leave it out
    if (!owned || selection != atom[A_CLIPBOARD]) {
        property = 0;
    } else if (target == atom[A_TARGETS]) {
        const u32 targets[] = {
            atom[A_TARGETS],    atom[A_TIMESTAMP], atom[A_UTF8_STRING], atom[A_TEXT_PLAIN_UTF8],
            atom[A_TEXT_PLAIN], atom[A_TEXT],      ATOM_STRING};
        x11_set_words(x, requestor, property, ATOM_ATOM, targets, COUNT(targets));
    } else if (target == atom[A_TIMESTAMP]) {
        x11_set_words(x, requestor, property, 19 /* INTEGER */, &desktop.time, 1);
    } else if (is_text(target)) {
        size_t len = strlen(owned);
        u32 type = target == atom[A_TEXT] ? atom[A_UTF8_STRING] : target;
        if (len + 64 > x->max_request)
            property = 0;
        else
            x11_set_property(x, requestor, property, type, 8, owned, len);
    } else {
        property = 0;
    }
    x11_call(x, X_SEND_EVENT, 0, requestor, 0, X_SELECTION_NOTIFY, time, requestor, selection,
             target, property, 0, 0);
    x11_flush(x);
}

void x_clipboard_set(const char *text) {
    X11 *x = &desktop.x;
    free(owned);
    owned = strdup(text);
    x11_call(x, X_SET_SELECTION_OWNER, 0, desktop.helper, desktop.atom[A_CLIPBOARD], 0);
    const u8 *r = x11_reply(x, x11_call(x, X_GET_SELECTION_OWNER, 0, desktop.atom[A_CLIPBOARD]),
                            NULL);
    if (r && get32(r + 8) == desktop.helper) return;
    free(owned);
    owned = NULL;
}

void x_clipboard_stop(void) {
    free(owned);
    owned = NULL;
}

// ---- receiving

// The text is in a property of our helper window. A long one comes in parts, each put there after
// we removed the one before.
static void take_part(void) {
    X11Property p = x11_get_property(&desktop.x, desktop.helper, desktop.atom[A_CLIP_DATA], true);
    if (p.type == desktop.atom[A_INCR]) {
        incoming.in_parts = true;
        return;
    }
    if (p.len) buf_putn(&incoming.text, p.data, p.len);
    if (!incoming.in_parts || !p.len || incoming.text.len > LARGEST) incoming.waiting = false;
}

void x_clipboard_event(const u8 *p) {
    enum { NEW_VALUE = 0 };
    switch (p[0] & 0x7F) {
    case X_SELECTION_CLEAR: return x_clipboard_stop();
    case X_SELECTION_REQUEST: return answer_request(p);
    case X_SELECTION_NOTIFY:
        // Not the late answer to an earlier question that we no longer waited for.
        if (!incoming.waiting || get32(p + 12) != desktop.atom[A_CLIPBOARD]
            || get32(p + 16) != incoming.target)
            return;
        if (get32(p + 20)) return take_part();
        incoming.failed = true;
        incoming.waiting = false;
        return;
    case X_PROPERTY_NOTIFY:
        if (incoming.in_parts && get32(p + 4) == desktop.helper
            && get32(p + 8) == desktop.atom[A_CLIP_DATA] && p[16] == NEW_VALUE)
            take_part();
        return;
    default: return;
    }
}

static bool ask_for(u32 target, Arena *a) {
    incoming = (typeof(incoming)){.waiting = true, .target = target, .text = {.arena = a}};
    X11 *x = &desktop.x;
    x11_call(x, X_CONVERT_SELECTION, 0, desktop.helper, desktop.atom[A_CLIPBOARD], target,
             desktop.atom[A_CLIP_DATA], desktop.time);
    size_t had = 0;
    for (u64 deadline = now_ms() + WAIT_MS; incoming.waiting && !x->dead;) {
        u64 now = now_ms();
        if (now >= deadline) break;
        pump_events((int)(deadline - now));
        if (incoming.text.len != had) deadline = now_ms() + WAIT_MS; // as long as more keeps coming
        had = incoming.text.len;
    }
    bool ok = !incoming.waiting && !incoming.failed;
    incoming.waiting = incoming.in_parts = false;
    return ok;
}

char *x_clipboard_get(Arena *a) {
    if (owned) return str_dup(a, owned);
    if (ask_for(desktop.atom[A_UTF8_STRING], a))
        return utf8_clean(a, (const u8 *)buf_str(&incoming.text), incoming.text.len);
    if (!incoming.failed || !ask_for(ATOM_STRING, a))
        return NULL;         // only a refusal means that it knows no UTF-8
    Buf text = {.arena = a}; // Latin-1
    for (size_t i = 0; i < incoming.text.len && incoming.text.ptr[i]; i++) {
        char c[4];
        buf_putn(&text, c, (size_t)utf8_put(c, (u8)incoming.text.ptr[i]));
    }
    return buf_str(&text);
}
