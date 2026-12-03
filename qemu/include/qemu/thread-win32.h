#ifndef QEMU_THREAD_WIN32_H
#define QEMU_THREAD_WIN32_H

#include <windows.h>

typedef struct QemuThreadData QemuThreadData;
struct QemuThread {
    QemuThreadData *data;
    unsigned tid;
};

struct QemuEvent {
    HANDLE event;
};

// Slim reader/writer lock and condition variable: no kernel handle, and
// initialization cannot fail.
struct QemuMutex {
    SRWLOCK lock;
};

struct QemuCond {
    CONDITION_VARIABLE var;
};

/* Only valid for joinable threads.  */
HANDLE qemu_thread_get_handle(struct QemuThread *thread);

#endif
