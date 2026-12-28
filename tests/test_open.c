#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "test_util.h"
#include "xmpp_sqlite.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

static int raw_exec(sqlite3 *conn, const char *sql)
{
    char *msg = NULL;

    if (sqlite3_exec(conn, sql, NULL, NULL, &msg) != SQLITE_OK) {
        fprintf(stderr, "sql failed: %s: %s\n", sql, msg ? msg : "?");
        sqlite3_free(msg);
        return 1;
    }
    return 0;
}

static int query_text(sqlite3 *conn, const char *sql, char *out, size_t cap)
{
    sqlite3_stmt *stmt = NULL;
    const unsigned char *text;

    if (sqlite3_prepare_v2(conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fprintf(stderr, "prepare failed: %s: %s\n", sql, sqlite3_errmsg(conn));
        return 1;
    }
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        fprintf(stderr, "no row: %s\n", sql);
        sqlite3_finalize(stmt);
        return 1;
    }
    text = sqlite3_column_text(stmt, 0);
    if (text == NULL) {
        text = (const unsigned char *)"";
    }
    (void)snprintf(out, cap, "%s", (const char *)text);
    sqlite3_finalize(stmt);
    return 0;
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

static int check_version_and_errors(void)
{
    xs_error err;
    xs_db *db = (xs_db *)0x1;
    char path[1024];

    T_ASSERT(strcmp(xs_version(), XS_VERSION_STRING) == 0);

    memset(&err, 0x5a, sizeof err);
    xs_error_clear(&err);
    T_ASSERT(err.code == XS_OK);
    T_ASSERT(err.detail[0] == '\0');
    xs_error_clear(NULL);

    T_ASSERT(xs_writer(NULL) == NULL);
    xs_close(NULL);

    T_ASSERT(xs_open(NULL, &db, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(db == NULL);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    db = (xs_db *)0x1;
    T_ASSERT(xs_open("", &db, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(db == NULL);
    T_ASSERT(err.detail[0] != '\0');

    db = (xs_db *)0x1;
    T_ASSERT(xs_open(":memory:", &db, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(db == NULL);
    T_ASSERT(err.detail[0] != '\0');

    xs_test_path(path, sizeof path, "open_null_out");
    T_ASSERT(xs_open(path, NULL, &err) == XS_INVALID_ARGUMENT);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');

    T_ASSERT(xs_open(NULL, &db, NULL) == XS_INVALID_ARGUMENT);
    return 0;
}

static int check_fresh_open(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    sqlite3 *conn;
    char mode[32];
    int value = -1;

    xs_test_path(path, sizeof path, "open_fresh");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);

    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    T_ASSERT(db != NULL);
    conn = xs_writer(db);
    T_ASSERT(conn != NULL);

    T_ASSERT(query_text(conn, "PRAGMA journal_mode;", mode, sizeof mode) == 0);
    T_ASSERT(strcmp(mode, "wal") == 0);
    T_ASSERT(query_int(conn, "PRAGMA foreign_keys;", &value) == 0);
    T_ASSERT(value == 1);
    T_ASSERT(query_int(conn, "PRAGMA synchronous;", &value) == 0);
    T_ASSERT(value == 2);
    T_ASSERT(query_int(conn, "PRAGMA busy_timeout;", &value) == 0);
    T_ASSERT(value == 5000);
    T_ASSERT(raw_exec(conn, "CREATE TABLE t(x);") == 0);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_sync_modes(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = (xs_db *)0x1;
    int value = -1;

    xs_test_path(path, sizeof path, "open_sync_normal");
    T_ASSERT(xs_test_remove_db(path) == 0);
    T_ASSERT(xs_open_with_sync(path, XS_SYNC_NORMAL, &db, &err) == XS_OK);
    T_ASSERT(db != NULL);
    T_ASSERT(query_int(xs_writer(db), "PRAGMA synchronous;", &value) == 0);
    T_ASSERT(value == 1);
    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);

    db = (xs_db *)0x1;
    xs_error_clear(&err);
    T_ASSERT(xs_open_with_sync(path, (xs_sync_mode)2, &db, &err) ==
             XS_INVALID_ARGUMENT);
    T_ASSERT(db == NULL);
    T_ASSERT(err.code == XS_INVALID_ARGUMENT);
    T_ASSERT(err.detail[0] != '\0');
    return 0;
}

#ifndef _WIN32
static int check_private_file(const char *path)
{
    struct stat st;

    T_ASSERT(stat(path, &st) == 0);
    T_ASSERT((st.st_mode & 077) == 0);
    return 0;
}

static int check_permissions(void)
{
    char path[1024];
    char aux[1100];
    const char *dir = xs_test_perm_dir();
    xs_error err;
    xs_db *db = NULL;

    if (dir[0] == '\0') {
        xs_test_path(path, sizeof path, "open_perms");
    } else {
        (void)snprintf(path, sizeof path, "%s/xs_open_perms.db", dir);
    }
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);

    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    T_ASSERT(raw_exec(xs_writer(db),
                      "CREATE TABLE t(x); INSERT INTO t VALUES (1);") == 0);
    T_ASSERT(check_private_file(path) == 0);
    (void)snprintf(aux, sizeof aux, "%s-wal", path);
    T_ASSERT(check_private_file(aux) == 0);
    (void)snprintf(aux, sizeof aux, "%s-shm", path);
    T_ASSERT(check_private_file(aux) == 0);

    /* Re-opening tightens an existing permissive file. */
    T_ASSERT(chmod(path, 0644) == 0);
    xs_close(db);
    db = NULL;
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    T_ASSERT(check_private_file(path) == 0);
    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_symlinks(void)
{
    char target[1024];
    char link[1024];
    char dangling[1024];
    char missing[1024];
    char real_dir[1024];
    char dir_link[1024];
    char parent_path[1200];
    char plain_dir[1024];
    char plain_path[1200];
    xs_error err;
    xs_db *db = NULL;

    xs_test_path(target, sizeof target, "open_symlink_target");
    xs_test_path(link, sizeof link, "open_symlink_link");
    xs_test_path(dangling, sizeof dangling, "open_symlink_dangling");
    xs_test_path(missing, sizeof missing, "open_symlink_missing");
    T_ASSERT(xs_test_remove_db(target) == 0);
    T_ASSERT(xs_test_remove_db(link) == 0);
    T_ASSERT(xs_test_remove_db(dangling) == 0);
    T_ASSERT(xs_test_remove_db(missing) == 0);

    xs_error_clear(&err);
    T_ASSERT(xs_open(target, &db, &err) == XS_OK);
    xs_close(db);
    db = NULL;
    T_ASSERT(symlink(target, link) == 0);

    /* Final symlink to an existing target is refused. */
    xs_error_clear(&err);
    T_ASSERT(xs_open(link, &db, &err) == XS_UNAVAILABLE);
    T_ASSERT(db == NULL);
    T_ASSERT(err.code == XS_UNAVAILABLE);
    T_ASSERT(err.detail[0] != '\0');
    T_ASSERT(unlink(link) == 0);

    /* Dangling final symlink is refused without creating the target. */
    T_ASSERT(symlink(missing, dangling) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(dangling, &db, &err) == XS_UNAVAILABLE);
    T_ASSERT(db == NULL);
    T_ASSERT(access(missing, F_OK) != 0);
    T_ASSERT(unlink(dangling) == 0);

    /* Parent-directory symlink is refused without creating a database. */
    xs_test_path(real_dir, sizeof real_dir, "open_symlink_real_dir");
    xs_test_path(dir_link, sizeof dir_link, "open_symlink_dir_link");
    (void)snprintf(parent_path, sizeof parent_path, "%s/plain.db", real_dir);
    xs_test_remove_db(parent_path);
    T_ASSERT(xs_test_remove_db(real_dir) == 0);
    T_ASSERT(xs_test_remove_db(dir_link) == 0);
    T_ASSERT(mkdir(real_dir, 0700) == 0);
    T_ASSERT(symlink(real_dir, dir_link) == 0);
    (void)snprintf(parent_path, sizeof parent_path, "%s/plain.db", dir_link);
    xs_error_clear(&err);
    T_ASSERT(xs_open(parent_path, &db, &err) == XS_UNAVAILABLE);
    T_ASSERT(db == NULL);
    (void)snprintf(parent_path, sizeof parent_path, "%s/plain.db", real_dir);
    T_ASSERT(access(parent_path, F_OK) != 0);
    T_ASSERT(unlink(dir_link) == 0);
    T_ASSERT(xs_test_remove_db(real_dir) == 0);

    /* A normal missing file in a real directory opens. */
    xs_test_path(plain_dir, sizeof plain_dir, "open_plain_dir");
    (void)snprintf(plain_path, sizeof plain_path, "%s/plain.db", plain_dir);
    xs_test_remove_db(plain_path);
    T_ASSERT(xs_test_remove_db(plain_dir) == 0);
    T_ASSERT(mkdir(plain_dir, 0700) == 0);
    (void)snprintf(plain_path, sizeof plain_path, "%s/plain.db", plain_dir);
    xs_test_remove_db(plain_path);
    xs_error_clear(&err);
    T_ASSERT(xs_open(plain_path, &db, &err) == XS_OK);
    xs_close(db);
    xs_test_remove_db(plain_path);
    T_ASSERT(xs_test_remove_db(plain_dir) == 0);
    T_ASSERT(xs_test_remove_db(target) == 0);
    return 0;
}

typedef struct {
    sqlite3 *conn;
    atomic_int release;
} wal_hold_ctx;

static void wal_sleep_ms(unsigned ms)
{
    struct timespec ts;

    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        /* Interrupted: nanosleep updated ts with the remaining time. */
    }
}

static long elapsed_ms(const struct timespec *start, const struct timespec *end)
{
    return (long)(end->tv_sec - start->tv_sec) * 1000L +
           (long)((end->tv_nsec - start->tv_nsec) / 1000000L);
}

static void *wal_hold_thread(void *arg)
{
    wal_hold_ctx *ctx = (wal_hold_ctx *)arg;

    /* Hold the exclusive lock until the main thread has observed xs_open's
     * bounded retry window elapse (or released it for the success case). */
    while (!atomic_load(&ctx->release)) {
        wal_sleep_ms(10);
    }
    (void)raw_exec(ctx->conn, "ROLLBACK;");
    sqlite3_close(ctx->conn);
    ctx->conn = NULL;
    return NULL;
}

static int open_and_lock(const char *path, sqlite3 **out)
{
    sqlite3 *raw = NULL;

    T_ASSERT(sqlite3_open_v2(path, &raw,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) == SQLITE_OK);
    T_ASSERT(raw_exec(raw, "CREATE TABLE t(x);") == 0);
    sqlite3_close(raw);
    raw = NULL;

    T_ASSERT(sqlite3_open_v2(path, &raw,
        SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK);
    T_ASSERT(raw_exec(raw, "BEGIN EXCLUSIVE;") == 0);
    *out = raw;
    return 0;
}

static int check_wal_contention_release(void)
{
    char path[1024];
    sqlite3 *raw = NULL;
    wal_hold_ctx ctx;
    pthread_t thread;
    xs_error err;
    xs_db *db = NULL;
    xs_status status;

    xs_test_path(path, sizeof path, "open_wal_release");
    T_ASSERT(xs_test_remove_db(path) == 0);
    T_ASSERT(open_and_lock(path, &raw) == 0);

    ctx.conn = raw;
    atomic_init(&ctx.release, 0);
    T_ASSERT(pthread_create(&thread, NULL, wal_hold_thread, &ctx) == 0);

    /* Release the competing lock well inside the ~5 s retry window so
     * xs_open must retry and succeed. */
    wal_sleep_ms(150);
    atomic_store(&ctx.release, 1);

    xs_error_clear(&err);
    status = xs_open(path, &db, &err);
    T_ASSERT(pthread_join(thread, NULL) == 0);
    if (status != XS_OK) {
        fprintf(stderr, "xs_open under contention failed: %d: %s\n",
                (int)status, err.detail);
    }
    T_ASSERT(status == XS_OK);
    T_ASSERT(db != NULL);
    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

static int check_wal_contention_timeout(void)
{
    char path[1024];
    sqlite3 *raw = NULL;
    wal_hold_ctx ctx;
    pthread_t thread;
    xs_error err;
    xs_db *db = NULL;
    xs_status status;
    struct timespec start;
    struct timespec end;
    long ms;

    xs_test_path(path, sizeof path, "open_wal_timeout");
    T_ASSERT(xs_test_remove_db(path) == 0);
    T_ASSERT(open_and_lock(path, &raw) == 0);

    ctx.conn = raw;
    atomic_init(&ctx.release, 0);
    T_ASSERT(pthread_create(&thread, NULL, wal_hold_thread, &ctx) == 0);

    xs_error_clear(&err);
    T_ASSERT(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    status = xs_open(path, &db, &err);
    T_ASSERT(clock_gettime(CLOCK_MONOTONIC, &end) == 0);

    /* Release the competing lock only after xs_open has returned. */
    atomic_store(&ctx.release, 1);
    T_ASSERT(pthread_join(thread, NULL) == 0);
    ms = elapsed_ms(&start, &end);

    T_ASSERT(status == XS_UNAVAILABLE);
    T_ASSERT(db == NULL);
    T_ASSERT(err.code == XS_UNAVAILABLE);
    T_ASSERT(err.detail[0] != '\0');
    /* Bounded by the 500 x 10 ms retry window, not 5 s per attempt. */
    T_ASSERT(ms >= 4000);
    T_ASSERT(ms <= 15000);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}
#endif

int main(void)
{
    int failed = 0;

    if (check_version_and_errors() != 0) {
        failed = 1;
    }
    if (check_fresh_open() != 0) {
        failed = 1;
    }
    if (check_sync_modes() != 0) {
        failed = 1;
    }
#ifndef _WIN32
    if (check_permissions() != 0) {
        failed = 1;
    }
    if (check_symlinks() != 0) {
        failed = 1;
    }
    if (check_wal_contention_release() != 0) {
        failed = 1;
    }
    if (check_wal_contention_timeout() != 0) {
        failed = 1;
    }
#endif
    return failed ? 1 : 0;
}
