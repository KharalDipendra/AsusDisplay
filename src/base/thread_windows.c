#include "thread.h"
#include <windows.h>
#include <stdlib.h>

_Static_assert(sizeof(Mutex) == sizeof(SRWLOCK), "Mutex has to have room for an SRWLOCK");
_Static_assert(sizeof(Cond) == sizeof(CONDITION_VARIABLE), "Cond has to have room for its own");

// CreateThread() wants a function that returns something, so ours is called by way of this.
typedef struct {
    void (*run)(void *);
    void *arg;
} ThreadStart;

static DWORD WINAPI thread_main(void *p) {
    ThreadStart start = *(ThreadStart *)p;
    free(p);
    start.run(start.arg);
    return 0;
}

bool thread_start(Thread *t, void (*run)(void *), void *arg) {
    ThreadStart *start = malloc(sizeof *start);
    if (!start) return false;
    *start = (ThreadStart){run, arg};
    *t = CreateThread(NULL, 0, thread_main, start, 0, NULL);
    if (*t) return true;
    free(start);
    return false;
}

void thread_join(Thread t) {
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

void thread_detach(Thread t) {
    CloseHandle(t);
}

void mutex_init(Mutex *m) {
    InitializeSRWLock((SRWLOCK *)m);
}

void mutex_lock(Mutex *m) {
    AcquireSRWLockExclusive((SRWLOCK *)m);
}

void mutex_unlock(Mutex *m) {
    ReleaseSRWLockExclusive((SRWLOCK *)m);
}

void cond_init(Cond *c) {
    InitializeConditionVariable((CONDITION_VARIABLE *)c);
}

void cond_signal(Cond *c) {
    WakeConditionVariable((CONDITION_VARIABLE *)c);
}

void cond_wait(Cond *c, Mutex *m, u32 timeout_ms) {
    DWORD limit = timeout_ms ? timeout_ms : INFINITE;
    SleepConditionVariableSRW((CONDITION_VARIABLE *)c, (SRWLOCK *)m, limit, 0);
}
