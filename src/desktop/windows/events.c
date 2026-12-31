// The events that wait for the app. The window thread puts them in, the main thread takes them out.
#include "windows_desktop.h"
#include "base/clock.h"
#include "base/thread.h"

void push_event(DesktopEvent e) {
    Mailbox *box = &desktop.mailbox;
    mutex_lock(&box->lock);
    queue_push(&box->queue, e);
    cond_signal(&box->news);
    mutex_unlock(&box->lock);
}

void desktop_wake(void) {
    Mailbox *box = &desktop.mailbox;
    mutex_lock(&box->lock);
    box->woken = true;
    cond_signal(&box->news);
    mutex_unlock(&box->lock);
}

static DesktopEvent take_event(Mailbox *box, int timeout_ms) {
    DesktopEvent e = {.kind = EV_NONE};
    u64 end = now_ms() + (u64)MAX(timeout_ms, 0);
    mutex_lock(&box->lock);
    while (!queue_pop(&box->queue, &e) && !box->woken) {
        u64 now = now_ms();
        if (timeout_ms >= 0 && now >= end) break;
        cond_wait(&box->news, &box->lock, timeout_ms < 0 ? 0 : (u32)(end - now));
    }
    if (e.kind == EV_NONE) box->woken = false;
    mutex_unlock(&box->lock);
    return e;
}

bool desktop_next_event(DesktopEvent *out, int timeout_ms) {
    *out = take_event(&desktop.mailbox, timeout_ms);
    if (out->kind == EV_RESIZE)
        window_take_size(&desktop.window, out->resize.width, out->resize.height, out->resize.scale);
    if (out->kind == EV_DIALOG) dialog_handed_out();
    return true;
}
