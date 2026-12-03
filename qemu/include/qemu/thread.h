#ifndef QEMU_THREAD_H
#define QEMU_THREAD_H

#include "unicorn/platform.h"
#include "qemu/processor.h"

struct uc_struct;
typedef struct QemuThread QemuThread;
typedef struct QemuEvent QemuEvent;
typedef struct QemuMutex QemuMutex;
typedef struct QemuCond QemuCond;

#if defined(_WIN32) && !defined(__MINGW32__)
#include "qemu/thread-win32.h"
#else
#include "qemu/thread-posix.h"
#endif

#define QEMU_THREAD_JOINABLE 0
#define QEMU_THREAD_DETACHED 1

int qemu_thread_create(struct uc_struct *uc, QemuThread *thread, const char *name,
                        void *(*start_routine)(void *),
                        void *arg, int mode);
void *qemu_thread_join(QemuThread *thread);
void qemu_thread_exit(struct uc_struct *uc, void *retval);

/*
 * A manual-reset event: once set it stays set until reset. A timed wait
 * returns true if the event is set, false otherwise; it may return false
 * before the timeout elapses, so callers re-check their own deadline.
 * qemu_event_init returns false if the event could not be created; waiting
 * on such an event then just sleeps briefly.
 */
bool qemu_event_init(QemuEvent *ev, bool init);
void qemu_event_destroy(QemuEvent *ev);
void qemu_event_set(QemuEvent *ev);
void qemu_event_reset(QemuEvent *ev);
bool qemu_event_timedwait(QemuEvent *ev, int64_t timeout_ns);

/*
 * A mutex and a condition variable. qemu_cond_timedwait must be called with
 * @mutex held; it releases the mutex while waiting and holds it again on
 * return. A negative timeout waits until signalled. The wait may end early
 * or spuriously, so callers re-check their own state and deadline.
 */
void qemu_mutex_init(QemuMutex *mutex);
void qemu_mutex_destroy(QemuMutex *mutex);
void qemu_mutex_lock(QemuMutex *mutex);
void qemu_mutex_unlock(QemuMutex *mutex);
void qemu_cond_init(QemuCond *cond);
void qemu_cond_destroy(QemuCond *cond);
void qemu_cond_signal(QemuCond *cond);
void qemu_cond_timedwait(QemuCond *cond, QemuMutex *mutex, int64_t timeout_ns);

#endif
