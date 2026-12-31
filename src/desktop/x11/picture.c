// The window's pixels. Best case: memory shared with the display server through a file descriptor.
// Failing that, a System V segment; failing that too, as over a network, the pixels travel through
// the socket.
#include "x11.h"
#include "base/types.h"
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <unistd.h>

// ---- the MIT-SHM extension

enum { SERVER_ONLY_READS = 1 };

static bool shm_can_attach_fd(void) {
    enum { SHM_QUERY_VERSION = 0 };
    const struct {
        X_REPLY_HEADER;
        u16 major_version, minor_version;
    } *reply = x_reply(x_call(x11.extensions.shm.major, SHM_QUERY_VERSION), sizeof *reply, NULL);
    // Since 1.2.
    return reply && (reply->major_version != 1 || reply->minor_version >= 2);
}

// Gives the server access to the memory behind `fd`. Returns the segment's number, 0 on failure.
static u32 shm_attach_fd(int fd) {
    enum { SHM_ATTACH_FD = 6 };
    u32 segment = x_new_id();
    u32 request = x_call(x11.extensions.shm.major, SHM_ATTACH_FD, segment, SERVER_ONLY_READS);
    x_send_fd(fd);
    return x_succeeded(request) ? segment : 0;
}

// The same for a System V segment, which goes by its number.
static u32 shm_attach(int shmid) {
    enum { SHM_ATTACH = 1 };
    u32 segment = x_new_id();
    u32 request = x_call(x11.extensions.shm.major, SHM_ATTACH, segment, (u32)shmid,
                         SERVER_ONLY_READS);
    return x_succeeded(request) ? segment : 0;
}

static void shm_detach(u32 segment) {
    enum { SHM_DETACH = 2 };
    x_call(x11.extensions.shm.major, SHM_DETACH, segment);
}

// Copies a part of the segment to the same place in the window.
static void shm_put_image(const X11Picture *p, Rect r) {
    enum { SHM_PUT_IMAGE = 3, NO_COMPLETION_EVENT = 0, OFFSET = 0 };
    u32 place = x_pair(r.x, r.y);
    x_call(x11.extensions.shm.major, SHM_PUT_IMAGE, x11.window.id, x11.window.gc,
           x_pair(p->stride, p->height), place, x_pair(r.w, r.h), place,
           (u32)x11.window.depth | X_Z_PIXMAP << 8 | NO_COMPLETION_EVENT << 16, p->segment, OFFSET);
}

// ---- memory

static bool share_file(X11Picture *p) {
    if (!shm_can_attach_fd()) return false;
    int fd = memfd_create("asusdisplay-window", MFD_CLOEXEC);
    if (fd < 0) return false;
    void *memory = MAP_FAILED;
    if (ftruncate(fd, (off_t)p->bytes) == 0)
        memory = mmap(NULL, p->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (memory != MAP_FAILED) p->segment = shm_attach_fd(fd);
    close(fd);
    if (p->segment) {
        p->pixels = memory;
        p->mapped_file = true;
        return true;
    }
    if (memory != MAP_FAILED) munmap(memory, p->bytes);
    return false;
}

static bool share_segment(X11Picture *p) {
    int id = shmget(IPC_PRIVATE, p->bytes, IPC_CREAT | 0600);
    if (id < 0) return false;
    void *memory = shmat(id, NULL, 0);
    bool mapped = memory != (void *)-1;
    if (mapped) p->segment = shm_attach(id);
    // It goes away by itself once both sides let go.
    shmctl(id, IPC_RMID, NULL);
    if (p->segment)
        p->pixels = memory;
    else if (mapped)
        shmdt(memory);
    return p->segment;
}

void x11_picture_free(void) {
    X11Picture *p = &x11.picture;
    if (p->segment) shm_detach(p->segment);
    if (!p->segment)
        free(p->pixels);
    else if (p->mapped_file)
        munmap(p->pixels, p->bytes);
    else
        shmdt(p->pixels);
    *p = (X11Picture){0};
}

static int round_up(int n) {
    enum { GRAIN = 64 };
    return (n + GRAIN - 1) / GRAIN * GRAIN;
}

// Big enough, and not many times what is needed.
static bool fits(const X11Picture *p, size_t bytes) {
    return p->segment && p->bytes >= bytes && p->bytes / 4 <= bytes;
}

void x11_picture_resize(int width, int height) {
    X11Picture *p = &x11.picture;
    bool share = x11.connection.local && x11.extensions.shm.major;
    // Shared memory is a little larger than needed, so that dragging an edge doesn't make a new one
    // for every pixel.
    int stride = share ? round_up(width) : width, rows = share ? round_up(height) : height;
    size_t bytes = (size_t)stride * (size_t)rows * 4;
    if (fits(p, bytes)) {
        x_wait_done(p->last_present);
    } else {
        x11_picture_free();
        p->bytes = bytes;
        if (!share || (!share_file(p) && !share_segment(p))) p->pixels = new_memory(p->bytes);
    }
    p->width = width;
    p->height = height;
    p->stride = p->segment ? stride : width;
    p->drawn = false;
}

// ---- showing

// Through the socket, in pieces that the server accepts.
static void send_rect(const X11Picture *p, Rect r) {
    enum { MOST_AT_ONCE = 256 * 1024 };
    size_t row_len = (size_t)r.w * 4;
    size_t most_bytes = MIN(x11.connection.max_request, (size_t)MOST_AT_ONCE);
    // One row less than fits leaves room for the request itself.
    int most_rows = (int)MAX(most_bytes / row_len, (size_t)2) - 1;
    // The rows of a narrower part don't follow each other in our memory.
    u32 *copy = NULL;
    if (r.w != p->stride) {
        copy = malloc(row_len * (size_t)MIN(most_rows, r.h));
        if (!copy) return;
    }
    for (int y = r.y, rows; y < r.y + r.h; y += rows) {
        rows = MIN(most_rows, r.y + r.h - y);
        const u32 *from = p->pixels + (size_t)y * (size_t)p->stride + r.x;
        for (int i = 0; copy && i < rows; i++)
            memcpy(copy + (size_t)i * (size_t)r.w, from + (size_t)i * (size_t)p->stride, row_len);
        x_put_image(&(XImagePlace){.drawable = x11.window.id,
                                   .gc = x11.window.gc,
                                   .depth = x11.window.depth,
                                   .x = r.x,
                                   .y = y,
                                   .width = r.w,
                                   .height = rows},
                    copy ? copy : from);
    }
    free(copy);
}

static Rect clip(Rect r, int width, int height) {
    int left = MAX(r.x, 0), top = MAX(r.y, 0);
    int right = MIN(r.x + r.w, width), bottom = MIN(r.y + r.h, height);
    return (Rect){left, top, right - left, bottom - top};
}

void x11_picture_present(const Rect *changed, size_t count) {
    X11Picture *p = &x11.picture;
    const Rect all = {0, 0, p->width, p->height};
    if (!count) {
        changed = &all;
        count = 1;
    }
    for (size_t i = 0; i < count; i++) {
        Rect r = clip(changed[i], p->width, p->height);
        if (r.w <= 0 || r.h <= 0) continue;
        if (p->segment)
            shm_put_image(p, r);
        else
            send_rect(p, r);
    }
    // Its answer means that the server has read the pixels.
    if (p->segment) p->last_present = x_ping();
    x_flush();
}
