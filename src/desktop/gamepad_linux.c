// Reads the first gamepad that the kernel offers as /dev/input/js0 to js3.
#include "gamepad.h"
#include <fcntl.h>
#include <linux/joystick.h>
#include <poll.h>
#include <stdio.h>
#include <sys/eventfd.h>
#include <unistd.h>

// The kernel numbers the parts of a pad the way the Xbox driver does.
enum { BUTTON_A, BUTTON_B, BUTTON_LEFT_BUMPER = 4, BUTTON_RIGHT_BUMPER, BUTTON_BACK, BUTTON_START };
enum {
    AXIS_STICK_X,
    AXIS_STICK_Y,
    AXIS_LEFT_TRIGGER,
    AXIS_RIGHT_TRIGGER = 5,
    AXIS_CROSS_X,
    AXIS_CROSS_Y,
};
// How far an axis, which goes to 32767, must be moved to count.
enum { PUSHED = 16000 };

// gamepad_interrupt() is called from another thread without saying which wait it means, so what it
// writes to has its place here.
static struct {
    int wake_fd;
    // -1 while no pad is plugged in.
    int pad_fd;
    bool left_bumper, right_bumper, left_trigger, right_trigger;
} gamepad = {.wake_fd = -1, .pad_fd = -1};

static void drop_pad(void) {
    if (gamepad.pad_fd >= 0) close(gamepad.pad_fd);
    gamepad.pad_fd = -1;
    gamepad.left_bumper = gamepad.right_bumper = false;
    gamepad.left_trigger = gamepad.right_trigger = false;
}

static void find_pad(void) {
    enum { MOST_PADS = 4 };
    for (int i = 0; i < MOST_PADS && gamepad.pad_fd < 0; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/js%d", i);
        gamepad.pad_fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    }
}

static void use_button(Pad *pad, u8 number, bool down) {
    switch (number) {
    case BUTTON_A: pad->a = down; break;
    case BUTTON_B: pad->b = down; break;
    case BUTTON_LEFT_BUMPER: gamepad.left_bumper = down; break;
    case BUTTON_RIGHT_BUMPER: gamepad.right_bumper = down; break;
    case BUTTON_BACK: pad->back = down; break;
    case BUTTON_START: pad->start = down; break;
    default: break;
    }
}

static void use_axis(Pad *pad, u8 number, i16 value) {
    bool low = value < -PUSHED;
    bool high = value > PUSHED;
    switch (number) {
    case AXIS_STICK_X:
    case AXIS_CROSS_X:
        pad->left = low;
        pad->right = high;
        break;
    case AXIS_STICK_Y:
    case AXIS_CROSS_Y:
        pad->up = low;
        pad->down = high;
        break;
    case AXIS_LEFT_TRIGGER: gamepad.left_trigger = high; break;
    case AXIS_RIGHT_TRIGGER: gamepad.right_trigger = high; break;
    default: break;
    }
}

// Takes one event, so that a quick press and release are both seen.
static void read_pad(Pad *pad) {
    struct js_event e;
    ssize_t n = read(gamepad.pad_fd, &e, sizeof e);
    // Nothing after all; a pad that is gone also reports POLLHUP or POLLERR.
    if (n < 0) return;
    if (n != sizeof e) {
        drop_pad();
        *pad = (Pad){0};
        return;
    }
    if (e.type == JS_EVENT_BUTTON) use_button(pad, e.number, e.value != 0);
    if (e.type == JS_EVENT_AXIS) use_axis(pad, e.number, e.value);
    pad->toggle = gamepad.left_bumper && gamepad.right_bumper && gamepad.left_trigger
                  && gamepad.right_trigger;
}

bool gamepad_open(void) {
    gamepad.wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    return gamepad.wake_fd >= 0;
}

void gamepad_wait(Pad *pad, int timeout_ms) {
    enum { LOOK_AGAIN_MS = 1000 };
    if (gamepad.pad_fd < 0) find_pad();
    if (gamepad.pad_fd < 0) timeout_ms = LOOK_AGAIN_MS;
    struct pollfd fds[] = {{.fd = gamepad.wake_fd, .events = POLLIN},
                           {.fd = gamepad.pad_fd, .events = POLLIN}};
    if (poll(fds, COUNT(fds), timeout_ms) <= 0) return;
    if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
        drop_pad();
        *pad = (Pad){0};
    } else if (fds[1].revents) {
        read_pad(pad);
    }
}

void gamepad_interrupt(void) {
    u64 one = 1;
    // Can only fail when it is set already.
    if (write(gamepad.wake_fd, &one, sizeof one) < 0) return;
}

void gamepad_close(void) {
    drop_pad();
    close(gamepad.wake_fd);
    gamepad.wake_fd = -1;
}
