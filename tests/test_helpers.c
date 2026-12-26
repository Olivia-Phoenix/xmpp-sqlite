#include "test_util.h"
#include "xmpp_sqlite.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check_exec(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;

    xs_test_path(path, sizeof path, "helpers_exec");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    conn = xs_writer(db);
    T_ASSERT(conn != NULL);

    xs_error_clear(&err);
    T_ASSERT(xs_exec(NULL, "SELECT 1;", &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    xs_error_clear(&err);
    T_ASSERT(xs_exec(conn, NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_error_clear(&err);
    T_ASSERT(xs_exec(conn, "CREATE TABLE t(id INTEGER PRIMARY KEY, "
                           "s TEXT UNIQUE, b BLOB);", &err) == XS_OK);

    xs_error_clear(&err);
    T_ASSERT(xs_exec(conn, "THIS IS NOT SQL;", &err) == XS_UNAVAILABLE);
    T_ASSERT(err.code == XS_UNAVAILABLE);
    T_ASSERT(err.detail[0] != '\0');

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_prepare_bind_step(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    sqlite3_stmt *stmt = NULL;
    bool has_row = false;

    xs_test_path(path, sizeof path, "helpers_bind");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    conn = xs_writer(db);
    T_ASSERT(xs_exec(conn, "CREATE TABLE t(id INTEGER PRIMARY KEY, "
                           "s TEXT UNIQUE, b BLOB);", &err) == XS_OK);

    T_ASSERT(xs_prepare(conn, "INSERT INTO t(s,b) VALUES (?1, ?2);", &stmt,
                        &err) == XS_OK);
    T_ASSERT(stmt != NULL);
    T_ASSERT(xs_bind_text(stmt, 1, "a", &err) == XS_OK);
    T_ASSERT(xs_bind_blob(stmt, 2, "xy", 2, &err) == XS_OK);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    T_ASSERT(xs_reset(stmt, &err) == XS_OK);

    T_ASSERT(xs_bind_text(stmt, 1, "a", &err) == XS_OK);
    T_ASSERT(xs_step_done(stmt, &err) == XS_CONFLICT);
    T_ASSERT(err.code == XS_CONFLICT);
    T_ASSERT(err.detail[0] != '\0');
    (void)xs_reset(stmt, &err);
    xs_finalize(stmt);
    stmt = NULL;

    T_ASSERT(xs_prepare(conn, "INSERT INTO t(s) VALUES (?1);", &stmt, &err) ==
             XS_OK);
    T_ASSERT(xs_bind_text(stmt, 1, NULL, &err) == XS_OK);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    T_ASSERT(xs_reset(stmt, &err) == XS_OK);
    xs_finalize(stmt);
    stmt = NULL;

    T_ASSERT(xs_prepare(conn, "SELECT COUNT(*) FROM t WHERE s IS NULL;", &stmt,
                        &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    T_ASSERT(sqlite3_column_int(stmt, 0) == 1);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    xs_finalize(stmt);
    stmt = NULL;

    T_ASSERT(xs_prepare(conn, "SELECT ?1;", &stmt, &err) == XS_OK);
    T_ASSERT(xs_bind_int64(stmt, 1, 42, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    T_ASSERT(sqlite3_column_int64(stmt, 0) == 42);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    T_ASSERT(xs_reset(stmt, &err) == XS_OK);

    T_ASSERT(xs_bind_null(stmt, 1, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    T_ASSERT(sqlite3_column_type(stmt, 0) == SQLITE_NULL);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    T_ASSERT(xs_reset(stmt, &err) == XS_OK);

    T_ASSERT(xs_bind_blob(stmt, 1, NULL, 0, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    T_ASSERT(sqlite3_column_type(stmt, 0) == SQLITE_NULL);
    T_ASSERT(xs_step_done(stmt, &err) == XS_OK);
    T_ASSERT(xs_reset(stmt, &err) == XS_OK);

    xs_error_clear(&err);
    T_ASSERT(xs_bind_blob(stmt, 1, NULL, 1, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_bind_blob(stmt, 1, "x", (size_t)INT_MAX + 1u, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_finalize(stmt);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_step_row(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    sqlite3_stmt *stmt = NULL;
    bool has_row = false;
    int values[2] = {0, 0};

    xs_test_path(path, sizeof path, "helpers_rows");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    conn = xs_writer(db);
    T_ASSERT(conn != NULL);

    T_ASSERT(xs_prepare(conn, "SELECT 1 UNION ALL SELECT 2;", &stmt, &err) ==
             XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    values[0] = sqlite3_column_int(stmt, 0);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    values[1] = sqlite3_column_int(stmt, 0);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(!has_row);
    T_ASSERT(values[0] == 1);
    T_ASSERT(values[1] == 2);
    xs_finalize(stmt);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_dup_column_text(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    sqlite3_stmt *stmt = NULL;
    bool has_row = false;
    char *out = (char *)0x1;
    char *copy = NULL;

    xs_test_path(path, sizeof path, "helpers_text");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    conn = xs_writer(db);
    T_ASSERT(conn != NULL);

    T_ASSERT(xs_prepare(conn, "SELECT NULL;", &stmt, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    out = (char *)0x1;
    xs_error_clear(&err);
    T_ASSERT(xs_dup_column_text(stmt, 0, true, &out, &err) == XS_UNAVAILABLE);
    T_ASSERT(out == NULL);
    T_ASSERT(err.code == XS_UNAVAILABLE);
    T_ASSERT(err.detail[0] != '\0');
    xs_finalize(stmt);

    T_ASSERT(xs_prepare(conn, "SELECT NULL;", &stmt, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    out = (char *)0x1;
    T_ASSERT(xs_dup_column_text(stmt, 0, false, &out, &err) == XS_OK);
    T_ASSERT(out == NULL);
    xs_finalize(stmt);

    T_ASSERT(xs_prepare(conn, "SELECT 'hello';", &stmt, &err) == XS_OK);
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK);
    T_ASSERT(has_row);
    out = NULL;
    T_ASSERT(xs_dup_column_text(stmt, 0, true, &out, &err) == XS_OK);
    T_ASSERT(out != NULL);
    T_ASSERT(strcmp(out, "hello") == 0);
    free(out);
    xs_finalize(stmt);

    T_ASSERT(xs_strdup(NULL) == NULL);
    copy = xs_strdup("x");
    T_ASSERT(copy != NULL);
    T_ASSERT(strcmp(copy, "x") == 0);
    free(copy);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_version_and_integrity(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    int version = -1;

    xs_test_path(path, sizeof path, "helpers_pragma");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    conn = xs_writer(db);
    T_ASSERT(conn != NULL);

    T_ASSERT(xs_read_user_version(conn, &version, &err) == XS_OK);
    T_ASSERT(version == 0);

    T_ASSERT(xs_exec(conn, "PRAGMA user_version=7;", &err) == XS_OK);
    version = 0;
    T_ASSERT(xs_read_user_version(conn, &version, &err) == XS_OK);
    T_ASSERT(version == 7);

    T_ASSERT(xs_check_integrity(conn, true, &err) == XS_OK);
    T_ASSERT(xs_check_integrity(conn, false, &err) == XS_OK);

    xs_error_clear(&err);
    T_ASSERT(xs_read_user_version(NULL, &version, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_check_integrity(NULL, false, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_null_args(void)
{
    xs_error err;
    sqlite3_stmt *stmt = NULL;
    bool has_row = true;
    char *out = (char *)0x1;
    int version = -1;

    xs_finalize(NULL);

    xs_error_clear(&err);
    T_ASSERT(xs_prepare(NULL, "SELECT 1;", &stmt, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(stmt == NULL);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    xs_error_clear(&err);
    T_ASSERT(xs_prepare(NULL, NULL, &stmt, &err) == XS_INVALID_ARGUMENT);

    xs_error_clear(&err);
    T_ASSERT(xs_bind_text(NULL, 1, "x", &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_bind_blob(NULL, 1, "x", 1, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_bind_int64(NULL, 1, 1, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_bind_null(NULL, 1, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_step_done(NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_step_row(NULL, &has_row, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(!has_row);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_reset(NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_error_clear(&err);
    T_ASSERT(xs_dup_column_text(NULL, 0, true, &out, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(out == NULL);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_error_clear(&err);
    T_ASSERT(xs_dup_column_text(NULL, 0, true, NULL, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_error_clear(&err);
    T_ASSERT(xs_read_user_version(NULL, &version, &err) ==
             XS_INVALID_ARGUMENT);
    xs_error_clear(&err);
    T_ASSERT(xs_check_integrity(NULL, true, &err) == XS_INVALID_ARGUMENT);
    return 0;
}

int main(void)
{
    int failed = 0;

    if (check_exec() != 0) {
        failed = 1;
    }
    if (check_prepare_bind_step() != 0) {
        failed = 1;
    }
    if (check_step_row() != 0) {
        failed = 1;
    }
    if (check_dup_column_text() != 0) {
        failed = 1;
    }
    if (check_version_and_integrity() != 0) {
        failed = 1;
    }
    if (check_null_args() != 0) {
        failed = 1;
    }
    return failed ? 1 : 0;
}
