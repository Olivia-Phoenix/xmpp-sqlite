#ifndef XS_TEST_UTIL_H
#define XS_TEST_UTIL_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define T_ASSERT(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: assertion failed: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

#define T_REQUIRE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: requirement failed: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

void xs_test_path(char *out, size_t cap, const char *label);
int xs_test_remove_db(const char *path);
const char *xs_test_perm_dir(void);

#endif
