// The part of the gamepad remote that is the same everywhere: buttons to menu actions, and the thread. See gamepad.h.
#include "gamepad.h"
#include "worker.h"
#include <stdatomic.h>

enum { REPEAT_MS = 200 };
enum { OP_CLOSE = 0, OP_OPEN = 1, OP_UP = 2, OP_DOWN = 3, OP_RIGHT = 4, OP_LEFT = 5, OP_SELECT = 6, OP_BACK = 7 };

static bool any_direction(const Pad *p) { return p->up || p->down || p->left || p->right; }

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
        ops[n++] = r->menu_open ? OP_OPEN : OP_CLOSE;
    }
    if (now->a && !before.a) ops[n++] = OP_SELECT;
    if ((now->b && !before.b) || (now->back && !before.back)) ops[n++] = OP_BACK;
    if (any_direction(now) && (!any_direction(&before) || time_ms - r->moved_at >= REPEAT_MS)) {
        r->moved_at = time_ms;
        ops[n++] = now->up ? OP_UP : now->down ? OP_DOWN : now->left ? OP_LEFT : OP_RIGHT;
    }
    return n;
}

int pad_timeout(const PadRemote *r, u64 time_ms) {
    if (!r->active || !any_direction(&r->before)) return -1;
    u64 passed = time_ms - r->moved_at;
    return passed < REPEAT_MS ? (int)(REPEAT_MS - passed) : 0;
}

// ---------------------------------------------------------------- the thread

static atomic_bool running;
static Thread thread;

static void gamepad_loop(void *unused) {
    (void)unused;
    PadRemote remote = {0};
    Pad pad = {0};
    while (atomic_load(&running)) {
        u16 ops[PAD_MAX_OPS];
        gamepad_wait(&pad, pad_timeout(&remote, now_ms()));
        size_t n = pad_step(&remote, &pad, now_ms(), ops);
        for (size_t i = 0; i < n; i++) events_push((WorkerEvent){.kind = WE_OSD_KEY, .number = ops[i]});
    }
}

static void stop(void) {
    atomic_store(&running, false);
    gamepad_interrupt();
    thread_join(thread);
    gamepad_close();
}

void gamepad_enable(bool on) {
    if (on == atomic_load(&running)) return;
    if (!on) {
        stop();
        return;
    }
    if (!gamepad_open()) return;
    atomic_store(&running, true);
    if (thread_start(&thread, gamepad_loop, NULL)) return;
    atomic_store(&running, false);
    gamepad_close();
}
