// Reads the first gamepad the kernel offers as /dev/input/js0 to js3.
#include "gamepad.h"
#include <fcntl.h>
#include <linux/joystick.h>
#include <poll.h>
#include <stdio.h>
#include <sys/eventfd.h>
#include <unistd.h>

enum { LOOK_AGAIN_MS = 1000, STICK_PUSHED = 16000 };

static int wake_fd = -1, pad_fd = -1;
static bool left_bumper, right_bumper, left_trigger, right_trigger;

static void drop_pad(Pad *pad) {
    if (pad_fd >= 0) close(pad_fd);
    pad_fd = -1;
    left_bumper = right_bumper = left_trigger = right_trigger = false;
    *pad = (Pad){0};
}

static void find_pad(void) {
    for (int i = 0; i < 4 && pad_fd < 0; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/js%d", i);
        pad_fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    }
}

static void use_button(Pad *pad, u8 number, bool down) {
    switch (number) {
    case 0: pad->a = down; break;
    case 1: pad->b = down; break;
    case 4: left_bumper = down; break;
    case 5: right_bumper = down; break;
    case 6: pad->back = down; break;
    case 7: pad->start = down; break;
    default: break;
    }
}
static void use_axis(Pad *pad, u8 number, i16 value) {
    bool low = value<-STICK_PUSHED, high = value> STICK_PUSHED;
    switch (number) {
    case 0:
    case 6:
        pad->left = low;
        pad->right = high;
        break;
    case 1:
    case 7:
        pad->up = low;
        pad->down = high;
        break;
    case 2: left_trigger = high; break;
    case 5: right_trigger = high; break;
    default: break;
    }
}

// Takes one event, so that a quick press and release are both seen.
static void read_pad(Pad *pad) {
    struct js_event e;
    ssize_t n = read(pad_fd, &e, sizeof e);
    if (n < 0) return; // nothing after all; a pad that is gone also reports POLLHUP or POLLERR
    if (n != sizeof e)
        drop_pad(pad);
    else if (e.type == JS_EVENT_BUTTON)
        use_button(pad, e.number, e.value != 0);
    else if (e.type == JS_EVENT_AXIS)
        use_axis(pad, e.number, e.value);
    pad->toggle = left_bumper && right_bumper && left_trigger && right_trigger;
}

bool gamepad_open(void) {
    wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    return wake_fd >= 0;
}

void gamepad_wait(Pad *pad, int timeout_ms) {
    if (pad_fd < 0) find_pad();
    if (pad_fd < 0) timeout_ms = LOOK_AGAIN_MS;
    struct pollfd fds[] = {{.fd = wake_fd, .events = POLLIN}, {.fd = pad_fd, .events = POLLIN}};
    if (poll(fds, COUNT(fds), timeout_ms) <= 0) return;
    if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL))
        drop_pad(pad);
    else if (fds[1].revents)
        read_pad(pad);
}

void gamepad_interrupt(void) {
    u64 one = 1;
    ssize_t written = write(wake_fd, &one, sizeof one);
    (void)written; // can only fail when it is set already
}

void gamepad_close(void) {
    Pad unused;
    drop_pad(&unused);
    close(wake_fd);
    wake_fd = -1;
}
