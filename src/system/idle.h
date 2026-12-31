// How long nobody has touched the keyboard or the mouse.
#pragma once
#include "base/arena.h"

// Remembers which service answers and keeps the connection to it. For one thread; it lives in the
// arena it was made in.
typedef struct IdleWatch IdleWatch;

IdleWatch *idle_watch_start(Arena *a);
// False if the system does not tell.
bool idle_time_ms(IdleWatch *watch, u64 *out);
// Closes the connection. The watch can go on being used, and then looks for a service again.
void idle_watch_stop(IdleWatch *watch);
