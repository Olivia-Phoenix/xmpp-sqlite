#include "xs_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void clear_error(xs_error *err)
{
    if (err != NULL) {
        xs_error_clear(err);
    }
}

static xs_status require_stmt(sqlite3_stmt *stmt, xs_error *err)
{
    if (stmt == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "statement is required");
        return XS_INVALID_ARGUMENT;
    }
    return XS_OK;
}

static xs_status bind_result(sqlite3_stmt *stmt, int rc, xs_error *err)
{
    xs_status status;

    if (rc == SQLITE_OK) {
        return XS_OK;
    }
    status = xs__status_from_rc(rc);
    xs__set_error_rc(sqlite3_db_handle(stmt), rc, err);
    return status;
}

static xs_status step_result(sqlite3_stmt *stmt, int rc, xs_error *err)
{
    xs_status status;

    if (rc == SQLITE_OK) {
        xs__set_error(err, XS_UNAVAILABLE, "sqlite step returned OK");
        return XS_UNAVAILABLE;
    }
    status = xs__status_from_rc(rc);
    xs__set_error_rc(sqlite3_db_handle(stmt), rc, err);
    return status;
}

xs_status xs_exec(sqlite3 *conn, const char *sql, xs_error *err)
{
    int rc;

    clear_error(err);
    if (conn == NULL || sql == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "conn and sql are required");
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_exec(conn, sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        xs_status status = xs__status_from_rc(rc);
        xs__set_error_rc(conn, rc, err);
        return status;
    }
    return XS_OK;
}

xs_status xs_prepare(sqlite3 *conn, const char *sql, sqlite3_stmt **out,
                     xs_error *err)
{
    sqlite3_stmt *stmt = NULL;
    int rc;

    clear_error(err);
    if (out != NULL) {
        *out = NULL;
    }
    if (conn == NULL || sql == NULL || out == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "conn, sql and out are required");
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_prepare_v2(conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        xs_status status = xs__status_from_rc(rc);
        if (stmt != NULL) {
            (void)sqlite3_finalize(stmt);
        }
        xs__set_error_rc(conn, rc, err);
        return status;
    }
    if (stmt == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "SQL statement is empty");
        return XS_INVALID_ARGUMENT;
    }
    *out = stmt;
    return XS_OK;
}

xs_status xs_bind_text(sqlite3_stmt *stmt, int idx, const char *s,
                       xs_error *err)
{
    int rc;

    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    if (s == NULL) {
        rc = sqlite3_bind_null(stmt, idx);
    } else {
        rc = sqlite3_bind_text(stmt, idx, s, -1, SQLITE_TRANSIENT);
    }
    return bind_result(stmt, rc, err);
}

xs_status xs_bind_blob(sqlite3_stmt *stmt, int idx, const void *data,
                       size_t len, xs_error *err)
{
    int rc;

    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    if (data == NULL) {
        if (len == 0) {
            return bind_result(stmt, sqlite3_bind_null(stmt, idx), err);
        }
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "blob data is NULL with non-zero length");
        return XS_INVALID_ARGUMENT;
    }
    if (len > (size_t)INT_MAX) {
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "blob length exceeds INT_MAX");
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_bind_blob(stmt, idx, data, (int)len, SQLITE_TRANSIENT);
    return bind_result(stmt, rc, err);
}

xs_status xs_bind_int64(sqlite3_stmt *stmt, int idx, int64_t value,
                        xs_error *err)
{
    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    return bind_result(stmt, sqlite3_bind_int64(stmt, idx, value), err);
}

xs_status xs_bind_null(sqlite3_stmt *stmt, int idx, xs_error *err)
{
    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    return bind_result(stmt, sqlite3_bind_null(stmt, idx), err);
}

xs_status xs_step_done(sqlite3_stmt *stmt, xs_error *err)
{
    int rc;

    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        return XS_OK;
    }
    return step_result(stmt, rc, err);
}

xs_status xs_step_row(sqlite3_stmt *stmt, bool *has_row, xs_error *err)
{
    int rc;

    clear_error(err);
    if (has_row != NULL) {
        *has_row = false;
    }
    if (stmt == NULL || has_row == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "statement and has_row are required");
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        *has_row = true;
        return XS_OK;
    }
    if (rc == SQLITE_DONE) {
        return XS_OK;
    }
    return step_result(stmt, rc, err);
}

xs_status xs_reset(sqlite3_stmt *stmt, xs_error *err)
{
    int rc;
    int bind_rc;

    clear_error(err);
    if (require_stmt(stmt, err) != XS_OK) {
        return XS_INVALID_ARGUMENT;
    }
    rc = sqlite3_reset(stmt);
    bind_rc = sqlite3_clear_bindings(stmt);
    if (rc != SQLITE_OK) {
        xs_status status = xs__status_from_rc(rc);
        xs__set_error_rc(sqlite3_db_handle(stmt), rc, err);
        return status;
    }
    if (bind_rc != SQLITE_OK) {
        xs_status status = xs__status_from_rc(bind_rc);
        xs__set_error_rc(sqlite3_db_handle(stmt), bind_rc, err);
        return status;
    }
    return XS_OK;
}

void xs_finalize(sqlite3_stmt *stmt)
{
    if (stmt != NULL) {
        (void)sqlite3_finalize(stmt);
    }
}

xs_status xs_dup_column_text(sqlite3_stmt *stmt, int col, bool required,
                             char **out, xs_error *err)
{
    const unsigned char *text;
    char *copy;
    int n;

    clear_error(err);
    if (out != NULL) {
        *out = NULL;
    }
    if (stmt == NULL || out == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT,
                      "statement and out are required");
        return XS_INVALID_ARGUMENT;
    }
    if (sqlite3_column_type(stmt, col) == SQLITE_NULL) {
        if (required) {
            xs__set_error(err, XS_UNAVAILABLE, "column is NULL");
            return XS_UNAVAILABLE;
        }
        return XS_OK;
    }
    text = sqlite3_column_text(stmt, col);
    if (text == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return XS_NO_MEMORY;
    }
    n = sqlite3_column_bytes(stmt, col);
    if (n < 0) {
        n = 0;
    }
    copy = malloc((size_t)n + 1);
    if (copy == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return XS_NO_MEMORY;
    }
    memcpy(copy, text, (size_t)n);
    copy[n] = '\0';
    *out = copy;
    return XS_OK;
}

char *xs_strdup(const char *s)
{
    size_t len;
    char *copy;

    if (s == NULL) {
        return NULL;
    }
    len = strlen(s);
    copy = malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, len + 1);
    return copy;
}

xs_status xs_read_user_version(sqlite3 *conn, int *out, xs_error *err)
{
    sqlite3_stmt *stmt = NULL;
    xs_status status;
    bool has_row = false;

    clear_error(err);
    if (out != NULL) {
        *out = 0;
    }
    if (conn == NULL || out == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "conn and out are required");
        return XS_INVALID_ARGUMENT;
    }
    status = xs_prepare(conn, "PRAGMA user_version;", &stmt, err);
    if (status != XS_OK) {
        return status;
    }
    status = xs_step_row(stmt, &has_row, err);
    if (status == XS_OK && !has_row) {
        xs__set_error(err, XS_UNAVAILABLE,
                      "PRAGMA user_version returned no row");
        status = XS_UNAVAILABLE;
    }
    if (status == XS_OK) {
        *out = sqlite3_column_int(stmt, 0);
        status = xs_step_done(stmt, err);
    }
    xs_finalize(stmt);
    return status;
}

xs_status xs_check_integrity(sqlite3 *conn, bool quick, xs_error *err)
{
    sqlite3_stmt *stmt = NULL;
    xs_status status;
    bool has_row = false;

    clear_error(err);
    if (conn == NULL) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "conn is required");
        return XS_INVALID_ARGUMENT;
    }
    status = xs_prepare(conn,
                        quick ? "PRAGMA quick_check;"
                              : "PRAGMA integrity_check;",
                        &stmt, err);
    if (status != XS_OK) {
        return status;
    }
    status = xs_step_row(stmt, &has_row, err);
    if (status == XS_OK && !has_row) {
        xs__set_error(err, XS_UNAVAILABLE,
                      "integrity check returned no rows");
        status = XS_UNAVAILABLE;
    }
    if (status == XS_OK) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);

        if (text == NULL || strcmp((const char *)text, "ok") != 0) {
            xs__set_error(err, XS_UNAVAILABLE,
                          text != NULL && text[0] != '\0'
                              ? (const char *)text
                              : "integrity check failed");
            status = XS_UNAVAILABLE;
        }
    }
    if (status == XS_OK) {
        status = xs_step_row(stmt, &has_row, err);
        if (status == XS_OK && has_row) {
            xs__set_error(err, XS_UNAVAILABLE,
                          "integrity check returned multiple rows");
            status = XS_UNAVAILABLE;
        }
    }
    xs_finalize(stmt);
    return status;
}
