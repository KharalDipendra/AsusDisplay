// Threads, and the two things they need to work together: a lock, and a way to wait for each other.
#pragma once
#include "types.h"

#ifdef _WIN32
// Room for an SRWLOCK and a CONDITION_VARIABLE, so that not every file has to read <windows.h>.
typedef struct {
    void *opaque;
} Mutex;
typedef struct {
    void *opaque;
} Cond;
typedef void *Thread;
#define MUTEX_INIT \
    { 0 }
#define COND_INIT \
    { 0 }
#else
#include <pthread.h>
typedef pthread_mutex_t Mutex;
typedef pthread_cond_t Cond;
typedef pthread_t Thread;
#define MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
#define COND_INIT PTHREAD_COND_INITIALIZER
#endif

bool thread_start(Thread *t, void (*run)(void *), void *arg);
// Each thread that was started is either joined, which waits for its end, or detached, once.
void thread_join(Thread t);
void thread_detach(Thread t);

// A mutex and a condition start as MUTEX_INIT and COND_INIT.
void mutex_lock(Mutex *m);
void mutex_unlock(Mutex *m);

void cond_signal(Cond *c);
// Gives up the locked mutex while it waits. 0 waits for ever. May return early for no reason, so
// the caller looks again whether what it waits for has happened.
void cond_wait(Cond *c, Mutex *m, u32 timeout_ms);
