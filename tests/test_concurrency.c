#include "test_util.h"
#include "xmpp_sqlite.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

enum { READER_THREADS = 4, WRITER_ROWS = 120, MAX_READER_ROUNDS = 100000 };

#ifdef _WIN32
typedef SRWLOCK test_mutex;
static void test_mutex_init(test_mutex *m) { InitializeSRWLock(m); }
static void test_mutex_destroy(test_mutex *m) { (void)m; }
static void test_mutex_lock(test_mutex *m) { AcquireSRWLockExclusive(m); }
static void test_mutex_unlock(test_mutex *m) { ReleaseSRWLockExclusive(m); }
#else
typedef pthread_mutex_t test_mutex;
static void test_mutex_init(test_mutex *m)
{
    (void)pthread_mutex_init(m, NULL);
}
static void test_mutex_destroy(test_mutex *m)
{
    (void)pthread_mutex_destroy(m);
}
static void test_mutex_lock(test_mutex *m) { (void)pthread_mutex_lock(m); }
static void test_mutex_unlock(test_mutex *m) { (void)pthread_mutex_unlock(m); }
#endif

#ifdef _WIN32
typedef struct {
    void (*fn)(void *);
    void *arg;
    HANDLE start;
} win_ctx;

static DWORD WINAPI win_entry(LPVOID vp)
{
    win_ctx *ctx = vp;
    (void)WaitForSingleObject(ctx->start, INFINITE);
    ctx->fn(ctx->arg);
    return 0;
}

static int run_threads(size_t count, void (*fn)(void *), void *const *args)
{
    if (count == 0 || count > (size_t)MAXIMUM_WAIT_OBJECTS || fn == NULL ||
        args == NULL) {
        return 1;
    }
    HANDLE start = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (start == NULL) {
        return 1;
    }
    win_ctx *ctxs = calloc(count, sizeof(*ctxs));
    HANDLE *threads = calloc(count, sizeof(*threads));
    if (ctxs == NULL || threads == NULL) {
        free(ctxs);
        free(threads);
        CloseHandle(start);
        return 1;
    }
    size_t created = 0;
    for (size_t i = 0; i < count; i++) {
        ctxs[i].fn = fn;
        ctxs[i].arg = args[i];
        ctxs[i].start = start;
        threads[i] = CreateThread(NULL, 0, win_entry, &ctxs[i], 0, NULL);
        if (threads[i] == NULL) {
            (void)SetEvent(start);
            for (size_t j = 0; j < created; j++) {
                (void)WaitForSingleObject(threads[j], INFINITE);
                CloseHandle(threads[j]);
            }
            free(ctxs);
            free(threads);
            CloseHandle(start);
            return 1;
        }
        created++;
    }
    (void)SetEvent(start);
    DWORD wait = WaitForMultipleObjects((DWORD)count, threads, TRUE, INFINITE);
    for (size_t i = 0; i < count; i++) {
        CloseHandle(threads[i]);
    }
    free(ctxs);
    free(threads);
    CloseHandle(start);
    return wait == WAIT_OBJECT_0 ? 0 : 1;
}
#else
typedef struct {
    void (*fn)(void *);
    void *arg;
    pthread_mutex_t *mutex;
    pthread_cond_t *cond;
    size_t *arrived;
    size_t target;
} posix_ctx;

static void *posix_entry(void *vp)
{
    posix_ctx *ctx = vp;
    pthread_mutex_lock(ctx->mutex);
    (*ctx->arrived)++;
    pthread_cond_broadcast(ctx->cond);
    while (*ctx->arrived < ctx->target) {
        pthread_cond_wait(ctx->cond, ctx->mutex);
    }
    pthread_mutex_unlock(ctx->mutex);
    ctx->fn(ctx->arg);
    return NULL;
}

static int run_threads(size_t count, void (*fn)(void *), void *const *args)
{
    if (count == 0 || count > 64 || fn == NULL || args == NULL) {
        return 1;
    }
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    if (pthread_mutex_init(&mutex, NULL) != 0) {
        return 1;
    }
    if (pthread_cond_init(&cond, NULL) != 0) {
        pthread_mutex_destroy(&mutex);
        return 1;
    }
    posix_ctx *ctxs = calloc(count, sizeof(*ctxs));
    pthread_t *threads = calloc(count, sizeof(*threads));
    if (ctxs == NULL || threads == NULL) {
        free(ctxs);
        free(threads);
        pthread_cond_destroy(&cond);
        pthread_mutex_destroy(&mutex);
        return 1;
    }
    size_t arrived = 0;
    size_t created = 0;
    for (size_t i = 0; i < count; i++) {
        ctxs[i].fn = fn;
        ctxs[i].arg = args[i];
        ctxs[i].mutex = &mutex;
        ctxs[i].cond = &cond;
        ctxs[i].arrived = &arrived;
        ctxs[i].target = count;
        if (pthread_create(&threads[i], NULL, posix_entry, &ctxs[i]) != 0) {
            pthread_mutex_lock(&mutex);
            arrived = count;
            pthread_cond_broadcast(&cond);
            pthread_mutex_unlock(&mutex);
            for (size_t j = 0; j < created; j++) {
                (void)pthread_join(threads[j], NULL);
            }
            free(ctxs);
            free(threads);
            pthread_cond_destroy(&cond);
            pthread_mutex_destroy(&mutex);
            return 1;
        }
        created++;
    }
    int ok = 1;
    for (size_t i = 0; i < count; i++) {
        if (pthread_join(threads[i], NULL) != 0) {
            ok = 0;
        }
    }
    free(ctxs);
    free(threads);
    pthread_cond_destroy(&cond);
    pthread_mutex_destroy(&mutex);
    return ok ? 0 : 1;
}
#endif

typedef struct {
    xs_db *db;
    sqlite3 *writer;
    test_mutex mu;
    int writer_done;
    sqlite3 *active[READER_THREADS];
} concurrency_state;

typedef struct {
    concurrency_state *s;
    int role; /* 0..3 readers, 4 writer */
    const char *name;
    int failed;
    unsigned long rounds;
} thread_arg;

static void mark_failed(thread_arg *a, const char *what)
{
    if (!a->failed) {
        fprintf(stderr, "%s thread: %s failed\n", a->name, what);
    }
    a->failed = 1;
}

static int claim_active(concurrency_state *s, int role, sqlite3 *conn)
{
    int duplicate = 0;

    test_mutex_lock(&s->mu);
    for (int i = 0; i < READER_THREADS; i++) {
        if (i != role && s->active[i] == conn) {
            duplicate = 1;
        }
    }
    s->active[role] = conn;
    test_mutex_unlock(&s->mu);
    return duplicate;
}

static void release_active(concurrency_state *s, int role)
{
    test_mutex_lock(&s->mu);
    s->active[role] = NULL;
    test_mutex_unlock(&s->mu);
}

static int writer_done(concurrency_state *s)
{
    int done;

    test_mutex_lock(&s->mu);
    done = s->writer_done;
    test_mutex_unlock(&s->mu);
    return done;
}

static void reader_thread(void *vp)
{
    thread_arg *a = vp;
    concurrency_state *s = a->s;

    for (;;) {
        xs_error err;
        xs_error_clear(&err);
        sqlite3 *conn = NULL;
        if (xs_reader_acquire(s->db, &conn, &err) != XS_OK || conn == NULL) {
            mark_failed(a, "xs_reader_acquire");
            break;
        }
        if (conn == s->writer) {
            mark_failed(a, "reader acquired writer connection");
        }
        if (claim_active(s, a->role, conn)) {
            mark_failed(a, "reader connection double-leased");
        }
        int failed = a->failed;
        int txn_started = 0;

        if (!failed) {
            size_t idle = 0;
            uint64_t opened = 0;
            xs_pool_stats(s->db, &idle, &opened);
            if (idle > XS_READ_POOL_MAX || opened > READER_THREADS) {
                mark_failed(a, "pool stats out of range");
                failed = 1;
            }
        }
        if (!failed && xs_exec(conn, "BEGIN DEFERRED;", &err) == XS_OK) {
            txn_started = 1;
        } else if (!failed) {
            mark_failed(a, "BEGIN DEFERRED");
            failed = 1;
        }
        sqlite3_stmt *stmt = NULL;
        int committed = 0;
        if (!failed &&
            xs_prepare(conn,
                       "SELECT COUNT(*), COALESCE(MAX(val), -1) FROM t;",
                       &stmt, &err) != XS_OK) {
            mark_failed(a, "prepare select");
            failed = 1;
        }
        if (!failed) {
            bool has_row = false;
            if (xs_step_row(stmt, &has_row, &err) != XS_OK || !has_row) {
                mark_failed(a, "step select");
                failed = 1;
            } else {
                int count = sqlite3_column_int(stmt, 0);
                int max_val = sqlite3_column_int(stmt, 1);
                if (count < 1 || count > WRITER_ROWS + 1 ||
                    max_val != count - 1) {
                    mark_failed(a, "snapshot count/val mismatch");
                    failed = 1;
                }
            }
        }
        xs_finalize(stmt);
        if (!failed && xs_exec(conn, "COMMIT;", &err) == XS_OK) {
            committed = 1;
        } else if (!failed) {
            mark_failed(a, "COMMIT");
            failed = 1;
        }
        if (failed && txn_started) {
            xs_error rollback_err;
            (void)xs_exec(conn, "ROLLBACK;", &rollback_err);
        }
        release_active(s, a->role);
        if (committed) {
            xs_reader_release(s->db, conn);
        } else {
            xs_reader_discard(s->db, conn);
        }
        if (failed) {
            break;
        }
        a->rounds++;
        if (a->rounds >= MAX_READER_ROUNDS) {
            mark_failed(a, "reader round bound reached");
            break;
        }
        if (writer_done(s)) {
            break;
        }
    }
}

static void writer_thread(void *vp)
{
    thread_arg *a = vp;
    concurrency_state *s = a->s;

    for (unsigned i = 1; i <= WRITER_ROWS; i++) {
        xs_error err;
        xs_error_clear(&err);
        if (xs_exec(s->writer, "BEGIN IMMEDIATE;", &err) != XS_OK) {
            mark_failed(a, "BEGIN IMMEDIATE");
            break;
        }
        sqlite3_stmt *stmt = NULL;
        xs_status status =
            xs_prepare(s->writer, "INSERT INTO t(id, val) VALUES (?1, ?2);",
                       &stmt, &err);
        if (status == XS_OK) {
            status = xs_bind_int64(stmt, 1, (int64_t)i, &err);
        }
        if (status == XS_OK) {
            status = xs_bind_int64(stmt, 2, (int64_t)i, &err);
        }
        if (status == XS_OK) {
            status = xs_step_done(stmt, &err);
        }
        xs_finalize(stmt);
        if (status != XS_OK) {
            mark_failed(a, "INSERT");
            xs_error rollback_err;
            (void)xs_exec(s->writer, "ROLLBACK;", &rollback_err);
            break;
        }
        if (xs_exec(s->writer, "COMMIT;", &err) != XS_OK) {
            mark_failed(a, "writer COMMIT");
            xs_error rollback_err;
            (void)xs_exec(s->writer, "ROLLBACK;", &rollback_err);
            break;
        }
        a->rounds++;
    }
    test_mutex_lock(&s->mu);
    s->writer_done = 1;
    test_mutex_unlock(&s->mu);
}

static void concurrency_thread(void *vp)
{
    thread_arg *a = vp;

    if (a->role == READER_THREADS) {
        writer_thread(vp);
    } else {
        reader_thread(vp);
    }
}

static int test_concurrent_pool(void)
{
    char path[1024];
    xs_error err;
    xs_db *db = NULL;
    concurrency_state state;
    thread_arg args[READER_THREADS + 1];
    void *arg_ptrs[READER_THREADS + 1];
    static const char *const names[READER_THREADS + 1] = {
        "r0", "r1", "r2", "r3", "writer"
    };

    xs_test_path(path, sizeof path, "pool_concurrency");
    T_ASSERT(xs_test_remove_db(path) == 0);
    xs_error_clear(&err);
    T_ASSERT(xs_open(path, &db, &err) == XS_OK);
    sqlite3 *writer = xs_writer(db);
    T_ASSERT(writer != NULL);
    T_ASSERT(xs_exec(writer,
                     "CREATE TABLE t(id INTEGER PRIMARY KEY, val INTEGER NOT "
                     "NULL); INSERT INTO t(id, val) VALUES (0, 0);",
                     &err) == XS_OK);

    memset(&state, 0, sizeof state);
    state.db = db;
    state.writer = writer;
    test_mutex_init(&state.mu);
    for (int i = 0; i < READER_THREADS + 1; i++) {
        memset(&args[i], 0, sizeof args[i]);
        args[i].s = &state;
        args[i].role = i;
        args[i].name = names[i];
        arg_ptrs[i] = &args[i];
    }
    int run_status =
        run_threads(READER_THREADS + 1, concurrency_thread, arg_ptrs);
    test_mutex_destroy(&state.mu);
    T_ASSERT(run_status == 0);

    int failed = 0;
    for (int i = 0; i < READER_THREADS + 1; i++) {
        if (args[i].failed != 0) {
            failed = 1;
        }
    }
    if (args[READER_THREADS].rounds != WRITER_ROWS) {
        fprintf(stderr, "writer committed %lu of %d transactions\n",
                args[READER_THREADS].rounds, WRITER_ROWS);
        failed = 1;
    }
    for (int i = 0; i < READER_THREADS; i++) {
        if (args[i].rounds == 0) {
            fprintf(stderr, "%s reader completed no reads\n", names[i]);
            failed = 1;
        }
    }
    T_ASSERT(failed == 0);

    sqlite3 *conn = NULL;
    T_ASSERT(xs_reader_acquire(db, &conn, &err) == XS_OK && conn != NULL);
    sqlite3_stmt *stmt = NULL;
    T_ASSERT(xs_prepare(conn,
                        "SELECT COUNT(*), COALESCE(MAX(val), -1) FROM t;",
                        &stmt, &err) == XS_OK);
    bool has_row = false;
    T_ASSERT(xs_step_row(stmt, &has_row, &err) == XS_OK && has_row);
    T_ASSERT(sqlite3_column_int(stmt, 0) == WRITER_ROWS + 1);
    T_ASSERT(sqlite3_column_int(stmt, 1) == WRITER_ROWS);
    xs_finalize(stmt);
    xs_reader_release(db, conn);

    size_t idle = 0;
    uint64_t opened = 0;
    xs_pool_stats(db, &idle, &opened);
    T_ASSERT(opened >= 1 && opened <= READER_THREADS);
    T_ASSERT(idle == opened);

    xs_close(db);
    T_ASSERT(xs_test_remove_db(path) == 0);
    return 0;
}

int main(void)
{
    int failed = 0;

    if (test_concurrent_pool() != 0) {
        failed = 1;
    }
    return failed ? 1 : 0;
}
