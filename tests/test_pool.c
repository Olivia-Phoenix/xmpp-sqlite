#include "test_util.h"
#include "xmpp_sqlite.h"

#include <stdio.h>
#include <string.h>

static int exec_fails(sqlite3 *conn, const char *sql)
{
    return sqlite3_exec(conn, sql, NULL, NULL, NULL) != SQLITE_OK;
}

static int query_int(sqlite3 *conn, const char *sql, int *out)
{
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fprintf(stderr, "prepare failed: %s: %s\n", sql, sqlite3_errmsg(conn));
        return 1;
    }
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        fprintf(stderr, "no row: %s\n", sql);
        sqlite3_finalize(stmt);
        return 1;
    }
    *out = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return 0;
}

static int check_fresh_stats(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    size_t idle = 99;
    uint64_t opened = 99;

    xs_test_path(path, sizeof path, "pool_fresh");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);

    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 0);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_acquire_release(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    size_t idle = 99;
    uint64_t opened = 99;
    int value = -1;

    xs_test_path(path, sizeof path, "pool_reuse");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);

    T_ASSERT(xs_reader_acquire(db, &conn, &err) == XS_OK);
    T_ASSERT(conn != NULL);
    T_ASSERT(query_int(conn, "PRAGMA query_only;", &value) == 0);
    T_ASSERT(value == 1);
    value = -1;
    T_ASSERT(query_int(conn, "PRAGMA foreign_keys;", &value) == 0);
    T_ASSERT(value == 1);
    value = -1;
    T_ASSERT(query_int(conn, "PRAGMA busy_timeout;", &value) == 0);
    T_ASSERT(value == 5000);
    T_ASSERT(exec_fails(conn, "CREATE TABLE rogue(x);"));

    xs_reader_release(db, conn);
    conn = NULL;
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 1);
    T_ASSERT(opened == 1);

    T_ASSERT(xs_reader_acquire(db, &conn, &err) == XS_OK);
    T_ASSERT(conn != NULL);
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 1);

    xs_reader_release(db, conn);
    conn = NULL;
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 1);
    T_ASSERT(opened == 1);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_discard(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = NULL;
    size_t idle = 99;
    uint64_t opened = 99;

    xs_test_path(path, sizeof path, "pool_discard");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);

    T_ASSERT(xs_reader_acquire(db, &conn, &err) == XS_OK);
    T_ASSERT(conn != NULL);
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 1);

    xs_reader_discard(db, conn);
    conn = NULL;
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 1);

    T_ASSERT(xs_reader_acquire(db, &conn, &err) == XS_OK);
    T_ASSERT(conn != NULL);
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 2);

    xs_reader_release(db, conn);
    conn = NULL;
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == 1);
    T_ASSERT(opened == 2);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_cap(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conns[XS_READ_POOL_MAX + 1];
    size_t idle = 99;
    uint64_t opened = 99;

    memset(conns, 0, sizeof conns);
    xs_test_path(path, sizeof path, "pool_cap");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);

    for (size_t i = 0; i <= XS_READ_POOL_MAX; i++) {
        T_ASSERT(xs_reader_acquire(db, &conns[i], &err) == XS_OK);
        T_ASSERT(conns[i] != NULL);
    }
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(opened == (uint64_t)XS_READ_POOL_MAX + 1u);
    T_ASSERT(idle == 0);

    for (size_t i = 0; i <= XS_READ_POOL_MAX; i++) {
        xs_reader_release(db, conns[i]);
        conns[i] = NULL;
    }
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(idle == XS_READ_POOL_MAX);
    T_ASSERT(opened == (uint64_t)XS_READ_POOL_MAX + 1u);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_null_args(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn = (sqlite3 *)0x1;
    size_t idle = 99;
    uint64_t opened = 99;

    xs_pool_stats(NULL, &idle, &opened);
    T_ASSERT(idle == 0);
    T_ASSERT(opened == 0);
    xs_pool_stats(NULL, NULL, NULL);

    xs_error_clear(&err);
    T_ASSERT(xs_reader_acquire(NULL, &conn, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(conn == NULL);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    xs_error_clear(&err);
    T_ASSERT(xs_reader_acquire(NULL, NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);

    xs_test_path(path, sizeof path, "pool_null_args");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);

    conn = (sqlite3 *)0x1;
    xs_error_clear(&err);
    T_ASSERT(xs_reader_acquire(db, NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);

    xs_reader_release(NULL, NULL);
    xs_reader_discard(NULL, NULL);
    return 0;
}

int main(void)
{
    int failed = 0;

    if (check_fresh_stats() != 0) {
        failed = 1;
    }
    if (check_acquire_release() != 0) {
        failed = 1;
    }
    if (check_discard() != 0) {
        failed = 1;
    }
    if (check_cap() != 0) {
        failed = 1;
    }
    if (check_null_args() != 0) {
        failed = 1;
    }
    return failed ? 1 : 0;
}
