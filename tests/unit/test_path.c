#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "path.h"
#include "test_harness.h"

static void expect_normalized(lb_test *test, const char *input, const char *expected)
{
    lb_error error;
    char *path = NULL;
    lb_status status;

    lb_error_clear(&error);
    status = lb_path_absolute(input, &path, &error);
    LB_TEST_CHECK_MSG(test, status == LB_OK && path != NULL,
                      "input '%s': %s", input, error.message);
    if (path != NULL) {
        LB_TEST_CHECK_MSG(test, strcmp(path, expected) == 0,
                          "input '%s' produced '%s', expected '%s'", input, path,
                          expected);
    }
    free(path);
}

static void expect_resolved(lb_test *test, const char *base, const char *value,
                            const char *expected)
{
    lb_error error;
    char *path = NULL;
    lb_status status;

    lb_error_clear(&error);
    status = lb_path_resolve(base, value, &path, &error);
    LB_TEST_CHECK_MSG(test, status == LB_OK && path != NULL,
                      "resolve '%s' + '%s': %s", base, value, error.message);
    if (path != NULL) {
        LB_TEST_CHECK_MSG(test, strcmp(path, expected) == 0,
                          "resolve '%s' + '%s' produced '%s', expected '%s'",
                          base, value, path, expected);
    }
    free(path);
}

int main(void)
{
    lb_test test;
    lb_error error;
    char *path;
    char *directory;
    lb_status status;
    char cwd[4096];
    char expected[8192];

    lb_test_begin(&test, "path");
    lb_error_clear(&error);

    expect_normalized(&test, "/", "/");
    expect_normalized(&test, "///", "/");
    expect_normalized(&test, "/..", "/");
    expect_normalized(&test, "/a/./b/../c//d/", "/a/c/d");
    expect_normalized(&test, "/../../x", "/x");
    expect_normalized(&test, "/a/b/../../..", "/");
    expect_normalized(&test, "/a/..hidden/...", "/a/..hidden/...");

    path = NULL;
    status = lb_path_absolute("relative/./dir/../file", &path, &error);
    LB_TEST_CHECK(&test, status == LB_OK);
    LB_TEST_CHECK(&test, path != NULL);
    if (path != NULL && getcwd(cwd, sizeof(cwd)) != NULL) {
        (void)snprintf(expected, sizeof(expected), "%s%srelative/file", cwd,
                       strcmp(cwd, "/") == 0 ? "" : "/");
        LB_TEST_CHECK_MSG(&test, strcmp(path, expected) == 0,
                          "relative path produced '%s', expected '%s'", path,
                          expected);
    }
    free(path);

    /* Directory extraction. */
    directory = NULL;
    LB_TEST_CHECK(&test, lb_path_directory("/a/b/c", &directory, &error) == LB_OK);
    LB_TEST_CHECK(&test, directory != NULL && strcmp(directory, "/a/b") == 0);
    free(directory);

    directory = NULL;
    LB_TEST_CHECK(&test, lb_path_directory("/file", &directory, &error) == LB_OK);
    LB_TEST_CHECK(&test, directory != NULL && strcmp(directory, "/") == 0);
    free(directory);

    directory = NULL;
    LB_TEST_CHECK(&test, lb_path_directory("/", &directory, &error) == LB_OK);
    LB_TEST_CHECK(&test, directory != NULL && strcmp(directory, "/") == 0);
    free(directory);

    /* Resolution against a base directory. */
    expect_resolved(&test, "/srv/book", "chapters/../chapters/01.html",
                    "/srv/book/chapters/01.html");
    expect_resolved(&test, "/srv/book", "../output", "/srv/output");
    expect_resolved(&test, "/srv/book", "/opt/x/../y", "/opt/y");
    expect_resolved(&test, "/", "book", "/book");
    expect_resolved(&test, "/srv/book", "..", "/srv");
    expect_resolved(&test, "/srv/book", "../../../..", "/");
    expect_resolved(&test, "/srv/book", "./", "/srv/book");

    /* Invalid arguments set the output to NULL before failing. */
    error.code = LB_OK;
    path = (char *)1;
    LB_TEST_CHECK(&test, lb_path_absolute(NULL, &path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, path == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    path = (char *)1;
    LB_TEST_CHECK(&test, lb_path_absolute("", &path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, path == NULL);

    LB_TEST_CHECK(&test, lb_path_absolute("/x", NULL, &error) == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    directory = (char *)1;
    LB_TEST_CHECK(&test, lb_path_directory("relative/path", &directory, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, directory == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_path_directory(NULL, &directory, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_path_directory("/x", NULL, &error) == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    path = (char *)1;
    LB_TEST_CHECK(&test, lb_path_resolve("relative", "x", &path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, path == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    path = (char *)1;
    LB_TEST_CHECK(&test, lb_path_resolve("/base", "", &path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, path == NULL);

    error.code = LB_OK;
    path = (char *)1;
    LB_TEST_CHECK(&test, lb_path_resolve("/base", NULL, &path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, path == NULL);

    LB_TEST_CHECK(&test, lb_path_resolve("/base", "x", NULL, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_path_resolve(NULL, "x", &path, &error) == LB_ERR_INVALID_ARGUMENT);

    return lb_test_end(&test);
}
