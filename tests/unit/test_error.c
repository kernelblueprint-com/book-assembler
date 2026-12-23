#include <stdio.h>
#include <string.h>

#include "error.h"
#include "test_harness.h"

int main(void)
{
    lb_test test;
    lb_error error;
    char long_message[900];
    FILE *capture;
    char output[1024];
    size_t bytes_read;

    lb_test_begin(&test, "error");

    /* Functions must tolerate NULL error pointers. */
    lb_error_clear(NULL);
    lb_error_set(NULL, LB_ERR_IO, "ignored", 1, "ignored");
    lb_error_print(NULL, stderr, "ignored");
    LB_TEST_CHECK(&test, 1);

    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_OK), "ok") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_INVALID_ARGUMENT), "invalid argument") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_ALLOC), "out of memory") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_IO), "I/O error") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_CONFIG), "configuration error") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_PARSE), "parse error") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_UNSUPPORTED), "unsupported") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_NOT_FOUND), "not found") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_DUPLICATE), "duplicate") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name(LB_ERR_INTERNAL), "internal error") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_status_name((lb_status)999), "unknown error") == 0);

    memset(&error, 0xA5, sizeof(error));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, error.code == LB_OK);
    LB_TEST_CHECK(&test, error.file == NULL);
    LB_TEST_CHECK(&test, error.line == 0);
    LB_TEST_CHECK(&test, error.message[0] == '\0');

    LB_ERROR_SET(&error, LB_ERR_IO, "cannot open '%s' (%d)", "sample.conf", 7);
    LB_TEST_CHECK(&test, error.code == LB_ERR_IO);
    LB_TEST_CHECK(&test, strcmp(error.message, "cannot open 'sample.conf' (7)") == 0);
    LB_TEST_CHECK(&test, error.file != NULL && strstr(error.file, "test_error.c") != NULL);
    LB_TEST_CHECK(&test, error.line > 0);

    capture = tmpfile();
    LB_TEST_CHECK(&test, capture != NULL);
    if (capture != NULL) {
        lb_error_print(&error, capture, "unit");
        rewind(capture);
        bytes_read = fread(output, 1, sizeof(output) - 1, capture);
        output[bytes_read] = '\0';
        LB_TEST_CHECK(&test, strstr(output, "linuxbook: error: unit: ") != NULL);
        LB_TEST_CHECK(&test, strstr(output, "cannot open 'sample.conf' (7)") != NULL);
        LB_TEST_CHECK(&test, strstr(output, "test_error.c:") != NULL);
        (void)fclose(capture);
    }

    capture = tmpfile();
    LB_TEST_CHECK(&test, capture != NULL);
    if (capture != NULL) {
        lb_error_print(&error, capture, NULL);
        rewind(capture);
        bytes_read = fread(output, 1, sizeof(output) - 1, capture);
        output[bytes_read] = '\0';
        LB_TEST_CHECK(&test, strncmp(output, "linuxbook: error: cannot open", 29) == 0);
        (void)fclose(capture);
    }

    memset(long_message, 'x', sizeof(long_message) - 1);
    long_message[sizeof(long_message) - 1] = '\0';
    LB_ERROR_SET(&error, LB_ERR_PARSE, "%s", long_message);
    LB_TEST_CHECK(&test, error.code == LB_ERR_PARSE);
    LB_TEST_CHECK(&test, strlen(error.message) == LB_ERROR_MESSAGE_MAX - 1);
    LB_TEST_CHECK(&test, error.message[LB_ERROR_MESSAGE_MAX - 1] == '\0');

    LB_ERROR_SET(&error, LB_OK, "this must clear the error");
    LB_TEST_CHECK(&test, error.code == LB_OK);
    LB_TEST_CHECK(&test, error.file == NULL);
    LB_TEST_CHECK(&test, error.message[0] == '\0');

    capture = tmpfile();
    LB_TEST_CHECK(&test, capture != NULL);
    if (capture != NULL) {
        lb_error_print(&error, capture, "unit");
        rewind(capture);
        bytes_read = fread(output, 1, sizeof(output), capture);
        LB_TEST_CHECK(&test, bytes_read == 0);
        (void)fclose(capture);
    }

    return lb_test_end(&test);
}
