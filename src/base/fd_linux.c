#include "fd.h"
#include <errno.h>
#include <unistd.h>

bool write_fd(int fd, const void *bytes, size_t len) {
    const u8 *rest = bytes;
    while (len) {
        ssize_t n = write(fd, rest, len);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) errno = EIO;
        if (n <= 0) return false;
        rest += n;
        len -= (size_t)n;
    }
    return true;
}
