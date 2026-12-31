// Pictures in memory that is shared with the compositor, which needs no copy of them.
#include "wayland.h"
#include "base/types.h"
#include <sys/mman.h>
#include <unistd.h>

bool shared_buffer_make(WaylandBuffer *b, int width, int height, u32 format) {
    size_t bytes = (size_t)width * (size_t)height * 4;
    void *pixels;
    int fd = shared_memory_make(bytes, &pixels);
    if (fd < 0) return false;
    u32 pool = wl_shm_create_pool(wayland.globals.shm, fd, bytes);
    *b = (WaylandBuffer){.id = wl_shm_pool_create_buffer(pool, width, height, format),
                         .pixels = pixels,
                         .width = width,
                         .height = height,
                         .bytes = bytes};
    // The buffer keeps the memory.
    wl_shm_pool_destroy(pool);
    close(fd);
    return true;
}

void shared_buffer_free(WaylandBuffer *b) {
    if (!b->id) return;
    wl_buffer_destroy(b->id);
    forget_object(b->id);
    munmap(b->pixels, b->bytes);
    *b = (WaylandBuffer){0};
}
