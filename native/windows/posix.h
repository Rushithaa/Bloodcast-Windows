// The few things of POSIX that market.h and kept_copies.h use and Windows has under other names.
#pragma once
#include "host.h"
#include <bcrypt.h>
#include <process.h>

typedef HANDLE pthread_t;
typedef SRWLOCK pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT

typedef struct { void *(*work)(void *); void *data; } PosixWork;
static unsigned __stdcall posix_works(void *data) {
    PosixWork w = *(PosixWork *)data;
    free(data);
    w.work(w.data);
    return 0;
}
static inline int pthread_create(pthread_t *thread, const void *how, void *(*work)(void *), void *data) {
    (void)how;
    PosixWork *w = malloc(sizeof *w);
    if (!w) return 1;
    *w = (PosixWork){ work, data };
    uintptr_t made = _beginthreadex(NULL, 0, posix_works, w, 0, NULL);
    if (!made) { free(w); return 1; }
    *thread = (HANDLE)made;
    return 0;
}
static inline int pthread_detach(pthread_t thread) { return CloseHandle(thread) ? 0 : 1; }
static inline int pthread_mutex_lock(pthread_mutex_t *lock) { AcquireSRWLockExclusive(lock); return 0; }
static inline int pthread_mutex_unlock(pthread_mutex_t *lock) { ReleaseSRWLockExclusive(lock); return 0; }
static inline int getentropy(void *out, size_t len) { return BCryptGenRandom(NULL, out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0 ? -1 : 0; }
static inline int usleep(unsigned us) { Sleep((us + 999) / 1000); return 0; }
static inline char *strndup(const char *text, size_t most) {
    size_t len = strnlen(text, most);
    char *out = malloc(len + 1);
    if (out) memcpy(out, text, len), out[len] = 0;
    return out;
}
