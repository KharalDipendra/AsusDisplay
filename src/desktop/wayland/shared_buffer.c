// Pictures in memory that is shared with the compositor, which needs no copy of them.
#include "wayland.h"
#include "base/types.h"
#include <sys/mman.h>
#include <unistd.h>

static void *map_file(int fd, size_t bytes) {
    if (ftruncate(fd, (off_t)bytes)) return MAP_FAILED;
    return mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
}

bool shared_buffer_make(SharedBuffer *b, int width, int height, u32 format) {
    size_t bytes = (size_t)width * (size_t)height * 4;
    int fd = memfd_create("asusdisplay-window", MFD_CLOEXEC);
    if (fd < 0) return false;
    void *pixels = map_file(fd, bytes);
    if (pixels != MAP_FAILED) {
        u32 pool = wl_shm_create_pool(wayland.globals.shm, fd, bytes);
        *b = (SharedBuffer){.id = wl_shm_pool_create_buffer(pool, width, height, format),
                            .pixels = pixels,
                            .width = width,
                            .height = height,
                            .bytes = bytes};
        // The buffer keeps the memory.
        wl_shm_pool_destroy(pool);
    }
    close(fd);
    return pixels != MAP_FAILED;
}

void shared_buffer_free(SharedBuffer *b) {
    if (!b->id) return;
    wl_buffer_destroy(b->id);
    forget_object(b->id);
    munmap(b->pixels, b->bytes);
    *b = (SharedBuffer){0};
}
