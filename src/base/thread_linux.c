#include "thread.h"
#include <stdlib.h>
#include <time.h>

// pthread_create() wants a function that returns something, so ours is called by way of this.
typedef struct {
    void (*run)(void *);
    void *arg;
} ThreadStart;

static void *thread_main(void *p) {
    ThreadStart start = *(ThreadStart *)p;
    free(p);
    start.run(start.arg);
    return NULL;
}

bool thread_start(Thread *t, void (*run)(void *), void *arg) {
    ThreadStart *start = malloc(sizeof *start);
    if (!start) return false;
    *start = (ThreadStart){run, arg};
    if (pthread_create(t, NULL, thread_main, start) == 0) return true;
    free(start);
    return false;
}

void thread_join(Thread t) {
    pthread_join(t, NULL);
}

void thread_detach(Thread t) {
    pthread_detach(t);
}

void mutex_init(Mutex *m) {
    pthread_mutex_init(m, NULL);
}

void mutex_lock(Mutex *m) {
    pthread_mutex_lock(m);
}

void mutex_unlock(Mutex *m) {
    pthread_mutex_unlock(m);
}

void cond_init(Cond *c) {
    pthread_cond_init(c, NULL);
}

void cond_signal(Cond *c) {
    pthread_cond_signal(c);
}

void cond_wait(Cond *c, Mutex *m, u32 timeout_ms) {
    if (!timeout_ms) {
        pthread_cond_wait(c, m);
        return;
    }
    // Setting the computer's clock must not change how long this waits.
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += timeout_ms / 1000;
    until.tv_nsec += (long)(timeout_ms % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000;
    }
    pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, &until);
}
