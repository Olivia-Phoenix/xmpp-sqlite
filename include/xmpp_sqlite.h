#ifndef XMPP_SQLITE_H
#define XMPP_SQLITE_H

#include <stddef.h>
#include <stdint.h>
#include <sqlite3.h>

#define XS_VERSION_STRING "0.1.0"
#define XS_ERROR_DETAIL_MAX 256
#define XS_READ_POOL_MAX 8

typedef enum {
    XS_OK = 0,
    XS_INVALID_ARGUMENT,
    XS_NO_MEMORY,
    XS_UNAVAILABLE,
    XS_CONFLICT
} xs_status;

typedef struct {
    xs_status code;
    char detail[XS_ERROR_DETAIL_MAX];
} xs_error;

typedef struct xs_db xs_db;

const char *xs_version(void);
void xs_error_clear(xs_error *err);
xs_status xs_open(const char *path, xs_db **out, xs_error *err);
void xs_close(xs_db *db);
sqlite3 *xs_writer(xs_db *db);

xs_status xs_reader_acquire(xs_db *db, sqlite3 **out, xs_error *err);
void xs_reader_release(xs_db *db, sqlite3 *conn);
void xs_reader_discard(xs_db *db, sqlite3 *conn);
void xs_pool_stats(xs_db *db, size_t *idle, uint64_t *opened);

#endif
