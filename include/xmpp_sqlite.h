#ifndef XMPP_SQLITE_H
#define XMPP_SQLITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sqlite3.h>

#ifdef __cplusplus
extern "C" {
#endif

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

typedef enum {
    XS_SYNC_FULL = 0,
    XS_SYNC_NORMAL = 1
} xs_sync_mode;

typedef struct {
    xs_status code;
    char detail[XS_ERROR_DETAIL_MAX];
} xs_error;

typedef struct xs_db xs_db;

/*
 * Shared contract:
 *
 * - Functions taking an xs_error * clear it to XS_OK with an empty detail on
 *   success. On failure they set err->code and a NUL-terminated detail
 *   message truncated to XS_ERROR_DETAIL_MAX - 1 bytes. err may be NULL.
 * - Threading: each SQLite connection has exactly one owning thread at a time
 *   and must not be used by two threads concurrently. The only settings that
 *   may be shared across threads are the xs_db handle and the reader pool.
 * - xs_writer() returns a borrowed writer connection owned by xs_db; callers
 *   must serialize access to it. At most one write transaction may exist on
 *   the writer connection, and its BEGIN/operations/COMMIT or ROLLBACK must
 *   run on the thread that began it. WAL allows reader connections to run
 *   concurrently with that single writer transaction.
 * - The reader pool is internally locked. xs_reader_acquire() may be called
 *   concurrently from multiple threads and returns an exclusive read-only,
 *   query_only connection lease: the same connection is never checked out to
 *   two callers at once, reusing an idle pooled connection or opening a new
 *   one when the pool is empty. A caller must use the connection for one
 *   read transaction on its own thread, finalize its statements, and then
 *   call xs_reader_release() (return to pool) or xs_reader_discard() (close)
 *   exactly once; no connection (including a leased reader) may cross
 *   threads while checked out. A single transaction never crosses threads.
 * - Strings returned by xs_dup_column_text() and xs_strdup() are malloc-owned
 *   by the caller.
 * - xs_close() must not be called while a reader is checked out or
 *   concurrently with any other pool use. Callers must release or discard
 *   readers and finalize/cancel statements first; sqlite3_close_v2 defers
 *   final cleanup of any leaked statements and connections.
 * - xs_pool_stats() is thread-safe with pool acquire/release and reports
 *   read-only counts: idle readers currently pooled and readers opened since
 *   xs_open().
 * - xs_open() uses synchronous=FULL. xs_open_with_sync() accepts FULL or
 *   NORMAL; NORMAL can lose recent commits on power loss or OS crash.
 */

const char *xs_version(void);
void xs_error_clear(xs_error *err);
xs_status xs_open(const char *path, xs_db **out, xs_error *err);
xs_status xs_open_with_sync(const char *path, xs_sync_mode sync, xs_db **out,
                            xs_error *err);
void xs_close(xs_db *db);
sqlite3 *xs_writer(xs_db *db);

xs_status xs_reader_acquire(xs_db *db, sqlite3 **out, xs_error *err);
void xs_reader_release(xs_db *db, sqlite3 *conn);
void xs_reader_discard(xs_db *db, sqlite3 *conn);
void xs_pool_stats(xs_db *db, size_t *idle, uint64_t *opened);

xs_status xs_exec(sqlite3 *conn, const char *sql, xs_error *err);
xs_status xs_prepare(sqlite3 *conn, const char *sql, sqlite3_stmt **out,
                     xs_error *err);
xs_status xs_bind_text(sqlite3_stmt *stmt, int idx, const char *s,
                       xs_error *err);
xs_status xs_bind_blob(sqlite3_stmt *stmt, int idx, const void *data,
                       size_t len, xs_error *err);
xs_status xs_bind_int64(sqlite3_stmt *stmt, int idx, int64_t value,
                        xs_error *err);
xs_status xs_bind_null(sqlite3_stmt *stmt, int idx, xs_error *err);
xs_status xs_step_done(sqlite3_stmt *stmt, xs_error *err);
xs_status xs_step_row(sqlite3_stmt *stmt, bool *has_row, xs_error *err);
xs_status xs_reset(sqlite3_stmt *stmt, xs_error *err);
void xs_finalize(sqlite3_stmt *stmt);
xs_status xs_dup_column_text(sqlite3_stmt *stmt, int col, bool required,
                             char **out, xs_error *err);
char *xs_strdup(const char *s);
xs_status xs_read_user_version(sqlite3 *conn, int *out, xs_error *err);
xs_status xs_check_integrity(sqlite3 *conn, bool quick, xs_error *err);

#ifdef __cplusplus
}
#endif

#endif
