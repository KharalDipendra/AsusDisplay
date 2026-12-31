// The window's pixels. Best case: memory shared with the display server through a file descriptor.
// Failing that, a System V segment; failing that too, as over a network, the pixels travel through
// the socket.
#include "base/types.h"
#include "desktop/desktop_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <unistd.h>

enum {
    SHM_QUERY_VERSION = 0,
    SHM_ATTACH = 1,
    SHM_DETACH = 2,
    SHM_PUT_IMAGE = 3,
    SHM_ATTACH_FD = 6
};
enum { GRAIN = 64 };

static bool share_file(Picture *p) {
    X11 *x = &desktop.x;
    const u8 *r = x11_reply(x, x11_call(x, desktop.shm.major, SHM_QUERY_VERSION), NULL);
    if (!r || (get16(r + 8) == 1 && get16(r + 10) < 2)) return false;
    int fd = memfd_create("asusdisplay-window", MFD_CLOEXEC);
    if (fd < 0) return false;
    void *memory = ftruncate(fd, (off_t)p->bytes)
                       ? MAP_FAILED
                       : mmap(NULL, p->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    bool ok = memory != MAP_FAILED;
    if (ok) {
        p->segment = x11_new_id(x);
        u32 request = x11_call(x, desktop.shm.major, SHM_ATTACH_FD, p->segment, true);
        x11_send_fd(x, fd);
        ok = x11_succeeded(x, request);
        if (!ok) munmap(memory, p->bytes);
    }
    close(fd);
    if (ok) {
        p->pixels = memory;
        p->mapped_file = true;
    }
    return ok;
}

static bool share_segment(Picture *p) {
    X11 *x = &desktop.x;
    int id = shmget(IPC_PRIVATE, p->bytes, IPC_CREAT | 0600);
    if (id < 0) return false;
    void *memory = shmat(id, NULL, 0);
    bool ok = memory != (void *)-1;
    if (ok) {
        p->segment = x11_new_id(x);
        ok = x11_succeeded(x,
                           x11_call(x, desktop.shm.major, SHM_ATTACH, p->segment, (u32)id, true));
        if (!ok) shmdt(memory);
    }
    shmctl(id, IPC_RMID, NULL); // it goes away by itself once both sides let go
    if (ok) p->pixels = memory;
    return ok;
}

void picture_free(Picture *p) {
    if (p->segment) {
        x11_call(&desktop.x, desktop.shm.major, SHM_DETACH, p->segment);
        if (p->mapped_file)
            munmap(p->pixels, p->bytes);
        else
            shmdt(p->pixels);
    } else {
        free(p->pixels);
    }
    *p = (Picture){0};
}

static int round_up(int n) {
    return (n + GRAIN - 1) / GRAIN * GRAIN;
}

void picture_resize(Picture *p, int width, int height) {
    bool share = desktop.x.local && desktop.shm.major;
    // Shared memory is a little larger than needed, so that dragging an edge does not make a new
    // one for every pixel.
    int stride = share ? round_up(width) : width, rows = share ? round_up(height) : height;
    size_t bytes = (size_t)stride * (size_t)rows * 4;
    if (p->segment && p->bytes >= bytes && p->bytes / 4 <= bytes) {
        x11_wait_done(&desktop.x, p->last_present);
    } else {
        picture_free(p);
        p->bytes = bytes;
        if (!share || (!share_file(p) && !share_segment(p))) {
            p->segment = 0;
            p->pixels = calloc(1, bytes);
            if (!p->pixels) {
                fputs("asusdisplay: out of memory\n", stderr);
                abort();
            }
        }
    }
    p->width = width;
    p->height = height;
    p->stride = p->segment ? stride : width;
}

// Through the socket, in pieces that the server accepts.
static void put_rect(const Picture *p, u32 window, u32 gc, int depth, Rect r) {
    X11 *x = &desktop.x;
    size_t row = (size_t)r.w * 4;
    int most = (int)MAX(MIN(x->max_request, (size_t)256 * 1024) / row, (size_t)2) - 1;
    bool whole_rows = r.w == p->stride;
    u8 *copy = whole_rows ? NULL : malloc(row * (size_t)MIN(most, r.h));
    if (!whole_rows && !copy) return;
    for (int y = r.y, rows; y < r.y + r.h; y += rows) {
        rows = MIN(most, r.y + r.h - y);
        const u32 *from = p->pixels + (size_t)y * (size_t)p->stride + r.x;
        for (int i = 0; copy && i < rows; i++)
            memcpy(copy + (size_t)i * row, from + (size_t)i * (size_t)p->stride, row);
        x11_send(x, X_PUT_IMAGE, X_Z_PIXMAP,
                 X11_WORDS(window, gc, x11_pair(r.w, rows), x11_pair(r.x, y), (u32)depth << 8),
                 copy ? (const void *)copy : from, row * (size_t)rows);
    }
    free(copy);
}

void picture_present(Picture *p, u32 window, u32 gc, int depth, const Rect *changed, size_t count) {
    X11 *x = &desktop.x;
    const Rect all = {0, 0, p->width, p->height};
    if (!count) {
        changed = &all;
        count = 1;
    }
    for (size_t i = 0; i < count; i++) {
        int left = MAX(changed[i].x, 0), top = MAX(changed[i].y, 0);
        int right = MIN(changed[i].x + changed[i].w, p->width),
            bottom = MIN(changed[i].y + changed[i].h, p->height);
        if (left >= right || top >= bottom) continue;
        if (!p->segment) {
            put_rect(p, window, gc, depth, (Rect){left, top, right - left, bottom - top});
            continue;
        }
        u32 at = x11_pair(left, top);
        x11_call(x, desktop.shm.major, SHM_PUT_IMAGE, window, gc, x11_pair(p->stride, p->height),
                 at, x11_pair(right - left, bottom - top), at, (u32)depth | X_Z_PIXMAP << 8,
                 p->segment, 0);
    }
    if (p->segment)
        p->last_present = x11_ping(x); // its answer means that the server has read the pixels
    x11_flush(x);
}
