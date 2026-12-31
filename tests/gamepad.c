// A gamepad as the remote control of the monitor's menu.
#include "desk_stand_in.h"
#include "app/gamepad_remote.h"

// ---- a gamepad

static struct {
    Mutex lock;
    Cond changed;
    Pad pad;
    bool is_new, is_interrupted, is_open, is_missing;
} fake = {.lock = MUTEX_INIT, .changed = COND_INIT};

bool gamepad_open(void) {
    if (fake.is_missing) return false;
    CHECK(!fake.is_open);
    fake.is_open = true;
    fake.is_interrupted = false;
    return true;
}
void gamepad_close(void) {
    CHECK(fake.is_open);
    fake.is_open = false;
}
void gamepad_interrupt(void) {
    mutex_lock(&fake.lock);
    fake.is_interrupted = true;
    cond_signal(&fake.changed);
    mutex_unlock(&fake.lock);
}
void gamepad_wait(Pad *pad, int timeout_ms) {
    mutex_lock(&fake.lock);
    if (!fake.is_new && !fake.is_interrupted && timeout_ms)
        cond_wait(&fake.changed, &fake.lock, timeout_ms < 0 ? 0 : (u32)timeout_ms);
    fake.is_new = false;
    *pad = fake.pad;
    mutex_unlock(&fake.lock);
}
// Returns when the thread has seen it.
static void press(Pad pad) {
    mutex_lock(&fake.lock);
    fake.pad = pad;
    fake.is_new = true;
    cond_signal(&fake.changed);
    mutex_unlock(&fake.lock);
    for (bool is_seen = false; !is_seen; sleep_ms(1)) {
        mutex_lock(&fake.lock);
        is_seen = !fake.is_new;
        mutex_unlock(&fake.lock);
    }
}

// ---- what the buttons mean

enum { NOTHING = -1 };
static void check_step(PadRemote *r, Pad pad, u64 time_ms, int want) {
    PadPresses presses = pad_step(r, &pad, time_ms);
    CHECK(!presses.menu && presses.key_count == (want != NOTHING));
    CHECK(!presses.key_count || (int)presses.keys[0] == want);
}
static void check_start(PadRemote *r, u64 time_ms) {
    PadPresses presses = pad_step(r, &(Pad){.start = true}, time_ms);
    CHECK(presses.menu && !presses.key_count);
    presses = pad_step(r, &(Pad){.start = true}, time_ms + 1);
    CHECK(!presses.menu && !presses.key_count);
}

static void test_buttons(void) {
    static const struct {
        Pad pad;
        MenuKey key;
    } PRESSES[] = {
        {{.up = true}, MENU_UP},       {{.a = true}, MENU_ENTER},   {{.b = true}, MENU_BACK},
        {{.back = true}, MENU_BACK},   {{.down = true}, MENU_DOWN}, {{.left = true}, MENU_LEFT},
        {{.right = true}, MENU_RIGHT},
    };
    PadRemote r = {0};
    u64 now = 1000;
    check_step(&r, (Pad){.a = true}, now, NOTHING);
    CHECK(!r.is_active);
    check_step(&r, (Pad){.toggle = true}, now, NOTHING);
    CHECK(r.is_active);
    for (size_t i = 0; i < COUNT(PRESSES); i++) {
        check_step(&r, PRESSES[i].pad, now += 10, (int)PRESSES[i].key);
        check_step(&r, (Pad){0}, now += 10, NOTHING);
    }
    CHECK(pad_timeout(&r, now) == -1);

    // A direction that is held counts once more every 200 ms.
    check_step(&r, (Pad){.up = true}, now, MENU_UP);
    CHECK(pad_timeout(&r, now + 50) == 150 && pad_timeout(&r, now + 500) == 0);
    check_step(&r, (Pad){.up = true}, now + 199, NOTHING);
    check_step(&r, (Pad){.up = true}, now + 200, MENU_UP);
    check_step(&r, (Pad){0}, now + 210, NOTHING);

    check_start(&r, now + 220);
    check_step(&r, (Pad){.toggle = true}, now + 230, NOTHING);
    CHECK(!r.is_active);
    check_step(&r, (Pad){.start = true}, now + 240, NOTHING);

    PadPresses all = pad_step(&(PadRemote){.is_active = true},
                              &(Pad){.start = true, .a = true, .b = true, .up = true}, now);
    CHECK(all.menu && all.key_count == 3);
}

// ---- the thread, which sends requests to the service

u32 request_send(Request r) {
    if (r.kind == REQUEST_TOGGLE_MENU)
        note("toggle menu");
    else
        note("menu key %d", r.kind == REQUEST_MENU_KEY ? (int)r.menu_key : -1);
    return 1;
}

static void test_thread(void) {
    Arena t = {0};
    fake.is_missing = true;
    gamepad_enable(true);
    CHECK(!fake.is_open);
    fake.is_missing = false;
    for (int i = 0; i < 3; i++) {
        gamepad_enable(true);
        gamepad_enable(true);
        press((Pad){.a = true});
        press((Pad){.toggle = true});
        press((Pad){.start = true});
        press((Pad){.a = true});
        CHECK_TEXT(take_notes_with(&t, "6"), "toggle menu; menu key 6; ");
        gamepad_enable(false);
        gamepad_enable(false);
        CHECK(!fake.is_open);
        fake.pad = (Pad){0};
    }
    arena_release(&t);
}

int main(void) {
    test_buttons();
    test_thread();
    forget_notes();
    return failures != 0;
}
