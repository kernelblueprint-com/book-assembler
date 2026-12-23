#include "file.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "memory.h"

lb_status lb_file_read_all(const char *path, char **out_data, size_t *out_length,
                           lb_error *error)
{
    FILE *file;
    long end;
    size_t length;
    char *data;
    int saved_errno;

    if (out_data == NULL || out_length == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "file read outputs must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_data = NULL;
    *out_length = 0;
    if (path == NULL || path[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT, "file path must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        saved_errno = errno;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open '%s' for reading: %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }

    if (fseek(file, 0L, SEEK_END) != 0) {
        saved_errno = errno;
        (void)fclose(file);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot seek '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    end = ftell(file);
    if (end < 0) {
        saved_errno = errno;
        (void)fclose(file);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot determine size of '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    if ((uintmax_t)end >= (uintmax_t)SIZE_MAX) {
        (void)fclose(file);
        LB_ERROR_SET(error, LB_ERR_IO, "file '%s' is too large to load", path);
        return LB_ERR_IO;
    }
    length = (size_t)end;
    if (fseek(file, 0L, SEEK_SET) != 0) {
        saved_errno = errno;
        (void)fclose(file);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot rewind '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }

    data = lb_malloc(length + 1, error);
    if (data == NULL) {
        (void)fclose(file);
        return LB_ERR_ALLOC;
    }
    if (length > 0 && fread(data, 1, length, file) != length) {
        saved_errno = errno;
        free(data);
        (void)fclose(file);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot read '%s': %s", path,
                     (saved_errno != 0) ? strerror(saved_errno) : "short read");
        return LB_ERR_IO;
    }
    data[length] = '\0';
    if (fclose(file) != 0) {
        saved_errno = errno;
        free(data);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot close '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }

    *out_data = data;
    *out_length = length;
    return LB_OK;
}

lb_status lb_file_write_all(const char *path, const char *data, size_t length,
                            lb_error *error)
{
    FILE *file;
    int saved_errno;

    if (path == NULL || path[0] == '\0' || (data == NULL && length != 0)) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "file write requires a path and data");
        return LB_ERR_INVALID_ARGUMENT;
    }

    file = fopen(path, "wb");
    if (file == NULL) {
        saved_errno = errno;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open '%s' for writing: %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    if (length > 0 && fwrite(data, 1, length, file) != length) {
        saved_errno = errno;
        (void)fclose(file);
        (void)remove(path);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot write '%s': %s", path,
                     (saved_errno != 0) ? strerror(saved_errno) : "short write");
        return LB_ERR_IO;
    }
    if (fclose(file) != 0) {
        saved_errno = errno;
        (void)remove(path);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot close '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    return LB_OK;
}

lb_status lb_file_is_regular(const char *path, int *out_is_regular, lb_error *error)
{
    struct stat info;

    if (path == NULL || out_is_regular == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "file check requires a path and output flag");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_is_regular = 0;
    if (stat(path, &info) == 0) {
        *out_is_regular = S_ISREG(info.st_mode) ? 1 : 0;
        return LB_OK;
    }
    if (errno == ENOENT || errno == ENOTDIR) {
        return LB_OK;
    }
    LB_ERROR_SET(error, LB_ERR_IO, "cannot inspect '%s': %s", path,
                 strerror(errno));
    return LB_ERR_IO;
}

static lb_status ensure_directory(const char *path, lb_error *error)
{
    struct stat info;

    if (mkdir(path, 0755) == 0) {
        return LB_OK;
    }
    if (errno == EEXIST) {
        if (stat(path, &info) == 0 && S_ISDIR(info.st_mode)) {
            return LB_OK;
        }
        LB_ERROR_SET(error, LB_ERR_IO, "'%s' exists and is not a directory", path);
        return LB_ERR_IO;
    }
    LB_ERROR_SET(error, LB_ERR_IO, "cannot create directory '%s': %s", path,
                 strerror(errno));
    return LB_ERR_IO;
}

lb_status lb_mkdir_p(const char *path, lb_error *error)
{
    char *copy;
    char *cursor;
    lb_status status = LB_OK;

    if (path == NULL || path[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "directory path must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }

    copy = lb_strdup(path, error);
    if (copy == NULL) {
        return LB_ERR_ALLOC;
    }

    for (cursor = copy + 1; *cursor != '\0'; cursor++) {
        if (*cursor == '/') {
            *cursor = '\0';
            status = ensure_directory(copy, error);
            *cursor = '/';
            if (status != LB_OK) {
                free(copy);
                return status;
            }
        }
    }
    status = ensure_directory(copy, error);
    free(copy);
    return status;
}
