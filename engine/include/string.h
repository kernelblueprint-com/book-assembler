#ifndef LINUXBOOK_STRING_H
#define LINUXBOOK_STRING_H

#include <stddef.h>

#include "error.h"

/*
 * Growable, NUL-terminated byte string.
 *
 * Ownership: an initialized lb_string owns its heap buffer. The buffer is
 * released only by lb_string_free(). lb_string_clear() keeps the allocation
 * for reuse. The pointer returned by lb_string_cstr() is borrowed and is
 * invalidated by any operation that may reallocate or by lb_string_free().
 *
 * Invariant: when data != NULL, capacity >= length + 1 and
 * data[length] == '\0'. An empty, never-grown string has data == NULL,
 * capacity == 0; lb_string_cstr() still returns a valid empty string.
 */

typedef struct lb_string {
    char *data;
    size_t length;
    size_t capacity;
} lb_string;

/* Initialize an empty string. Safe on a zeroed struct. */
void lb_string_init(lb_string *string);

/* Release the buffer and reset the struct to the empty state. */
void lb_string_free(lb_string *string);

/* Set length to zero while retaining the allocated capacity. */
void lb_string_clear(lb_string *string);

/* Borrowed NUL-terminated view; never NULL for an initialized string. */
const char *lb_string_cstr(const lb_string *string);

/* Current length in bytes, excluding the terminator. */
size_t lb_string_length(const lb_string *string);

/*
 * Ensure room for `additional` more bytes plus the terminator. The string
 * contents and length are unchanged. Fails with LB_ERR_ALLOC without
 * modifying the string if growth is impossible.
 */
lb_status lb_string_reserve(lb_string *string, size_t additional, lb_error *error);

/* Append `count` bytes from `bytes`. `bytes` may be NULL only when count == 0. */
lb_status lb_string_append_n(lb_string *string, const char *bytes, size_t count,
                             lb_error *error);

/* Append a NUL-terminated string. */
lb_status lb_string_append(lb_string *string, const char *text, lb_error *error);

/* Append one byte. */
lb_status lb_string_append_char(lb_string *string, char value, lb_error *error);

/* Append printf-style formatted text. */
lb_status lb_string_append_format(lb_string *string, lb_error *error,
                                  const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

#endif /* LINUXBOOK_STRING_H */
