#include "xs_internal.h"

#include <stdlib.h>
#include <string.h>

xs_status xs__status_from_rc(int rc)
{
    if (rc == SQLITE_OK) {
        return XS_OK;
    }
    if ((rc & 0xff) == SQLITE_NOMEM) {
        return XS_NO_MEMORY;
    }
    if ((rc & 0xff) == SQLITE_CONSTRAINT) {
        return XS_CONFLICT;
    }
    return XS_UNAVAILABLE;
}

const char *xs_version(void)
{
    return XS_VERSION_STRING;
}

void xs_error_clear(xs_error *err)
{
    if (err == NULL) {
        return;
    }
    err->code = XS_OK;
    err->detail[0] = '\0';
}

void xs__set_error(xs_error *err, xs_status code, const char *detail)
{
    if (err == NULL) {
        return;
    }
    err->code = code;
    if (detail == NULL) {
        detail = "";
    }
    size_t len = strlen(detail);
    if (len > XS_ERROR_DETAIL_MAX - 1) {
        len = XS_ERROR_DETAIL_MAX - 1;
    }
    memcpy(err->detail, detail, len);
    err->detail[len] = '\0';
}

void xs__set_error_rc(sqlite3 *conn, int rc, xs_error *err)
{
    xs_status status = xs__status_from_rc(rc);
    const char *detail;

    if (status == XS_OK) {
        xs__set_error(err, XS_OK, "");
        return;
    }
    if (conn != NULL) {
        detail = sqlite3_errmsg(conn);
    } else {
        detail = sqlite3_errstr(rc);
    }
    if (detail == NULL || detail[0] == '\0') {
        detail = status == XS_NO_MEMORY ? "out of memory" : "sqlite error";
    }
    xs__set_error(err, status, detail);
}

int xs__is_busy_rc(int rc)
{
    int primary = rc & 0xff;
    return primary == SQLITE_BUSY || primary == SQLITE_LOCKED;
}

/* Switches the file to WAL. Another connection may hold the lock this needs,
 * so busy/locked outcomes and a non-wal row are retried (500 attempts, 10 ms
 * apart). The caller disables SQLite's busy handler while probing so each
 * attempt fails immediately and the whole retry stays bounded to ~5 s.
 * Returns 1 when the journal mode is wal. */
static int enable_wal(sqlite3 *conn, xs_error *err)
{
    for (int attempt = 0; attempt < 500; attempt++) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(conn, "PRAGMA journal_mode=WAL;", -1,
                                    &stmt, NULL);

        if (rc != SQLITE_OK) {
            sqlite3_finalize(stmt);
            if (xs__is_busy_rc(rc)) {
                xs__sleep_ms(10);
                continue;
            }
            xs__set_error_rc(conn, rc, err);
            return 0;
        }
        rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            const unsigned char *mode = sqlite3_column_text(stmt, 0);
            if (mode != NULL &&
                sqlite3_stricmp((const char *)mode, "wal") == 0) {
                sqlite3_finalize(stmt);
                return 1;
            }
            sqlite3_finalize(stmt);
            xs__sleep_ms(10);
            continue;
        }
        int busy = xs__is_busy_rc(rc);
        if (!busy) {
            xs__set_error_rc(conn, rc, err);
        }
        sqlite3_finalize(stmt);
        if (!busy) {
            return 0;
        }
        xs__sleep_ms(10);
    }
    xs__set_error(err, XS_UNAVAILABLE, "cannot enable WAL journal mode");
    return 0;
}

xs_status xs_open(const char *path, xs_db **out, xs_error *err)
{
    return xs_open_with_sync(path, XS_SYNC_FULL, out, err);
}

xs_status xs_open_with_sync(const char *path, xs_sync_mode sync, xs_db **out,
                            xs_error *err)
{
    xs_status status = XS_UNAVAILABLE;
    xs_db *db;
    sqlite3 *conn = NULL;
    int rc;
    const char *sync_sql;

    if (err != NULL) {
        xs_error_clear(err);
    }
    if (out != NULL) {
        *out = NULL;
    }
    if (sync != XS_SYNC_FULL && sync != XS_SYNC_NORMAL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "invalid synchronous mode");
        return XS_INVALID_ARGUMENT;
    }
    if (path == NULL || path[0] == '\0' || out == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "path and out are required");
        return XS_INVALID_ARGUMENT;
    }
    if (strcmp(path, ":memory:") == 0) {
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "in-memory databases are not supported");
        return XS_INVALID_ARGUMENT;
    }
    if (!xs__path_is_symlink_free(path, err)) {
        return err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
    }

    db = calloc(1, sizeof *db);
    if (db == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return XS_NO_MEMORY;
    }
    xs__mutex_init(&db->pool_mu);
    size_t path_len = strlen(path);
    db->path = malloc(path_len + 1);
    if (db->path == NULL) {
        xs__mutex_destroy(&db->pool_mu);
        free(db);
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return XS_NO_MEMORY;
    }
    memcpy(db->path, path, path_len + 1);

    rc = sqlite3_open_v2(
        path, &conn,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOFOLLOW |
            SQLITE_OPEN_FULLMUTEX,
        NULL);
    if (rc != SQLITE_OK) {
        status = xs__status_from_rc(rc);
        if (conn != NULL) {
            xs__set_error_rc(conn, rc, err);
            sqlite3_close(conn);
        } else {
            xs__set_error(err, status, "cannot open database");
        }
        goto fail;
    }
    db->writer = conn;

    if (!xs__harden_files(path, err)) {
        status = err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
        goto fail;
    }
    /* The WAL probe retries busy/locked itself (500 attempts, 10 ms apart),
     * so disable SQLite's busy handler during the probe. Otherwise each
     * attempt could block for busy_timeout and the total wait would grow to
     * minutes under sustained contention. */
    rc = sqlite3_busy_timeout(conn, 0);
    if (rc != SQLITE_OK) {
        status = xs__status_from_rc(rc);
        xs__set_error_rc(conn, rc, err);
        goto fail;
    }
    if (!enable_wal(conn, err)) {
        status = err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
        goto fail;
    }
    rc = sqlite3_busy_timeout(conn, 5000);
    if (rc != SQLITE_OK) {
        status = xs__status_from_rc(rc);
        xs__set_error_rc(conn, rc, err);
        goto fail;
    }
    rc = sqlite3_exec(conn, "PRAGMA foreign_keys=ON;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        status = xs__status_from_rc(rc);
        xs__set_error_rc(conn, rc, err);
        goto fail;
    }
    sync_sql = sync == XS_SYNC_NORMAL ? "PRAGMA synchronous=NORMAL;"
                                      : "PRAGMA synchronous=FULL;";
    rc = sqlite3_exec(conn, sync_sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        status = xs__status_from_rc(rc);
        xs__set_error_rc(conn, rc, err);
        goto fail;
    }
    if (!xs__harden_files(path, err)) {
        status = err != NULL && err->code != XS_OK ? err->code : XS_UNAVAILABLE;
        goto fail;
    }

    *out = db;
    return XS_OK;

fail:
    if (db->writer != NULL) {
        sqlite3_close(db->writer);
        db->writer = NULL;
    }
    xs__mutex_destroy(&db->pool_mu);
    free(db->path);
    free(db);
    return status;
}

void xs_close(xs_db *db)
{
    if (db == NULL) {
        return;
    }
    for (size_t i = 0; i < db->reader_count; i++) {
        if (db->readers[i] != NULL) {
            (void)sqlite3_close_v2(db->readers[i]);
            db->readers[i] = NULL;
        }
    }
    db->reader_count = 0;
    xs__mutex_destroy(&db->pool_mu);
    if (db->writer != NULL) {
        (void)sqlite3_close_v2(db->writer);
        db->writer = NULL;
    }
    free(db->path);
    free(db);
}

sqlite3 *xs_writer(xs_db *db)
{
    return db != NULL ? db->writer : NULL;
}
