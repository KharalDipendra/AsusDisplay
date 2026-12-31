// Memory that the display server can read too, so that the pixels in it need no copy.
#include "desktop_linux.h"
#include <sys/mman.h>
#include <unistd.h>

int shared_memory_make(size_t bytes, void **memory) {
    int fd = memfd_create("asusdisplay-window", MFD_CLOEXEC);
    if (fd < 0) return -1;
    *memory = MAP_FAILED;
    if (ftruncate(fd, (off_t)bytes) == 0)
        *memory = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (*memory != MAP_FAILED) return fd;
    close(fd);
    return -1;
}
