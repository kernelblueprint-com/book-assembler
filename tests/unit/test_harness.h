#ifndef LINUXBOOK_TEST_HARNESS_H
#define LINUXBOOK_TEST_HARNESS_H

#include <stdio.h>

/*
 * Minimal, dependency-free unit-test harness.
 *
 * Each test file is its own executable with a main() that calls
 * lb_test_begin(), records checks, and returns lb_test_end(). The harness is
 * header-only so test binaries need no extra object files.
 */

typedef struct lb_test {
    const char *suite;
    unsigned long checks;
    unsigned long failures;
} lb_test;

static inline void lb_test_begin(lb_test *test, const char *suite)
{
    test->suite = suite;
    test->checks = 0;
    test->failures = 0;
}

#define LB_TEST_CHECK(test, condition)                                         \
    do {                                                                       \
        (test)->checks++;                                                      \
        if (!(condition)) {                                                    \
            (test)->failures++;                                                \
            (void)fprintf(stderr, "FAIL %s:%d: %s: %s\n", __FILE__, __LINE__,  \
                          (test)->suite, #condition);                          \
        }                                                                      \
    } while (0)

#define LB_TEST_CHECK_MSG(test, condition, ...)                                \
    do {                                                                       \
        (test)->checks++;                                                      \
        if (!(condition)) {                                                    \
            (test)->failures++;                                                \
            (void)fprintf(stderr, "FAIL %s:%d: %s: %s: ", __FILE__, __LINE__,  \
                          (test)->suite, #condition);                          \
            (void)fprintf(stderr, __VA_ARGS__);                                \
            (void)fputc('\n', stderr);                                         \
        }                                                                      \
    } while (0)

static inline int lb_test_end(const lb_test *test)
{
    if (test->failures == 0) {
        (void)printf("ok - %s (%lu checks)\n", test->suite, test->checks);
        return 0;
    }
    (void)printf("not ok - %s (%lu of %lu checks failed)\n", test->suite,
                 test->failures, test->checks);
    return 1;
}

#endif /* LINUXBOOK_TEST_HARNESS_H */
