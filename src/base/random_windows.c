#include "random.h"
#include <windows.h>
#include <bcrypt.h>

bool random_bytes(void *out, size_t n) {
    return BCryptGenRandom(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
