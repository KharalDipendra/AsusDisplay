// See gamepad_remote.h.
#include "gamepad_remote.h"
#include "base/clock.h"
#include "base/thread.h"
#include "service/channel.h"
#include <stdatomic.h>

// ---- what the buttons mean

enum { REPEAT_MS = 200 };

static bool any_direction(const Pad *p) {
    return p->up || p->down || p->left || p->right;
}

static MenuKey direction_key(const Pad *p) {
    if (p->up) return MENU_UP;
    if (p->down) return MENU_DOWN;
    return p->left ? MENU_LEFT : MENU_RIGHT;
}

static void press_key(PadPresses *presses, MenuKey key) {
    presses->keys[presses->key_count++] = key;
}

PadPresses pad_step(PadRemote *r, const Pad *now, u64 time_ms) {
    const Pad before = r->before;
    PadPresses presses = {0};
    r->before = *now;
    if (now->toggle && !before.toggle) r->is_active = !r->is_active;
    if (!r->is_active) return presses;
    presses.menu = now->start && !before.start;
    if (now->a && !before.a) press_key(&presses, MENU_ENTER);
    if ((now->b && !before.b) || (now->back && !before.back)) press_key(&presses, MENU_BACK);
    if (any_direction(now) && (!any_direction(&before) || time_ms - r->moved_at >= REPEAT_MS)) {
        r->moved_at = time_ms;
        press_key(&presses, direction_key(now));
    }
    return presses;
}

int pad_timeout(const PadRemote *r, u64 time_ms) {
    if (!r->is_active || !any_direction(&r->before)) return -1;
    u64 passed = time_ms - r->moved_at;
    return passed < REPEAT_MS ? (int)(REPEAT_MS - passed) : 0;
}

// ---- the thread

// There is one, as there is one gamepad.
static struct {
    atomic_bool is_running;
    Thread thread;
} remote;

static void pass_on(const PadPresses *presses) {
    if (presses->menu) request_send((Request){.kind = REQUEST_TOGGLE_MENU});
    for (size_t i = 0; i < presses->key_count; i++)
        request_send((Request){.kind = REQUEST_MENU_KEY, .menu_key = presses->keys[i]});
}

static void follow_gamepad(void *unused) {
    (void)unused;
    PadRemote state = {0};
    Pad pad = {0};
    while (atomic_load(&remote.is_running)) {
        gamepad_wait(&pad, pad_timeout(&state, now_ms()));
        PadPresses presses = pad_step(&state, &pad, now_ms());
        pass_on(&presses);
    }
}

static void start(void) {
    if (!gamepad_open()) return;
    atomic_store(&remote.is_running, true);
    if (thread_start(&remote.thread, follow_gamepad, NULL)) return;
    atomic_store(&remote.is_running, false);
    gamepad_close();
}

static void stop(void) {
    atomic_store(&remote.is_running, false);
    gamepad_interrupt();
    thread_join(remote.thread);
    gamepad_close();
}

void gamepad_enable(bool on) {
    if (on == atomic_load(&remote.is_running)) return;
    if (on)
        start();
    else
        stop();
}
