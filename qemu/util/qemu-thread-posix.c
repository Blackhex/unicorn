/*
 * Wrappers around mutex/cond/thread functions
 *
 * Copyright Red Hat, Inc. 2009
 *
 * Author:
 *  Marcelo Tosatti <mtosatti@redhat.com>
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 * See the COPYING file in the top-level directory.
 *
 */
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include "qemu/thread.h"

static void error_exit(int err, const char *msg)
{
    fprintf(stderr, "qemu: %s: %s\n", msg, strerror(err));
    abort();
}

int qemu_thread_create(struct uc_struct *uc, QemuThread *thread, const char *name,
                       void *(*start_routine)(void*),
                       void *arg, int mode)
{
#ifndef __MINGW32__
    sigset_t set, oldset;
#endif
    int err;
    pthread_attr_t attr;

    err = pthread_attr_init(&attr);
    if (err) {
        error_exit(err, __func__);
        return -1;
    }
    if (mode == QEMU_THREAD_DETACHED) {
        err = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (err) {
            error_exit(err, __func__);
            return -1;
        }
    }

#ifndef __MINGW32__
    sigfillset(&set);
#endif
    pthread_sigmask(SIG_SETMASK, &set, &oldset);
    err = pthread_create(&thread->thread, &attr, start_routine, arg);
    if (err) {
        error_exit(err, __func__);
        return -1;
    }

    pthread_sigmask(SIG_SETMASK, &oldset, NULL);

    pthread_attr_destroy(&attr);

    return 0;
}

void qemu_thread_exit(struct uc_struct *uc, void *retval)
{
    pthread_exit(retval);
}

void *qemu_thread_join(QemuThread *thread)
{
    int err;
    void *ret;

    err = pthread_join(thread->thread, &ret);
    if (err) {
        error_exit(err, __func__);
    }
    return ret;
}

bool qemu_event_init(QemuEvent *ev, bool init)
{
    pthread_condattr_t attr;
    int err;

    err = pthread_mutex_init(&ev->lock, NULL);
    if (err) {
        error_exit(err, __func__);
    }
    err = pthread_condattr_init(&attr);
    if (err) {
        error_exit(err, __func__);
    }
    ev->monotonic = false;
#if defined(CLOCK_MONOTONIC) && !defined(__APPLE__) && !defined(__MINGW32__)
    ev->monotonic = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0;
#endif
    err = pthread_cond_init(&ev->cond, &attr);
    if (err) {
        error_exit(err, __func__);
    }
    pthread_condattr_destroy(&attr);
    ev->value = init;
    return true;
}

void qemu_event_destroy(QemuEvent *ev)
{
    pthread_cond_destroy(&ev->cond);
    pthread_mutex_destroy(&ev->lock);
}

void qemu_event_set(QemuEvent *ev)
{
    pthread_mutex_lock(&ev->lock);
    ev->value = true;
    pthread_cond_broadcast(&ev->cond);
    pthread_mutex_unlock(&ev->lock);
}

void qemu_event_reset(QemuEvent *ev)
{
    pthread_mutex_lock(&ev->lock);
    ev->value = false;
    pthread_mutex_unlock(&ev->lock);
}

bool qemu_event_timedwait(QemuEvent *ev, int64_t timeout_ns)
{
    bool set;

    pthread_mutex_lock(&ev->lock);
    if (!ev->value && timeout_ns > 0) {
        struct timespec ts;
#if defined(__APPLE__)
        // Relative, so wall-clock changes cannot stretch the wait.
        ts.tv_sec = timeout_ns / 1000000000LL;
        ts.tv_nsec = timeout_ns % 1000000000LL;
        pthread_cond_timedwait_relative_np(&ev->cond, &ev->lock, &ts);
#else
        clock_gettime(ev->monotonic ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
        ts.tv_sec += timeout_ns / 1000000000LL;
        ts.tv_nsec += timeout_ns % 1000000000LL;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000L;
        }
        while (!ev->value) {
            if (pthread_cond_timedwait(&ev->cond, &ev->lock, &ts) ==
                ETIMEDOUT) {
                break;
            }
        }
#endif
    }
    set = ev->value;
    pthread_mutex_unlock(&ev->lock);
    return set;
}

void qemu_mutex_init(QemuMutex *mutex)
{
    int err = pthread_mutex_init(&mutex->lock, NULL);
    if (err) {
        error_exit(err, __func__);
    }
}

void qemu_mutex_destroy(QemuMutex *mutex)
{
    pthread_mutex_destroy(&mutex->lock);
}

void qemu_mutex_lock(QemuMutex *mutex)
{
    int err = pthread_mutex_lock(&mutex->lock);
    if (err) {
        error_exit(err, __func__);
    }
}

void qemu_mutex_unlock(QemuMutex *mutex)
{
    int err = pthread_mutex_unlock(&mutex->lock);
    if (err) {
        error_exit(err, __func__);
    }
}

void qemu_cond_init(QemuCond *cond)
{
    pthread_condattr_t attr;
    int err;

    err = pthread_condattr_init(&attr);
    if (err) {
        error_exit(err, __func__);
    }
    cond->monotonic = false;
#if defined(CLOCK_MONOTONIC) && !defined(__APPLE__) && !defined(__MINGW32__)
    cond->monotonic = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0;
#endif
    err = pthread_cond_init(&cond->cond, &attr);
    if (err) {
        error_exit(err, __func__);
    }
    pthread_condattr_destroy(&attr);
}

void qemu_cond_destroy(QemuCond *cond)
{
    pthread_cond_destroy(&cond->cond);
}

void qemu_cond_signal(QemuCond *cond)
{
    pthread_cond_signal(&cond->cond);
}

// Longest single timed wait; callers re-check their deadline, and this keeps
// the absolute time well inside a 32-bit time_t.
#define QEMU_COND_MAX_WAIT_SEC (24 * 60 * 60)

void qemu_cond_timedwait(QemuCond *cond, QemuMutex *mutex, int64_t timeout_ns)
{
    struct timespec ts;
    int64_t sec;

    if (timeout_ns < 0) {
        pthread_cond_wait(&cond->cond, &mutex->lock);
        return;
    }
    if (timeout_ns == 0) {
        return;
    }
    sec = timeout_ns / 1000000000LL;
    if (sec >= QEMU_COND_MAX_WAIT_SEC) {
        sec = QEMU_COND_MAX_WAIT_SEC;
        timeout_ns = 0;
    }
#if defined(__APPLE__)
    // Relative, so wall-clock changes cannot stretch the wait.
    ts.tv_sec = sec;
    ts.tv_nsec = timeout_ns % 1000000000LL;
    pthread_cond_timedwait_relative_np(&cond->cond, &mutex->lock, &ts);
#else
    clock_gettime(cond->monotonic ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
    ts.tv_sec += sec;
    ts.tv_nsec += timeout_ns % 1000000000LL;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    // A timeout or spurious wake-up just returns: callers re-check.
    pthread_cond_timedwait(&cond->cond, &mutex->lock, &ts);
#endif
}
