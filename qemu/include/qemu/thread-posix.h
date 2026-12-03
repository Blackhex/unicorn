#ifndef QEMU_THREAD_POSIX_H
#define QEMU_THREAD_POSIX_H

#include <pthread.h>
#include <semaphore.h>

struct QemuThread {
    pthread_t thread;
};

struct QemuEvent {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    bool value;
    bool monotonic; // cond waits against CLOCK_MONOTONIC
};

struct QemuMutex {
    pthread_mutex_t lock;
};

struct QemuCond {
    pthread_cond_t cond;
    bool monotonic; // timed waits against CLOCK_MONOTONIC
};

#endif
