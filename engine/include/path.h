#ifndef LINUXBOOK_PATH_H
#define LINUXBOOK_PATH_H

#include "error.h"

/*
 * Path utilities for lexically normalized absolute paths.
 *
 * These functions operate on strings only. They never touch the filesystem
 * (apart from determining the current working directory for relative input),
 * so target paths are allowed not to exist. Resolution is purely lexical:
 * repeated separators and "." components are removed, and ".." removes the
 * preceding component (clamped at the filesystem root).
 *
 * Ownership: every successful call stores a newly allocated path in
 * *out_path. The caller owns it and releases it with free(). On failure
 * *out_path is set to NULL and nothing is left allocated.
 */

/*
 * Convert `path` to a normalized absolute path. Relative paths are prefixed
 * with the current working directory. `path` must be non-NULL and non-empty.
 */
lb_status lb_path_absolute(const char *path, char **out_absolute, lb_error *error);

/*
 * Extract the directory part of a normalized absolute file path.
 * "/a/b" -> "/a"; "/file" -> "/"; "/" -> "/".
 * `absolute_path` must start with '/'.
 */
lb_status lb_path_directory(const char *absolute_path, char **out_directory,
                            lb_error *error);

/*
 * Resolve a configured or referenced path `value` against an absolute
 * directory. An absolute `value` replaces the directory; a relative value is
 * appended to it. The result is normalized as described above.
 */
lb_status lb_path_resolve(const char *absolute_directory, const char *value,
                          char **out_path, lb_error *error);

#endif /* LINUXBOOK_PATH_H */
