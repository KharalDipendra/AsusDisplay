#include "console.h"
#include "fd.h"

bool stream_write(Stream stream, const char *bytes, size_t len) {
    return write_fd((int)stream, bytes, len);
}
