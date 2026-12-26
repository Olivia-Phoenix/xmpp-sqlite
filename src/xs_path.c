#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "xs_internal.h"

#ifdef _WIN32
#include <wchar.h>
#else
#include <sys/stat.h>
#endif

#ifdef _WIN32

static int wide_from_utf8(const char *s, wchar_t **out, xs_error *err)
{
    *out = NULL;
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL,
                                  0);
    if (len <= 0) {
        xs__set_error(err, XS_UNAVAILABLE, "invalid UTF-8 database path");
        return 0;
    }
    wchar_t *wide = malloc((size_t)len * sizeof(*wide));
    if (wide == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return 0;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, wide, len) <=
        0) {
        free(wide);
        xs__set_error(err, XS_UNAVAILABLE, "invalid UTF-8 database path");
        return 0;
    }
    *out = wide;
    return 1;
}

static int full_path_wide(const wchar_t *path, wchar_t **out, xs_error *err)
{
    *out = NULL;
    DWORD needed = GetFullPathNameW(path, 0, NULL, NULL);
    if (needed == 0) {
        xs__set_error(err, XS_UNAVAILABLE, "cannot resolve database path");
        return 0;
    }
    DWORD cap = needed + 1;
    wchar_t *buf = malloc((size_t)cap * sizeof(*buf));
    if (buf == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return 0;
    }
    DWORD written = GetFullPathNameW(path, cap, buf, NULL);
    if (written == 0 || written >= cap) {
        free(buf);
        xs__set_error(err, XS_UNAVAILABLE, "cannot resolve database path");
        return 0;
    }
    *out = buf;
    return 1;
}

static size_t wide_root_len(const wchar_t *p)
{
    if (p[0] == L'\\' && p[1] == L'\\') {
        size_t i = 2;
        if ((p[i] == L'?' || p[i] == L'.') && p[i + 1] == L'\\') {
            i += 2;
            if (((p[i] >= L'A' && p[i] <= L'Z') ||
                 (p[i] >= L'a' && p[i] <= L'z')) && p[i + 1] == L':') {
                i += 2;
                if (p[i] == L'\\' || p[i] == L'/') {
                    i++;
                }
                return i;
            }
            if (p[i] == L'U' && p[i + 1] == L'N' && p[i + 2] == L'C' &&
                p[i + 3] == L'\\') {
                i += 4;
                for (int n = 0; n < 2; n++) {
                    while (p[i] != L'\0' && p[i] != L'\\' && p[i] != L'/') {
                        i++;
                    }
                    if (p[i] == L'\\' || p[i] == L'/') {
                        i++;
                    }
                }
                return i;
            }
            return 2;
        }
        while (p[i] != L'\0' && p[i] != L'\\' && p[i] != L'/') {
            i++;
        }
        if (p[i] == L'\\' || p[i] == L'/') {
            i++;
        }
        while (p[i] != L'\0' && p[i] != L'\\' && p[i] != L'/') {
            i++;
        }
        if (p[i] == L'\\' || p[i] == L'/') {
            i++;
        }
        return i;
    }
    if (((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
        p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) {
        return 3;
    }
    if (p[0] == L'\\' || p[0] == L'/') {
        return 1;
    }
    return 0;
}
#endif

int xs__path_is_symlink_free(const char *path, xs_error *err)
{
    if (path == NULL || path[0] == '\0') {
        xs__set_error(err, XS_INVALID_ARGUMENT, "path is required");
        return 0;
    }

#ifdef _WIN32
    wchar_t *wide = NULL;
    if (!wide_from_utf8(path, &wide, err)) {
        return 0;
    }
    wchar_t *full = NULL;
    if (!full_path_wide(wide, &full, err)) {
        free(wide);
        return 0;
    }
    free(wide);

    size_t full_len = wcslen(full);
    size_t root = wide_root_len(full);
    if (root > full_len) {
        root = full_len;
    }
    wchar_t *prefix = malloc((full_len + 2) * sizeof(*prefix));
    if (prefix == NULL) {
        free(full);
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return 0;
    }
    memcpy(prefix, full, root * sizeof(*prefix));
    size_t pos = root;
    prefix[pos] = L'\0';

    const wchar_t *p = full + root;
    int clean = 1;
    while (*p != L'\0') {
        while (*p == L'\\' || *p == L'/') {
            p++;
        }
        if (*p == L'\0') {
            break;
        }
        const wchar_t *start = p;
        while (*p != L'\0' && *p != L'\\' && *p != L'/') {
            p++;
        }
        size_t comp_len = (size_t)(p - start);
        if (pos > 0 && prefix[pos - 1] != L'\\' && prefix[pos - 1] != L'/') {
            prefix[pos++] = L'\\';
        }
        memcpy(prefix + pos, start, comp_len * sizeof(*prefix));
        pos += comp_len;
        prefix[pos] = L'\0';

        HANDLE handle = CreateFileW(
            prefix, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (handle == INVALID_HANDLE_VALUE) {
            DWORD code = GetLastError();
            if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ||
                code == ERROR_INVALID_NAME) {
                break;
            }
            xs__set_error(err, XS_UNAVAILABLE,
                          "cannot inspect database path");
            clean = 0;
            break;
        }
        BY_HANDLE_FILE_INFORMATION info;
        BOOL ok = GetFileInformationByHandle(handle, &info);
        CloseHandle(handle);
        if (!ok) {
            xs__set_error(err, XS_UNAVAILABLE,
                          "cannot inspect database path");
            clean = 0;
            break;
        }
        if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            xs__set_error(err, XS_UNAVAILABLE,
                          "database path contains a reparse point");
            clean = 0;
            break;
        }
    }
    free(prefix);
    free(full);
    return clean;
#else
    size_t len = strlen(path);
    char *prefix = malloc(len + 2);
    if (prefix == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return 0;
    }
    size_t pos = 0;
    const char *p = path;
    int clean = 1;
    if (*p == '/') {
        prefix[pos++] = '/';
        while (*p == '/') {
            p++;
        }
    }
    prefix[pos] = '\0';

    while (*p != '\0') {
        const char *start = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        size_t comp_len = (size_t)(p - start);
        if (comp_len > 0) {
            if (pos > 0 && !(pos == 1 && prefix[0] == '/')) {
                prefix[pos++] = '/';
            }
            memcpy(prefix + pos, start, comp_len);
            pos += comp_len;
            prefix[pos] = '\0';

            struct stat st;
            if (lstat(prefix, &st) == 0) {
                if (S_ISLNK(st.st_mode)) {
                    xs__set_error(err, XS_UNAVAILABLE,
                                  "database path contains a symbolic link");
                    clean = 0;
                    break;
                }
            } else if (errno == ENOENT || errno == ENOTDIR) {
                break;
            } else {
                xs__set_error(err, XS_UNAVAILABLE,
                              "cannot inspect database path");
                clean = 0;
                break;
            }
        }
        while (*p == '/') {
            p++;
        }
    }
    free(prefix);
    return clean;
#endif
}

int xs__harden_files(const char *path, xs_error *err)
{
#ifdef _WIN32
    (void)path;
    (void)err;
    return 1;
#else
    static const char suffixes[2][5] = {"-wal", "-shm"};

    if (path == NULL || path[0] == '\0') {
        xs__set_error(err, XS_INVALID_ARGUMENT, "path is required");
        return 0;
    }
    if (chmod(path, 0600) != 0) {
        xs__set_error(err, XS_UNAVAILABLE,
                      "cannot restrict database file permissions");
        return 0;
    }
    size_t len = strlen(path);
    if (len > SIZE_MAX - 5) {
        xs__set_error(err, XS_INVALID_ARGUMENT, "database path is too long");
        return 0;
    }
    char *aux = malloc(len + 5);
    if (aux == NULL) {
        xs__set_error(err, XS_NO_MEMORY, "out of memory");
        return 0;
    }
    memcpy(aux, path, len);
    int clean = 1;
    for (size_t i = 0; i < sizeof suffixes / sizeof suffixes[0]; i++) {
        memcpy(aux + len, suffixes[i], 5);
        if (chmod(aux, 0600) != 0 && errno != ENOENT) {
            xs__set_error(err, XS_UNAVAILABLE,
                          "cannot restrict database sidecar permissions");
            clean = 0;
            break;
        }
    }
    free(aux);
    return clean;
#endif
}
