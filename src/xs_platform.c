#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <time.h>

#include "xs_internal.h"

#ifdef _WIN32

void xs__mutex_init(xs_mutex *m)
{
    InitializeSRWLock(m);
}

void xs__mutex_destroy(xs_mutex *m)
{
    (void)m;
}

void xs__mutex_lock(xs_mutex *m)
{
    AcquireSRWLockExclusive(m);
}

void xs__mutex_unlock(xs_mutex *m)
{
    ReleaseSRWLockExclusive(m);
}

void xs__sleep_ms(unsigned ms)
{
    Sleep(ms);
}

#else

void xs__mutex_init(xs_mutex *m)
{
    (void)pthread_mutex_init(m, NULL);
}

void xs__mutex_destroy(xs_mutex *m)
{
    (void)pthread_mutex_destroy(m);
}

void xs__mutex_lock(xs_mutex *m)
{
    (void)pthread_mutex_lock(m);
}

void xs__mutex_unlock(xs_mutex *m)
{
    (void)pthread_mutex_unlock(m);
}

void xs__sleep_ms(unsigned ms)
{
    struct timespec ts;

    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        /* Interrupted: nanosleep wrote the remaining time back into ts. */
    }
}

#endif
