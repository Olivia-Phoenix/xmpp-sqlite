#include "xs_internal.h"

#include <stddef.h>
#include <stdint.h>

static int pool_exec(sqlite3 *conn, const char *sql, xs_error *err)
{
    int rc = sqlite3_exec(conn, sql, NULL, NULL, NULL);

    if (rc != SQLITE_OK) {
        xs__set_error_rc(conn, rc, err);
        return 0;
    }
    return 1;
}

static xs_status open_reader(xs_db *db, sqlite3 **out, xs_error *err)
{
    sqlite3 *conn = NULL;
    xs_status status;

    if (!xs__path_is_symlink_free(db->path, err)) {
        return err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
    }
    int rc = sqlite3_open_v2(
        db->path, &conn,
        SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW | SQLITE_OPEN_FULLMUTEX,
        NULL);
    if (rc != SQLITE_OK) {
        status = (rc & 0xff) == SQLITE_NOMEM ? XS_NO_MEMORY : XS_UNAVAILABLE;
        const char *detail = conn != NULL ? sqlite3_errmsg(conn) : NULL;
        xs__set_error(err, status,
                      detail != NULL && detail[0] != '\0'
                          ? detail
                          : "cannot open reader database");
        if (conn != NULL) {
            sqlite3_close(conn);
        }
        return status;
    }

    if (!xs__harden_files(db->path, err) ||
        !pool_exec(conn, "PRAGMA busy_timeout=5000;", err) ||
        !pool_exec(conn, "PRAGMA foreign_keys=ON;", err) ||
        !pool_exec(conn, "PRAGMA query_only=ON;", err)) {
        status = err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
        (void)sqlite3_close(conn);
        return status;
    }

    xs__mutex_lock(&db->pool_mu);
    db->readers_opened++;
    xs__mutex_unlock(&db->pool_mu);

    *out = conn;
    return XS_OK;
}

xs_status xs_reader_acquire(xs_db *db, sqlite3 **out, xs_error *err)
{
    sqlite3 *conn = NULL;

    if (err != NULL) {
        xs_error_clear(err);
    }
    if (out != NULL) {
        *out = NULL;
    }
    if (db == NULL || out == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "db and out are required");
        return XS_INVALID_ARGUMENT;
    }

    xs__mutex_lock(&db->pool_mu);
    if (db->reader_count > 0) {
        db->reader_count--;
        conn = db->readers[db->reader_count];
        db->readers[db->reader_count] = NULL;
    }
    xs__mutex_unlock(&db->pool_mu);
    if (conn != NULL) {
        *out = conn;
        return XS_OK;
    }
    return open_reader(db, out, err);
}

void xs_reader_release(xs_db *db, sqlite3 *conn)
{
    int stored = 0;

    if (conn == NULL) {
        return;
    }
    if (db == NULL) {
        (void)sqlite3_close(conn);
        return;
    }
    xs__mutex_lock(&db->pool_mu);
    if (db->reader_count < XS_READ_POOL_MAX) {
        db->readers[db->reader_count++] = conn;
        stored = 1;
    }
    xs__mutex_unlock(&db->pool_mu);
    if (!stored) {
        (void)sqlite3_close(conn);
    }
}

void xs_reader_discard(xs_db *db, sqlite3 *conn)
{
    (void)db;
    if (conn != NULL) {
        (void)sqlite3_close(conn);
    }
}

void xs_pool_stats(xs_db *db, size_t *idle, uint64_t *opened)
{
    size_t idle_count = 0;
    uint64_t opened_count = 0;

    if (db != NULL) {
        xs__mutex_lock(&db->pool_mu);
        idle_count = db->reader_count;
        opened_count = db->readers_opened;
        xs__mutex_unlock(&db->pool_mu);
    }
    if (idle != NULL) {
        *idle = idle_count;
    }
    if (opened != NULL) {
        *opened = opened_count;
    }
}
