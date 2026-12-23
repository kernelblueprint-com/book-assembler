#include "config.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "memory.h"
#include "path.h"

#define LB_CONFIG_TITLE_DEFAULT "Linux Internals"
#define LB_CONFIG_LANGUAGE_DEFAULT "en"
#define LB_CONFIG_SOURCE_DIR_DEFAULT "book"
#define LB_CONFIG_OUTPUT_DIR_DEFAULT "output"

typedef enum config_key {
    KEY_TITLE = 0,
    KEY_LANGUAGE,
    KEY_SOURCE_DIR,
    KEY_OUTPUT_DIR,
    KEY_KERNEL_SOURCE_DIR,
    KEY_COUNT
} config_key;

static const char *const key_names[KEY_COUNT] = {
    "title",
    "language",
    "source_dir",
    "output_dir",
    "kernel_source_dir"
};

static int is_ascii_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n'
        || value == '\v' || value == '\f';
}

static char *trim_left(char *text)
{
    while (*text != '\0' && is_ascii_space(*text)) {
        text++;
    }
    return text;
}

static void trim_right(char *text)
{
    size_t length = strlen(text);

    while (length > 0 && is_ascii_space(text[length - 1])) {
        length--;
    }
    text[length] = '\0';
}

void lb_config_init(lb_config *config)
{
    if (config == NULL) {
        return;
    }
    memset(config, 0, sizeof(*config));
}

void lb_config_free(lb_config *config)
{
    if (config == NULL) {
        return;
    }
    free(config->config_path);
    free(config->title);
    free(config->language);
    free(config->source_dir);
    free(config->output_dir);
    free(config->kernel_source_dir);
    memset(config, 0, sizeof(*config));
}

static int key_from_name(const char *name)
{
    size_t index;

    for (index = 0; index < (size_t)KEY_COUNT; index++) {
        if (strcmp(name, key_names[index]) == 0) {
            return (int)index;
        }
    }
    return -1;
}

static lb_status replace_with_copy(char **slot, const char *value, lb_error *error)
{
    char *copy = lb_strdup(value, error);

    if (copy == NULL) {
        return LB_ERR_ALLOC;
    }
    free(*slot);
    *slot = copy;
    return LB_OK;
}

static lb_status replace_with_resolved_path(char **slot, const char *base_directory,
                                            const char *value, lb_error *error)
{
    char *resolved = NULL;
    lb_status status;

    status = lb_path_resolve(base_directory, value, &resolved, error);
    if (status != LB_OK) {
        return status;
    }
    free(*slot);
    *slot = resolved;
    return LB_OK;
}

static lb_status apply_setting(lb_config *config, config_key key, const char *value,
                               const char *base_directory, lb_error *error)
{
    switch (key) {
    case KEY_TITLE:
        return replace_with_copy(&config->title, value, error);
    case KEY_LANGUAGE:
        return replace_with_copy(&config->language, value, error);
    case KEY_SOURCE_DIR:
        return replace_with_resolved_path(&config->source_dir, base_directory,
                                          value, error);
    case KEY_OUTPUT_DIR:
        return replace_with_resolved_path(&config->output_dir, base_directory,
                                          value, error);
    case KEY_KERNEL_SOURCE_DIR:
        return replace_with_resolved_path(&config->kernel_source_dir,
                                          base_directory, value, error);
    case KEY_COUNT:
        break;
    }
    LB_ERROR_SET(error, LB_ERR_INTERNAL, "unhandled configuration key");
    return LB_ERR_INTERNAL;
}

static lb_status load_defaults(lb_config *config, const char *base_directory,
                               lb_error *error)
{
    lb_status status;

    status = replace_with_copy(&config->title, LB_CONFIG_TITLE_DEFAULT, error);
    if (status == LB_OK) {
        status = replace_with_copy(&config->language, LB_CONFIG_LANGUAGE_DEFAULT,
                                   error);
    }
    if (status == LB_OK) {
        status = replace_with_resolved_path(&config->source_dir, base_directory,
                                            LB_CONFIG_SOURCE_DIR_DEFAULT, error);
    }
    if (status == LB_OK) {
        status = replace_with_resolved_path(&config->output_dir, base_directory,
                                            LB_CONFIG_OUTPUT_DIR_DEFAULT, error);
    }
    return status;
}

/*
 * Parse and apply one physical line from `label`. The line buffer is modified
 * in place. Syntax errors identify `label` and `line_number`; allocation
 * errors keep their original diagnostic.
 */
static lb_status apply_config_line(lb_config *config, const char *label,
                                   unsigned long line_number, char *line,
                                   size_t line_length, const char *base_directory,
                                   int *seen, lb_error *error)
{
    char *start;
    char *equals;
    char *value;
    int key_index;
    lb_status status;

    if (memchr(line, '\0', line_length) != NULL) {
        LB_ERROR_SET(error, LB_ERR_CONFIG,
                     "%s:%lu: configuration contains a NUL byte", label,
                     line_number);
        return LB_ERR_CONFIG;
    }

    start = trim_left(line);
    trim_right(start);
    if (*start == '\0' || *start == '#') {
        return LB_OK;
    }

    equals = strchr(start, '=');
    if (equals == NULL) {
        LB_ERROR_SET(error, LB_ERR_CONFIG, "%s:%lu: expected 'key = value'", label,
                     line_number);
        return LB_ERR_CONFIG;
    }

    *equals = '\0';
    trim_right(start);
    value = trim_left(equals + 1);
    trim_right(value);

    if (*start == '\0' || *value == '\0') {
        LB_ERROR_SET(error, LB_ERR_CONFIG,
                     "%s:%lu: key and value must both be non-empty", label,
                     line_number);
        return LB_ERR_CONFIG;
    }

    key_index = key_from_name(start);
    if (key_index < 0) {
        LB_ERROR_SET(error, LB_ERR_CONFIG, "%s:%lu: unknown key '%s'", label,
                     line_number, start);
        return LB_ERR_CONFIG;
    }
    if (seen[key_index]) {
        LB_ERROR_SET(error, LB_ERR_CONFIG, "%s:%lu: duplicate key '%s'", label,
                     line_number, start);
        return LB_ERR_CONFIG;
    }

    {
        const unsigned char *cursor = (const unsigned char *)value;
        for (; *cursor != '\0'; cursor++) {
            if (*cursor < 0x20 || *cursor == 0x7f) {
                LB_ERROR_SET(error, LB_ERR_CONFIG,
                             "%s:%lu: value for '%s' contains a control "
                             "character", label, line_number, start);
                return LB_ERR_CONFIG;
            }
        }
    }
    if (key_index == KEY_LANGUAGE) {
        const unsigned char *cursor = (const unsigned char *)value;
        int valid = *cursor != '\0';
        for (; valid && *cursor != '\0'; cursor++) {
            valid = (*cursor >= 'a' && *cursor <= 'z')
                || (*cursor >= 'A' && *cursor <= 'Z')
                || (*cursor >= '0' && *cursor <= '9') || *cursor == '-';
        }
        if (!valid) {
            LB_ERROR_SET(error, LB_ERR_CONFIG,
                         "%s:%lu: language '%s' is not a valid language tag",
                         label, line_number, value);
            return LB_ERR_CONFIG;
        }
    }
    status = apply_setting(config, (config_key)key_index, value, base_directory,
                           error);
    if (status != LB_OK) {
        if (error != NULL && error->code == LB_OK) {
            LB_ERROR_SET(error, status, "%s:%lu: cannot apply key '%s'", label,
                         line_number, start);
        }
        return status;
    }
    seen[key_index] = 1;
    return LB_OK;
}

lb_status lb_config_load(lb_config *config, const char *path, lb_error *error)
{
    FILE *file = NULL;
    char *line = NULL;
    size_t line_capacity = 0;
    char *absolute_config = NULL;
    char *base_directory = NULL;
    lb_status status = LB_OK;
    int seen[KEY_COUNT] = {0};
    unsigned long line_number = 0;

    if (config == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "configuration output must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_config_free(config);

    if (path == NULL || path[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "configuration path must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }

    status = lb_path_absolute(path, &absolute_config, error);
    if (status != LB_OK) {
        goto fail;
    }
    status = lb_path_directory(absolute_config, &base_directory, error);
    if (status != LB_OK) {
        goto fail;
    }
    status = load_defaults(config, base_directory, error);
    if (status != LB_OK) {
        goto fail;
    }

    file = fopen(path, "r");
    if (file == NULL) {
        int saved_errno = errno;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open configuration '%s': %s", path,
                     strerror(saved_errno));
        status = LB_ERR_IO;
        goto fail;
    }

    for (;;) {
        ssize_t bytes_read = getline(&line, &line_capacity, file);

        if (bytes_read < 0) {
            if (feof(file)) {
                break;
            }
            if (errno != 0) {
                LB_ERROR_SET(error, LB_ERR_IO,
                             "cannot read configuration '%s': %s", path,
                             strerror(errno));
            } else {
                LB_ERROR_SET(error, LB_ERR_IO, "cannot read configuration '%s'",
                             path);
            }
            status = LB_ERR_IO;
            goto fail;
        }

        line_number++;
        if (bytes_read > 1024 * 1024) {
            LB_ERROR_SET(error, LB_ERR_CONFIG,
                         "%s:%lu: configuration line is too long", path,
                         line_number);
            status = LB_ERR_CONFIG;
            goto fail;
        }
        status = apply_config_line(config, path, line_number, line,
                                   (size_t)bytes_read, base_directory, seen, error);
        if (status != LB_OK) {
            goto fail;
        }
    }

    if (fclose(file) != 0) {
        file = NULL;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot close configuration '%s': %s", path,
                     strerror(errno));
        status = LB_ERR_IO;
        goto fail;
    }
    file = NULL;

    config->config_path = absolute_config;
    absolute_config = NULL;
    free(line);
    free(base_directory);
    return LB_OK;

fail:
    if (file != NULL) {
        (void)fclose(file);
    }
    free(line);
    free(absolute_config);
    free(base_directory);
    lb_config_free(config);
    return status;
}

static lb_status print_setting(FILE *stream, const char *key, const char *value,
                               lb_error *error)
{
    if (fprintf(stream, "%s = %s\n", key, (value != NULL) ? value : "(unset)") < 0) {
        LB_ERROR_SET(error, LB_ERR_IO, "cannot write configuration: %s",
                     strerror(errno));
        return LB_ERR_IO;
    }
    return LB_OK;
}

lb_status lb_config_print(FILE *stream, const lb_config *config, lb_error *error)
{
    lb_status status;

    if (stream == NULL || config == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "output stream and configuration must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }

    status = print_setting(stream, "config", config->config_path, error);
    if (status == LB_OK) {
        status = print_setting(stream, "title", config->title, error);
    }
    if (status == LB_OK) {
        status = print_setting(stream, "language", config->language, error);
    }
    if (status == LB_OK) {
        status = print_setting(stream, "source_dir", config->source_dir, error);
    }
    if (status == LB_OK) {
        status = print_setting(stream, "output_dir", config->output_dir, error);
    }
    if (status == LB_OK) {
        status = print_setting(stream, "kernel_source_dir",
                               config->kernel_source_dir, error);
    }
    return status;
}
