#include <stdint.h>
#include <string.h>

#include "string.h"
#include "test_harness.h"

int main(void)
{
    lb_test test;
    lb_string text;
    lb_error error;
    size_t index;

    lb_test_begin(&test, "string");
    lb_error_clear(&error);

    lb_string_init(&text);
    LB_TEST_CHECK(&test, text.data == NULL);
    LB_TEST_CHECK(&test, text.length == 0);
    LB_TEST_CHECK(&test, text.capacity == 0);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "") == 0);
    LB_TEST_CHECK(&test, lb_string_length(&text) == 0);

    LB_TEST_CHECK(&test, lb_string_append(&text, "hello", &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "hello") == 0);
    LB_TEST_CHECK(&test, text.length == 5);
    LB_TEST_CHECK(&test, text.capacity >= 6);

    LB_TEST_CHECK(&test, lb_string_append(&text, " world", &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "hello world") == 0);
    LB_TEST_CHECK(&test, lb_string_length(&text) == 11);

    lb_string_clear(&text);
    LB_TEST_CHECK(&test, text.length == 0);
    LB_TEST_CHECK(&test, text.capacity >= 12);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "") == 0);

    LB_TEST_CHECK(&test, lb_string_append_n(&text, "abcdef", 3, &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "abc") == 0);
    LB_TEST_CHECK(&test, lb_string_append_n(&text, NULL, 0, &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "abc") == 0);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_string_append_n(&text, NULL, 1, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "abc") == 0);

    LB_TEST_CHECK(&test, lb_string_append_char(&text, 'd', &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "abcd") == 0);

    lb_string_clear(&text);
    LB_TEST_CHECK(&test, lb_string_append_format(&text, &error, "%s=%d", "answer", 42) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "answer=42") == 0);
    LB_TEST_CHECK(&test, text.length == 9);

    LB_TEST_CHECK(&test, lb_string_append_format(&text, &error, "%s", "") == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "answer=42") == 0);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_string_reserve(&text, SIZE_MAX, &error) == LB_ERR_ALLOC);
    LB_TEST_CHECK(&test, error.code == LB_ERR_ALLOC);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "answer=42") == 0);

    lb_string_clear(&text);
    for (index = 0; index < 5000; index++) {
        if (lb_string_append_char(&text, 'x', &error) != LB_OK) {
            break;
        }
    }
    LB_TEST_CHECK(&test, text.length == 5000);
    LB_TEST_CHECK(&test, text.capacity >= 5001);
    LB_TEST_CHECK(&test, text.data != NULL && text.data[5000] == '\0');
    LB_TEST_CHECK(&test, text.data != NULL && text.data[0] == 'x' && text.data[4999] == 'x');

    lb_string_free(&text);
    LB_TEST_CHECK(&test, text.data == NULL);
    LB_TEST_CHECK(&test, text.length == 0);
    LB_TEST_CHECK(&test, text.capacity == 0);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "") == 0);

    /* Defensive handling of NULL objects. */
    lb_string_init(NULL);
    lb_string_clear(NULL);
    lb_string_free(NULL);
    LB_TEST_CHECK(&test, lb_string_length(NULL) == 0);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(NULL), "") == 0);
    LB_TEST_CHECK(&test, lb_string_reserve(NULL, 1, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_string_append(NULL, "x", &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_string_append_char(NULL, 'x', &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_string_append_format(NULL, &error, "x") == LB_ERR_INVALID_ARGUMENT);

    return lb_test_end(&test);
}
