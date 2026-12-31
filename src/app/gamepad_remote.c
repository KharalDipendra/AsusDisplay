// Turns the buttons of a gamepad into what the monitor's menu should do, on a thread of its own.
#include "gamepad_remote.h"
#include "base/clock.h"
#include "base/thread.h"
#include "service/worker.h"
#include <stdatomic.h>

enum { REPEAT_MS = 200 };

static bool any_direction(const Pad *p) {
    return p->up || p->down || p->left || p->right;
}

static u16 direction_key(const Pad *p) {
    if (p->up) return OSD_UP;
    if (p->down) return OSD_DOWN;
    return p->left ? OSD_LEFT : OSD_RIGHT;
}

size_t pad_step(PadRemote *r, const Pad *now, u64 time_ms, u16 ops[PAD_MAX_OPS]) {
    const Pad before = r->before;
    size_t n = 0;
    r->before = *now;
    if (now->toggle && !before.toggle) {
        r->active = !r->active;
        if (!r->active) r->menu_open = false;
    }
    if (!r->active) return 0;
    if (now->start && !before.start) {
        r->menu_open = !r->menu_open;
        ops[n++] = r->menu_open ? OSD_OPEN : OSD_CLOSE;
    }
    if (now->a && !before.a) ops[n++] = OSD_SELECT;
    if ((now->b && !before.b) || (now->back && !before.back)) ops[n++] = OSD_BACK;
    if (any_direction(now) && (!any_direction(&before) || time_ms - r->moved_at >= REPEAT_MS)) {
        r->moved_at = time_ms;
        ops[n++] = direction_key(now);
    }
    return n;
}

int pad_timeout(const PadRemote *r, u64 time_ms) {
    if (!r->active || !any_direction(&r->before)) return -1;
    u64 passed = time_ms - r->moved_at;
    return passed < REPEAT_MS ? (int)(REPEAT_MS - passed) : 0;
}

// ---- the thread

static struct {
    atomic_bool running;
    Thread thread;
} remote_thread;

static void gamepad_loop(void *unused) {
    (void)unused;
    PadRemote remote = {0};
    Pad pad = {0};
    while (atomic_load(&remote_thread.running)) {
        u16 ops[PAD_MAX_OPS];
        gamepad_wait(&pad, pad_timeout(&remote, now_ms()));
        size_t n = pad_step(&remote, &pad, now_ms(), ops);
        for (size_t i = 0; i < n; i++)
            events_push((WorkerEvent){.kind = WE_OSD_KEY, .number = ops[i]});
    }
}

static void stop(void) {
    atomic_store(&remote_thread.running, false);
    gamepad_interrupt();
    thread_join(remote_thread.thread);
    gamepad_close();
}

void gamepad_enable(bool on) {
    if (on == atomic_load(&remote_thread.running)) return;
    if (!on) {
        stop();
        return;
    }
    if (!gamepad_open()) return;
    atomic_store(&remote_thread.running, true);
    if (thread_start(&remote_thread.thread, gamepad_loop, NULL)) return;
    atomic_store(&remote_thread.running, false);
    gamepad_close();
}
