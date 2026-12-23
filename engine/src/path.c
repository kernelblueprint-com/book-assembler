#include "path.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "memory.h"
#include "string.h"

static char *get_working_directory(lb_error *error)
{
    size_t size = 256;
    char *buffer = lb_malloc(size, error);

    if (buffer == NULL) {
        return NULL;
    }

    for (;;) {
        if (getcwd(buffer, size) != NULL) {
            return buffer;
        }
        if (errno != ERANGE) {
            int saved_errno = errno;
            free(buffer);
            LB_ERROR_SET(error, LB_ERR_IO,
                         "cannot determine the current directory: %s",
                         strerror(saved_errno));
            return NULL;
        }
        if (size > SIZE_MAX / 2) {
            free(buffer);
            LB_ERROR_SET(error, LB_ERR_IO, "current directory path is too long");
            return NULL;
        }
        size *= 2;
        {
            char *grown = lb_reallocarray(buffer, size, sizeof(*grown), error);
            if (grown == NULL) {
                free(buffer);
                return NULL;
            }
            buffer = grown;
        }
    }
}

/* Remove the final component from a normalized absolute path held in "out". */
static void path_pop_component(lb_string *out)
{
    while (out->length > 0 && out->data[out->length - 1] != '/') {
        out->length--;
    }
    if (out->length > 0) {
        out->length--;
    }
    if (out->data != NULL) {
        out->data[out->length] = '\0';
    }
}

/*
 * Produce a normalized copy of an absolute path. On success the result is a
 * new string; on failure *out_path is NULL. `out_path` is set before any work
 * so callers can unconditionally inspect it after an error.
 */
static lb_status normalize_absolute(const char *path, char **out_path,
                                    lb_error *error)
{
    lb_string out;
    lb_status status = LB_OK;
    char *result;
    size_t offset = 0;

    *out_path = NULL;
    if (path == NULL || path[0] != '/') {
        LB_ERROR_SET(error, LB_ERR_INTERNAL,
                     "cannot normalize a non-absolute path");
        return LB_ERR_INTERNAL;
    }

    lb_string_init(&out);
    while (path[offset] != '\0') {
        size_t start;
        size_t length;

        while (path[offset] == '/') {
            offset++;
        }
        start = offset;
        while (path[offset] != '\0' && path[offset] != '/') {
            offset++;
        }
        length = offset - start;

        if (length == 0 || (length == 1 && path[start] == '.')) {
            continue;
        }
        if (length == 2 && path[start] == '.' && path[start + 1] == '.') {
            path_pop_component(&out);
            continue;
        }

        status = lb_string_append_char(&out, '/', error);
        if (status == LB_OK) {
            status = lb_string_append_n(&out, path + start, length, error);
        }
        if (status != LB_OK) {
            lb_string_free(&out);
            return status;
        }
    }

    if (out.length == 0) {
        status = lb_string_append_char(&out, '/', error);
        if (status != LB_OK) {
            lb_string_free(&out);
            return status;
        }
    }

    result = lb_strdup(lb_string_cstr(&out), error);
    lb_string_free(&out);
    if (result == NULL) {
        return LB_ERR_ALLOC;
    }
    *out_path = result;
    return LB_OK;
}

lb_status lb_path_absolute(const char *path, char **out_absolute, lb_error *error)
{
    lb_string combined;
    char *working_directory;
    lb_status status;

    if (out_absolute == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "absolute path output pointer must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_absolute = NULL;

    if (path == NULL || path[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT, "path must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (path[0] == '/') {
        return normalize_absolute(path, out_absolute, error);
    }

    working_directory = get_working_directory(error);
    if (working_directory == NULL) {
        return LB_ERR_IO;
    }

    lb_string_init(&combined);
    status = lb_string_append(&combined, working_directory, error);
    if (status == LB_OK) {
        status = lb_string_append_char(&combined, '/', error);
    }
    if (status == LB_OK) {
        status = lb_string_append(&combined, path, error);
    }
    free(working_directory);
    if (status != LB_OK) {
        lb_string_free(&combined);
        return status;
    }

    status = normalize_absolute(lb_string_cstr(&combined), out_absolute, error);
    lb_string_free(&combined);
    return status;
}

lb_status lb_path_directory(const char *absolute_path, char **out_directory,
                            lb_error *error)
{
    const char *slash;

    if (out_directory == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "directory output pointer must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_directory = NULL;

    if (absolute_path == NULL || absolute_path[0] != '/') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "path '%s' is not absolute",
                     (absolute_path != NULL) ? absolute_path : "(null)");
        return LB_ERR_INVALID_ARGUMENT;
    }

    slash = strrchr(absolute_path, '/');
    if (slash == absolute_path) {
        *out_directory = lb_strdup("/", error);
    } else {
        *out_directory = lb_strndup(absolute_path,
                                    (size_t)(slash - absolute_path), error);
    }
    return (*out_directory != NULL) ? LB_OK : LB_ERR_ALLOC;
}

lb_status lb_path_resolve(const char *absolute_directory, const char *value,
                          char **out_path, lb_error *error)
{
    lb_string combined;
    lb_status status;

    if (out_path == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "resolved path output pointer must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_path = NULL;

    if (absolute_directory == NULL || absolute_directory[0] != '/') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "base directory must be an absolute path");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (value == NULL || value[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT, "path value must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (value[0] == '/') {
        return normalize_absolute(value, out_path, error);
    }

    lb_string_init(&combined);
    status = lb_string_append(&combined, absolute_directory, error);
    if (status == LB_OK) {
        status = lb_string_append_char(&combined, '/', error);
    }
    if (status == LB_OK) {
        status = lb_string_append(&combined, value, error);
    }
    if (status != LB_OK) {
        lb_string_free(&combined);
        return status;
    }

    status = normalize_absolute(lb_string_cstr(&combined), out_path, error);
    lb_string_free(&combined);
    return status;
}
