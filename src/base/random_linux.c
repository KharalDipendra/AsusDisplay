#include "random.h"
#include <errno.h>
#include <sys/random.h>

bool random_bytes(void *out, size_t n) {
    // A request for up to 256 bytes is never cut short by a signal.
    enum { WHOLE = 256 };
    u8 *rest = out;
    while (n) {
        ssize_t got = getrandom(rest, MIN(n, WHOLE), 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        rest += got;
        n -= (size_t)got;
    }
    return true;
}
