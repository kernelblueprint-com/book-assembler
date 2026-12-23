#ifndef LINUXBOOK_MEMORY_H
#define LINUXBOOK_MEMORY_H

#include <stddef.h>

#include "error.h"

/*
 * Checked allocation helpers.
 *
 * Every helper returns NULL on failure and records LB_ERR_ALLOC (or
 * LB_ERR_INVALID_ARGUMENT for a NULL text argument) in `error` when it is
 * non-NULL. The caller always owns the returned block and releases it with
 * free().
 *
 * lb_malloc(0) and lb_calloc(0, n) still return a unique non-NULL pointer
 * when allocation succeeds, so NULL unambiguously means failure.
 */

void *lb_malloc(size_t size, lb_error *error);
void *lb_calloc(size_t count, size_t size, lb_error *error);

/*
 * Resize an array of `count` objects of `size` bytes with multiplication
 * overflow checking. On failure the original block is left untouched.
 */
void *lb_reallocarray(void *pointer, size_t count, size_t size, lb_error *error);

/* Duplicate a NUL-terminated string. */
char *lb_strdup(const char *text, lb_error *error);

/*
 * Duplicate at most `length` bytes, stopping early at a NUL byte, and always
 * NUL-terminate the result. `text` need not be terminated within `length`.
 */
char *lb_strndup(const char *text, size_t length, lb_error *error);

#endif /* LINUXBOOK_MEMORY_H */
