#ifndef LINUXBOOK_FILE_H
#define LINUXBOOK_FILE_H

#include <stddef.h>

#include "error.h"

/*
 * Small, checked filesystem helpers used by document loading and rendering.
 * All functions return lb_status and fill the optional lb_error on failure.
 */

/*
 * Read a complete regular file. On success *out_data is a newly allocated
 * NUL-terminated buffer (it may contain NUL bytes; use *out_length) owned by
 * the caller. Files that cannot be seeked are rejected with LB_ERR_IO.
 */
lb_status lb_file_read_all(const char *path, char **out_data, size_t *out_length,
                           lb_error *error);

/*
 * Write `length` bytes to `path`, replacing any existing contents. On failure
 * an incomplete destination is removed when possible.
 */
lb_status lb_file_write_all(const char *path, const char *data, size_t length,
                            lb_error *error);

/*
 * Check whether `path` exists and is a regular file. A missing path (ENOENT
 * or ENOTDIR) is not an error: *out_is_regular is set to 0 and LB_OK returned.
 * Other filesystem failures return LB_ERR_IO.
 */
lb_status lb_file_is_regular(const char *path, int *out_is_regular, lb_error *error);

/*
 * Create `path` and all missing parent directories (mode 0755 before umask).
 * Existing directories are accepted. `path` must be non-empty.
 */
lb_status lb_mkdir_p(const char *path, lb_error *error);

#endif /* LINUXBOOK_FILE_H */
