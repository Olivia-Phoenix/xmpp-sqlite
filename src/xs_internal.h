#ifndef XS_INTERNAL_H
#define XS_INTERNAL_H

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "xmpp_sqlite.h"

#ifdef _WIN32
typedef SRWLOCK xs_mutex;
#else
typedef pthread_mutex_t xs_mutex;
#endif

void xs__mutex_init(xs_mutex *m);
void xs__mutex_destroy(xs_mutex *m);
void xs__mutex_lock(xs_mutex *m);
void xs__mutex_unlock(xs_mutex *m);
void xs__sleep_ms(unsigned ms);

void xs__set_error(xs_error *err, xs_status code, const char *detail);
xs_status xs__status_from_rc(int rc);
void xs__set_error_rc(sqlite3 *conn, int rc, xs_error *err);
int xs__is_busy_rc(int rc);

/* Path and file permission policy. Each returns 1 on success; on failure it
 * returns 0 and sets err. */
int xs__path_is_symlink_free(const char *path, xs_error *err);
int xs__harden_files(const char *path, xs_error *err);

struct xs_db {
    sqlite3 *writer;
    char *path;
    sqlite3 *readers[XS_READ_POOL_MAX];
    size_t reader_count;
    uint64_t readers_opened;
    xs_mutex pool_mu;
};

#endif
