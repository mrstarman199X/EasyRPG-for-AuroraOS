/*
 * Single-thread pthread compatibility layer for EasyRPG Player on AuroraOS.
 *
 * Adapted from OFF3DS-for-AuroraOS/src/platform/aurora/pthread_shim.c.
 * That runtime uses the same EasyRPG/Pixman pthread primitives on this
 * single-threaded ARM9 target. Keep worker creation explicitly unsupported:
 * pthread_create returns ENOSYS instead of pretending a worker exists.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <pthread.h>
#include <errno.h>
#include <stddef.h>

#define AURORA_THREAD_KEYS 32
#define AURORA_ONCE_SLOTS 128

typedef struct {
    int used;
    void (*destructor)(void *);
    void *value;
} AuroraThreadKey;

static AuroraThreadKey aurora_keys[AURORA_THREAD_KEYS];
static unsigned aurora_next_key;
static pthread_once_t *aurora_once_done[AURORA_ONCE_SLOTS];

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr) {
    (void)mutex; (void)attr; return 0;
}
int pthread_mutex_destroy(pthread_mutex_t *mutex) { (void)mutex; return 0; }
int pthread_mutex_lock(pthread_mutex_t *mutex) { (void)mutex; return 0; }
int pthread_mutex_trylock(pthread_mutex_t *mutex) { (void)mutex; return 0; }
int pthread_mutex_unlock(pthread_mutex_t *mutex) { (void)mutex; return 0; }

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr) {
    (void)cond; (void)attr; return 0;
}
int pthread_cond_destroy(pthread_cond_t *cond) { (void)cond; return 0; }
int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex) {
    (void)cond; (void)mutex; return 0;
}
int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                           const struct timespec *abstime) {
    (void)cond; (void)mutex; (void)abstime; return 0;
}
int pthread_cond_signal(pthread_cond_t *cond) { (void)cond; return 0; }
int pthread_cond_broadcast(pthread_cond_t *cond) { (void)cond; return 0; }

/* Pointer identity tracks pthread_once state without assuming a particular
 * layout for the SDK's pthread_once_t. */
int pthread_once(pthread_once_t *once, void (*routine)(void)) {
    if (!once || !routine) return EINVAL;
    for (unsigned i = 0; i < AURORA_ONCE_SLOTS; ++i) {
        if (aurora_once_done[i] == once) return 0;
    }
    for (unsigned i = 0; i < AURORA_ONCE_SLOTS; ++i) {
        if (!aurora_once_done[i]) {
            aurora_once_done[i] = once;
            routine();
            return 0;
        }
    }
    return EAGAIN;
}

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *)) {
    if (!key) return EINVAL;
    for (unsigned n = 0; n < AURORA_THREAD_KEYS; ++n) {
        unsigned i = (aurora_next_key + n) % AURORA_THREAD_KEYS;
        if (!aurora_keys[i].used) {
            aurora_keys[i].used = 1;
            aurora_keys[i].destructor = destructor;
            aurora_keys[i].value = NULL;
            *key = (pthread_key_t)i;
            aurora_next_key = (i + 1u) % AURORA_THREAD_KEYS;
            return 0;
        }
    }
    return EAGAIN;
}
int pthread_key_delete(pthread_key_t key) {
    unsigned i = (unsigned)key;
    if (i >= AURORA_THREAD_KEYS || !aurora_keys[i].used) return EINVAL;
    aurora_keys[i].used = 0;
    aurora_keys[i].destructor = NULL;
    aurora_keys[i].value = NULL;
    return 0;
}
void *pthread_getspecific(pthread_key_t key) {
    unsigned i = (unsigned)key;
    return i < AURORA_THREAD_KEYS && aurora_keys[i].used ? aurora_keys[i].value : NULL;
}
int pthread_setspecific(pthread_key_t key, const void *value) {
    unsigned i = (unsigned)key;
    if (i >= AURORA_THREAD_KEYS || !aurora_keys[i].used) return EINVAL;
    aurora_keys[i].value = (void *)value;
    return 0;
}

/* AuroraOS app code runs on one ARM9 thread; no worker thread is created. */
int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start_routine)(void *), void *arg) {
    (void)thread; (void)attr; (void)start_routine; (void)arg; return ENOSYS;
}
int pthread_join(pthread_t thread, void **retval) {
    (void)thread; (void)retval; return ENOSYS;
}
int pthread_detach(pthread_t thread) { (void)thread; return ENOSYS; }
pthread_t pthread_self(void) { return (pthread_t)1; }
int pthread_equal(pthread_t a, pthread_t b) { return a == b; }
