#define _POSIX_C_SOURCE 200809L

#include "file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "memory.h"

/* Chapters, kernel sources and indexes are text; refuse absurd inputs rather
 * than exhausting memory on a hostile or accidental file (e.g. /dev/zero via
 * a symlink, or a multi-gigabyte dump named *.html). */
#define LB_FILE_MAX_BYTES ((size_t)64 * 1024 * 1024)

lb_status lb_file_read_all(const char *path, char **out_data, size_t *out_length,
                           lb_error *error)
{
    int fd;
    struct stat info;
    size_t length;
    size_t offset = 0;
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

    /* O_NOFOLLOW: a symlinked chapter/kernel file must not silently pull
     * content from outside the book/kernel tree. */
    fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        saved_errno = errno;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open '%s' for reading: %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    if (fstat(fd, &info) != 0) {
        saved_errno = errno;
        (void)close(fd);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot inspect '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }
    if (!S_ISREG(info.st_mode)) {
        (void)close(fd);
        LB_ERROR_SET(error, LB_ERR_IO, "'%s' is not a regular file", path);
        return LB_ERR_IO;
    }
    if (info.st_size < 0 || (uintmax_t)info.st_size > (uintmax_t)LB_FILE_MAX_BYTES) {
        (void)close(fd);
        LB_ERROR_SET(error, LB_ERR_IO,
                     "file '%s' exceeds the %zu-byte read limit", path,
                     LB_FILE_MAX_BYTES);
        return LB_ERR_IO;
    }
    length = (size_t)info.st_size;

    data = lb_malloc(length + 1, error);
    if (data == NULL) {
        (void)close(fd);
        return LB_ERR_ALLOC;
    }
    while (offset < length) {
        ssize_t got = read(fd, data + offset, length - offset);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            saved_errno = errno;
            free(data);
            (void)close(fd);
            LB_ERROR_SET(error, LB_ERR_IO, "cannot read '%s': %s", path,
                         strerror(saved_errno));
            return LB_ERR_IO;
        }
        if (got == 0) {
            break; /* file shrank while reading */
        }
        offset += (size_t)got;
    }
    /* Detect growth past the fstat size (and past the cap) instead of
     * silently truncating. */
    {
        char extra;
        ssize_t got;
        do {
            got = read(fd, &extra, 1);
        } while (got < 0 && errno == EINTR);
        if (got > 0) {
            free(data);
            (void)close(fd);
            LB_ERROR_SET(error, LB_ERR_IO,
                         "file '%s' changed size while reading", path);
            return LB_ERR_IO;
        }
        if (got < 0) {
            saved_errno = errno;
            free(data);
            (void)close(fd);
            LB_ERROR_SET(error, LB_ERR_IO, "cannot read '%s': %s", path,
                         strerror(saved_errno));
            return LB_ERR_IO;
        }
    }
    data[offset] = '\0';
    if (close(fd) != 0) {
        saved_errno = errno;
        free(data);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot close '%s': %s", path,
                     strerror(saved_errno));
        return LB_ERR_IO;
    }

    *out_data = data;
    *out_length = offset;
    return LB_OK;
}

/* True when `path` already holds exactly these bytes (incremental builds
 * then leave mtime untouched, so downstream tools see no spurious change). */
static int file_already_matches(const char *path, const char *data, size_t length)
{
    char *existing = NULL;
    size_t existing_length = 0;
    int matches;

    if (lb_file_read_all(path, &existing, &existing_length, NULL) != LB_OK) {
        return 0;
    }
    matches = existing_length == length
        && (length == 0 || memcmp(existing, data, length) == 0);
    free(existing);
    return matches;
}

lb_status lb_file_write_all(const char *path, const char *data, size_t length,
                            lb_error *error)
{
    char *temporary = NULL;
    const char *slash;
    size_t directory_length;
    size_t offset = 0;
    int fd = -1;
    int saved_errno = 0;
    lb_status status = LB_OK;

    if (path == NULL || path[0] == '\0' || (data == NULL && length != 0)) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "file write requires a path and data");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (file_already_matches(path, data, length)) {
        return LB_OK;
    }

    /* Write to a sibling temp file and rename: readers never see a partial
     * page, a failed write leaves the previous file intact, and rename
     * replaces a symlink itself instead of following it out of the output
     * tree. */
    slash = strrchr(path, '/');
    directory_length = (slash != NULL) ? (size_t)(slash - path) : 0;
    temporary = lb_malloc(directory_length + 32, error);
    if (temporary == NULL) {
        return LB_ERR_ALLOC;
    }
    if (slash != NULL && directory_length > 0) {
        memcpy(temporary, path, directory_length);
        memcpy(temporary + directory_length, "/.linuxbook-tmp-XXXXXX", 23);
    } else if (slash != NULL) {
        memcpy(temporary, "/.linuxbook-tmp-XXXXXX", 23);
    } else {
        memcpy(temporary, ".linuxbook-tmp-XXXXXX", 22);
    }

    fd = mkstemp(temporary);
    if (fd < 0) {
        saved_errno = errno;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot create temporary file for '%s': %s",
                     path, strerror(saved_errno));
        free(temporary);
        return LB_ERR_IO;
    }
    (void)fchmod(fd, 0644);
    while (offset < length) {
        ssize_t written = write(fd, data + offset, length - offset);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            saved_errno = errno;
            status = LB_ERR_IO;
            break;
        }
        if (written == 0) {
            saved_errno = EIO;
            status = LB_ERR_IO;
            break;
        }
        offset += (size_t)written;
    }
    if (status == LB_OK && fsync(fd) != 0) {
        saved_errno = errno;
        status = LB_ERR_IO;
    }
    if (close(fd) != 0 && status == LB_OK) {
        saved_errno = errno;
        status = LB_ERR_IO;
    }
    if (status == LB_OK && rename(temporary, path) != 0) {
        saved_errno = errno;
        status = LB_ERR_IO;
    }
    if (status != LB_OK) {
        (void)unlink(temporary);
        LB_ERROR_SET(error, LB_ERR_IO, "cannot write '%s': %s", path,
                     strerror(saved_errno != 0 ? saved_errno : EIO));
    }
    free(temporary);
    return status;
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
    /* lstat, not stat: symlinks are not regular files for our purposes, so a
     * linked chapter/index/kernel file cannot escape its tree. */
    if (lstat(path, &info) == 0) {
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
        /* A symlink to a directory is refused: output must not be redirected
         * outside the configured tree by a planted link. */
        if (lstat(path, &info) == 0 && S_ISDIR(info.st_mode)) {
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
            if (copy[0] != '\0') {
                status = ensure_directory(copy, error);
            }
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
