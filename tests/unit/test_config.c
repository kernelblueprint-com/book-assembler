#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "string.h"
#include "test_harness.h"

static void remove_temp_directory(const char *directory)
{
    DIR *dir = opendir(directory);
    struct dirent *entry;

    if (dir == NULL) {
        return;
    }
    while ((entry = readdir(dir)) != NULL) {
        char path[1024];

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name)
            < (int)sizeof(path)) {
            (void)remove(path);
        }
    }
    (void)closedir(dir);
    (void)rmdir(directory);
}

static int write_text_file(const char *directory, const char *name,
                           const char *content, char *path, size_t path_size)
{
    FILE *file;
    size_t length = strlen(content);
    int written;

    written = snprintf(path, path_size, "%s/%s", directory, name);
    if (written < 0 || (size_t)written >= path_size) {
        return 0;
    }
    file = fopen(path, "wb");
    if (file == NULL) {
        return 0;
    }
    if (fwrite(content, 1, length, file) != length) {
        (void)fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static int read_stream(FILE *stream, char *buffer, size_t size)
{
    size_t bytes_read;

    rewind(stream);
    bytes_read = fread(buffer, 1, size - 1, stream);
    buffer[bytes_read] = '\0';
    return ferror(stream) == 0;
}

static size_t expected_path(char *buffer, size_t size, const char *directory,
                            const char *suffix)
{
    int written = snprintf(buffer, size, "%s/%s", directory, suffix);

    if (written < 0 || (size_t)written >= size) {
        buffer[0] = '\0';
        return 0;
    }
    return (size_t)written;
}

int main(void)
{
    lb_test test;
    lb_config config;
    lb_error error;
    char directory[] = "/tmp/linuxbook-config-test-XXXXXX";
    char path[1024];
    char expected[1024];
    char expected_second[1024];
    char printed[4096];
    FILE *capture;
    char *made;
    size_t parent_length;
    const char *slash;

    lb_test_begin(&test, "config");
    lb_error_clear(&error);

    made = mkdtemp(directory);
    LB_TEST_CHECK(&test, made != NULL);
    if (made == NULL) {
        return lb_test_end(&test);
    }

    /* Defaults, comments, whitespace, CRLF line endings, literal '#'. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "defaults.conf",
        "# leading comment\r\n"
        "   # indented comment\r\n"
        "\r\n"
        "  title \t = \t  The C# Kernel Book  \r\n"
        "language=en\r\n"
        "\t \r\n",
        path, sizeof(path)));
    lb_config_init(&config);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_OK);
    LB_TEST_CHECK(&test, error.code == LB_OK);
    LB_TEST_CHECK(&test, config.config_path != NULL && strcmp(config.config_path, path) == 0);
    LB_TEST_CHECK(&test, config.title != NULL && strcmp(config.title, "The C# Kernel Book") == 0);
    LB_TEST_CHECK(&test, config.language != NULL && strcmp(config.language, "en") == 0);
    (void)expected_path(expected, sizeof(expected), directory, "book");
    LB_TEST_CHECK(&test, config.source_dir != NULL && strcmp(config.source_dir, expected) == 0);
    (void)expected_path(expected, sizeof(expected), directory, "output");
    LB_TEST_CHECK(&test, config.output_dir != NULL && strcmp(config.output_dir, expected) == 0);
    LB_TEST_CHECK(&test, config.kernel_source_dir == NULL);

    capture = tmpfile();
    LB_TEST_CHECK(&test, capture != NULL);
    if (capture != NULL) {
        LB_TEST_CHECK(&test, lb_config_print(capture, &config, &error) == LB_OK);
        LB_TEST_CHECK(&test, read_stream(capture, printed, sizeof(printed)));
        (void)fclose(capture);
        LB_TEST_CHECK(&test, strstr(printed, "title = The C# Kernel Book\n") != NULL);
        LB_TEST_CHECK(&test, strstr(printed, "language = en\n") != NULL);
        LB_TEST_CHECK(&test, strstr(printed, "kernel_source_dir = (unset)\n") != NULL);
        LB_TEST_CHECK(&test, strstr(printed, "config = ") != NULL);
        LB_TEST_CHECK(&test, strstr(printed, "source_dir = ") != NULL);
        /* Ordering is part of the documented output format. */
        {
            const char *title_at = strstr(printed, "title = ");
            const char *language_at = strstr(printed, "language = ");
            const char *source_at = strstr(printed, "source_dir = ");
            const char *output_at = strstr(printed, "output_dir = ");
            const char *kernel_at = strstr(printed, "kernel_source_dir = ");
            LB_TEST_CHECK(&test, title_at != NULL && language_at != NULL
                               && source_at != NULL && output_at != NULL
                               && kernel_at != NULL);
            if (title_at != NULL && language_at != NULL && source_at != NULL
                && output_at != NULL && kernel_at != NULL) {
                LB_TEST_CHECK(&test, title_at < language_at);
                LB_TEST_CHECK(&test, language_at < source_at);
                LB_TEST_CHECK(&test, source_at < output_at);
                LB_TEST_CHECK(&test, output_at < kernel_at);
            }
        }
    }
    lb_config_free(&config);
    LB_TEST_CHECK(&test, config.title == NULL);
    LB_TEST_CHECK(&test, config.config_path == NULL);
    LB_TEST_CHECK(&test, config.kernel_source_dir == NULL);

    /* Explicit paths: relative to config directory, lexically normalized. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "paths.conf",
        "title = Paths\n"
        "language = fr\n"
        "source_dir = src/../source/./chapters\n"
        "output_dir = ./out\n"
        "kernel_source_dir = ../linux-kernel\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_OK);
    (void)expected_path(expected, sizeof(expected), directory, "source/chapters");
    LB_TEST_CHECK(&test, config.source_dir != NULL && strcmp(config.source_dir, expected) == 0);
    (void)expected_path(expected, sizeof(expected), directory, "out");
    LB_TEST_CHECK(&test, config.output_dir != NULL && strcmp(config.output_dir, expected) == 0);
    parent_length = strlen(directory);
    slash = strrchr(directory, '/');
    if (slash != NULL) {
        parent_length = (size_t)(slash - directory);
        if (parent_length == 0) {
            parent_length = 1; /* parent of "/tmp" style top-level entry is "/" */
        }
    }
    (void)snprintf(expected_second, sizeof(expected_second), "%.*s/linux-kernel",
                   (int)parent_length, directory);
    LB_TEST_CHECK(&test, config.kernel_source_dir != NULL
                           && strcmp(config.kernel_source_dir, expected_second) == 0);
    lb_config_free(&config);

    /* An absolute configured path is kept as-is (then normalized). */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "absolute.conf",
        "source_dir = /opt/linux-book/./src/../source\n"
        "output_dir = /var/tmp/linuxbook-out\n"
        "kernel_source_dir = /usr/src/linux\n",
        path, sizeof(path)));
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_OK);
    LB_TEST_CHECK(&test, config.source_dir != NULL && strcmp(config.source_dir, "/opt/linux-book/source") == 0);
    LB_TEST_CHECK(&test, config.output_dir != NULL && strcmp(config.output_dir, "/var/tmp/linuxbook-out") == 0);
    LB_TEST_CHECK(&test, config.kernel_source_dir != NULL && strcmp(config.kernel_source_dir, "/usr/src/linux") == 0);
    lb_config_free(&config);

    /* Unknown key is rejected with file and line information. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "unknown.conf",
        "# comment\n"
        "\n"
        "title = Good\n"
        "titel = Typo\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, error.code == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "unknown.conf:4:") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "unknown key 'titel'") != NULL);
    LB_TEST_CHECK(&test, config.title == NULL && config.config_path == NULL);
    lb_config_free(&config);

    /* Duplicate key. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "duplicate.conf",
        "title = First\n"
        "language = en\n"
        "title = Second\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "duplicate.conf:3:") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "duplicate key 'title'") != NULL);
    LB_TEST_CHECK(&test, config.title == NULL);
    lb_config_free(&config);

    /* Missing '='. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "malformed.conf",
        "title = Good\n"
        "language en\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "malformed.conf:2:") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "expected 'key = value'") != NULL);
    lb_config_free(&config);

    /* Empty value. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "empty.conf",
        "title =    \n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "empty.conf:1:") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "non-empty") != NULL);
    lb_config_free(&config);

    /* Empty key. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "nokey.conf",
        " = value\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "non-empty") != NULL);
    lb_config_free(&config);

    /* Keys are case-sensitive: unknown key diagnostics should say so. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "case.conf",
        "Title = Wrong Case\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "unknown key 'Title'") != NULL);
    lb_config_free(&config);

    /* First error in a file wins; later valid lines are not reported. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "first.conf",
        "bogus = 1\n"
        "also-bogus = 2\n",
        path, sizeof(path)));
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_ERR_CONFIG);
    LB_TEST_CHECK(&test, strstr(error.message, "first.conf:1:") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "'bogus'") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "also-bogus") == NULL);
    lb_config_free(&config);

    /* Loading a missing file after a successful load must release old state. */
    LB_TEST_CHECK(&test, write_text_file(
        directory, "good.conf", "title = Old State\n", path, sizeof(path)));
    LB_TEST_CHECK(&test, lb_config_load(&config, path, &error) == LB_OK);
    LB_TEST_CHECK(&test, config.title != NULL && strcmp(config.title, "Old State") == 0);
    {
        char missing[1024];
        (void)expected_path(missing, sizeof(missing), directory, "does-not-exist.conf");
        lb_error_clear(&error);
        LB_TEST_CHECK(&test, lb_config_load(&config, missing, &error) == LB_ERR_IO);
    }
    LB_TEST_CHECK(&test, error.code == LB_ERR_IO);
    LB_TEST_CHECK(&test, strstr(error.message, "cannot open configuration") != NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "does-not-exist.conf") != NULL);
    LB_TEST_CHECK(&test, config.title == NULL && config.language == NULL
                           && config.source_dir == NULL && config.output_dir == NULL);
    lb_config_free(&config);

    /* Invalid API arguments. */
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(NULL, path, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
    lb_config_init(&config);
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, "", &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, config.title == NULL);
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_config_load(&config, NULL, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, config.title == NULL);
    lb_config_free(&config);

    capture = tmpfile();
    LB_TEST_CHECK(&test, capture != NULL);
    if (capture != NULL) {
        lb_error_clear(&error);
        LB_TEST_CHECK(&test, lb_config_print(capture, NULL, &error) == LB_ERR_INVALID_ARGUMENT);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
        lb_error_clear(&error);
        LB_TEST_CHECK(&test, lb_config_print(NULL, &config, &error) == LB_ERR_INVALID_ARGUMENT);
        (void)fclose(capture);
    }
    lb_config_free(&config);
    lb_config_free(NULL);
    lb_config_init(NULL);

    remove_temp_directory(directory);
    return lb_test_end(&test);
}
