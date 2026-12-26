#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "xmpp_auth.h"
#include "xmpp_auth_sqlite.h"
#include "xmpp_persistence.h"
#include "xmpp_persistence_sqlite.h"
#include "xmpp_sqlite.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef XS_CONSUMERS_TMP_DIR
#define XS_CONSUMERS_TMP_DIR "tmp"
#endif

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                #cond); \
        return 1; \
    } \
} while (0)

static int remove_db(const char *path)
{
    static const char *const suffixes[] = {"", "-wal", "-shm", ".lock"};
    char aux[1200];

    for (size_t i = 0; i < sizeof suffixes / sizeof suffixes[0]; i++) {
        int n = snprintf(aux, sizeof aux, "%s%s", path, suffixes[i]);
        if (n < 0 || (size_t)n >= sizeof aux) {
            return 1;
        }
        if (remove(aux) != 0 && errno != ENOENT) {
            return 1;
        }
    }
    return 0;
}

/* Returns XS_CONSUMERS_TMP_DIR when it tracks POSIX permission bits, or a
 * temporary directory to use instead (for example WSL's /mnt/c drvfs, which
 * reports 0777 for every file regardless of chmod). */
static const char *permission_dir(void)
{
#ifndef _WIN32
    static char dir[512];
    char probe[600];
    const char *tmp;
    struct stat st;
    FILE *f;

    (void)snprintf(probe, sizeof probe, "%s/xs_consumers_perm_probe",
                   XS_CONSUMERS_TMP_DIR);
    remove(probe);
    f = fopen(probe, "wb");
    if (f != NULL) {
        fclose(f);
        if (chmod(probe, 0644) == 0 && stat(probe, &st) == 0 &&
            (st.st_mode & 0777) == 0644) {
            remove(probe);
            return XS_CONSUMERS_TMP_DIR;
        }
    }
    remove(probe);
    tmp = getenv("TMPDIR");
    if (tmp == NULL || tmp[0] == '\0') {
        tmp = "/tmp";
    }
    (void)snprintf(dir, sizeof dir, "%s", tmp);
    return dir;
#else
    return XS_CONSUMERS_TMP_DIR;
#endif
}

#ifndef _WIN32
static int check_private_file(const char *path)
{
    struct stat st;

    if (stat(path, &st) != 0) {
        fprintf(stderr, "stat failed: %s: %s\n", path, strerror(errno));
        return 1;
    }
    if ((st.st_mode & 077) != 0) {
        fprintf(stderr, "permissions not owner-only: %s: mode %o\n",
                path, (unsigned)(st.st_mode & 0777));
        return 1;
    }
    return 0;
}
#endif

static int run(void)
{
    const char *dir = permission_dir();
    char auth_path[1200];
    char persist_path[1200];
    xa_db *adb = NULL;
    xmp_persistence *pdb = NULL;
    xmp_txn *tx = NULL;
    xa_error aerr;
    xmp_error perr;
    int n;
    int rc = 1;

    n = snprintf(auth_path, sizeof auth_path, "%s/auth.db", dir);
    CHECK(n > 0 && (size_t)n < sizeof auth_path);
    n = snprintf(persist_path, sizeof persist_path, "%s/persist.db", dir);
    CHECK(n > 0 && (size_t)n < sizeof persist_path);

    CHECK(remove_db(auth_path) == 0);
    CHECK(remove_db(persist_path) == 0);
    xa_error_clear(&aerr);
    xmp_error_clear(&perr);

    if (xa_sqlite_open(auth_path, &adb, &aerr) != XA_OK || adb == NULL) {
        fprintf(stderr, "xa_sqlite_open failed: %d: %s\n",
                (int)aerr.code, aerr.detail);
        goto out;
    }
    if (xmp_sqlite_open(persist_path, &pdb, &perr) != XMP_OK || pdb == NULL) {
        fprintf(stderr, "xmp_sqlite_open failed: %d\n", (int)perr.code);
        goto out;
    }
    if (xmp_read_begin(pdb, &tx, &perr) != XMP_OK || tx == NULL) {
        fprintf(stderr, "xmp_read_begin failed: %d\n", (int)perr.code);
        goto out;
    }
    {
        xmp_status st = xmp_commit(tx, &perr);
        tx = NULL;
        if (st != XMP_OK) {
            fprintf(stderr, "xmp_commit failed: %d\n", (int)st);
            goto out;
        }
    }
    if (strcmp(xs_version(), "0.1.0") != 0) {
        fprintf(stderr, "xs_version mismatch: %s\n", xs_version());
        goto out;
    }
#ifndef _WIN32
    if (check_private_file(auth_path) != 0) {
        goto out;
    }
    if (check_private_file(persist_path) != 0) {
        goto out;
    }
#endif
    rc = 0;

out:
    if (tx != NULL) {
        xmp_rollback(tx);
    }
    if (pdb != NULL) {
        xmp_close(pdb);
    }
    if (adb != NULL) {
        xa_close(adb);
    }
    (void)remove_db(auth_path);
    (void)remove_db(persist_path);
    return rc;
}

int main(void)
{
    return run() == 0 ? 0 : 1;
}
