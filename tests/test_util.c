#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "test_util.h"

#include <errno.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef XS_TEST_TMP_DIR
#define XS_TEST_TMP_DIR "test-tmp"
#endif

void xs_test_path(char *out, size_t cap, const char *label)
{
    if (out == NULL || cap == 0) {
        return;
    }
    if (label == NULL) {
        label = "unnamed";
    }
    (void)snprintf(out, cap, "%s/%s.db", XS_TEST_TMP_DIR, label);
}

int xs_test_remove_db(const char *path)
{
    static const char *const suffixes[] = {"", "-wal", "-shm", ".lock"};
    char aux[1200];
    int failed = 1;

    if (path == NULL) {
        return 1;
    }
    failed = 0;
    for (size_t i = 0; i < sizeof suffixes / sizeof suffixes[0]; i++) {
        int n = snprintf(aux, sizeof aux, "%s%s", path, suffixes[i]);
        if (n < 0 || (size_t)n >= sizeof aux) {
            failed = 1;
            continue;
        }
        if (remove(aux) != 0 && errno != ENOENT) {
            failed = 1;
        }
    }
    return failed;
}

/* Returns "" when the current directory tracks POSIX permission bits, or a
 * temporary directory to use instead (for example WSL's /mnt/c drvfs, which
 * reports 0777 for every file regardless of chmod). */
const char *xs_test_perm_dir(void)
{
#ifndef _WIN32
    static char dir[512];
    const char *probe = "test_open_perm_probe";
    const char *tmp;
    struct stat st;
    FILE *f;

    remove(probe);
    f = fopen(probe, "wb");
    if (f != NULL) {
        fclose(f);
        if (chmod(probe, 0644) == 0 && stat(probe, &st) == 0 &&
            (st.st_mode & 0777) == 0644) {
            remove(probe);
            return "";
        }
    }
    remove(probe);
    tmp = getenv("TMPDIR");
    if (tmp == NULL || tmp[0] == '\0') {
        tmp = "/tmp";
    }
    snprintf(dir, sizeof dir, "%s", tmp);
    return dir;
#else
    return "";
#endif
}
