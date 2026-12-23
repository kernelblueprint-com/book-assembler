#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "memory.h"
#include "test_harness.h"

int main(void)
{
    lb_test test;
    lb_error error;
    unsigned char *bytes;
    unsigned char *grown;
    int *numbers;
    char *text;

    lb_test_begin(&test, "memory");
    lb_error_clear(&error);

    bytes = lb_malloc(0, &error);
    LB_TEST_CHECK(&test, bytes != NULL);
    LB_TEST_CHECK(&test, error.code == LB_OK);
    if (bytes != NULL) {
        bytes[0] = 0x5A;
        LB_TEST_CHECK(&test, bytes[0] == 0x5A);
        free(bytes);
    }

    bytes = lb_calloc(16, sizeof(*bytes), &error);
    LB_TEST_CHECK(&test, bytes != NULL);
    if (bytes != NULL) {
        size_t index;
        int all_zero = 1;
        for (index = 0; index < 16; index++) {
            if (bytes[index] != 0) {
                all_zero = 0;
            }
        }
        LB_TEST_CHECK(&test, all_zero);
        free(bytes);
    }

    error.code = LB_OK;
    bytes = lb_calloc(SIZE_MAX, 2, &error);
    LB_TEST_CHECK(&test, bytes == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_ALLOC);
    LB_TEST_CHECK(&test, strstr(error.message, "overflow") != NULL);

    error.code = LB_OK;
    bytes = lb_calloc(SIZE_MAX / 2 + 1, 2, &error);
    LB_TEST_CHECK(&test, bytes == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_ALLOC);

    numbers = lb_reallocarray(NULL, 4, sizeof(*numbers), &error);
    LB_TEST_CHECK(&test, numbers != NULL);
    if (numbers != NULL) {
        size_t index;
        for (index = 0; index < 4; index++) {
            numbers[index] = (int)(index + 10);
        }
        grown = lb_reallocarray(numbers, 8, sizeof(*numbers), &error);
        LB_TEST_CHECK(&test, grown != NULL);
        if (grown != NULL) {
            numbers = (int *)grown;
            LB_TEST_CHECK(&test, numbers[0] == 10);
            LB_TEST_CHECK(&test, numbers[3] == 13);
            numbers[7] = 17;
            LB_TEST_CHECK(&test, numbers[7] == 17);
        }

        error.code = LB_OK;
        grown = lb_reallocarray(numbers, SIZE_MAX, 2, &error);
        LB_TEST_CHECK(&test, grown == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_ALLOC);
        /* A failed resize must leave the original block intact. */
        LB_TEST_CHECK(&test, numbers[0] == 10);
        LB_TEST_CHECK(&test, numbers[7] == 17);
        free(numbers);
    }

    error.code = LB_OK;
    text = lb_strdup("linuxbook", &error);
    LB_TEST_CHECK(&test, text != NULL);
    if (text != NULL) {
        LB_TEST_CHECK(&test, strcmp(text, "linuxbook") == 0);
        free(text);
    }

    text = lb_strndup("abcdef", 3, &error);
    LB_TEST_CHECK(&test, text != NULL);
    if (text != NULL) {
        LB_TEST_CHECK(&test, strcmp(text, "abc") == 0);
        free(text);
    }

    text = lb_strndup("abc", 10, &error);
    LB_TEST_CHECK(&test, text != NULL);
    if (text != NULL) {
        LB_TEST_CHECK(&test, strcmp(text, "abc") == 0);
        free(text);
    }

    text = lb_strndup("abcdef", 0, &error);
    LB_TEST_CHECK(&test, text != NULL);
    if (text != NULL) {
        LB_TEST_CHECK(&test, strcmp(text, "") == 0);
        free(text);
    }

    /* The slice is not NUL-terminated within its bounds. */
    {
        const char raw[] = {'x', 'y', 'z'};
        text = lb_strndup(raw, sizeof(raw), &error);
        LB_TEST_CHECK(&test, text != NULL);
        if (text != NULL) {
            LB_TEST_CHECK(&test, strcmp(text, "xyz") == 0);
            free(text);
        }
    }

    error.code = LB_OK;
    text = lb_strdup(NULL, &error);
    LB_TEST_CHECK(&test, text == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    text = lb_strndup(NULL, 0, &error);
    LB_TEST_CHECK(&test, text == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    return lb_test_end(&test);
}
