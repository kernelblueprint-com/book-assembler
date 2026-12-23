#ifndef LINUXBOOK_ERROR_H
#define LINUXBOOK_ERROR_H

#include <stddef.h>
#include <stdio.h>

/*
 * Error handling for linuxbook.
 *
 * An lb_error is a plain caller-owned value. It never owns heap memory:
 * `file` points to a string literal and `message` is stored inline. This
 * keeps error paths allocation-free and makes cleanup predictable.
 *
 * Convention: functions return lb_status. LB_OK means success. On any other
 * status, a function that accepts an lb_error* fills it with a diagnostic
 * unless the pointer is NULL. Callers must treat the error object as
 * read-only after a call returns.
 */

#define LB_ERROR_MESSAGE_MAX 512

typedef enum lb_status {
    LB_OK = 0,
    LB_ERR_INVALID_ARGUMENT,
    LB_ERR_ALLOC,
    LB_ERR_IO,
    LB_ERR_CONFIG,
    LB_ERR_PARSE,
    LB_ERR_UNSUPPORTED,
    LB_ERR_NOT_FOUND,
    LB_ERR_DUPLICATE,
    LB_ERR_INTERNAL
} lb_status;

typedef struct lb_error {
    lb_status code;
    const char *file; /* source location inside linuxbook, not the bad input */
    int line;
    char message[LB_ERROR_MESSAGE_MAX];
} lb_error;

/* Human-readable, stable name for a status code ("ok", "parse error", ...). */
const char *lb_status_name(lb_status status);

/* Reset `error` to LB_OK. Passing NULL is a no-op. */
void lb_error_clear(lb_error *error);

/*
 * Record a formatted diagnostic. `file` and `line` identify the linuxbook
 * source location that detected the problem. The message is truncated safely
 * if it does not fit in lb_error.message. Passing status LB_OK clears error.
 */
void lb_error_set(lb_error *error, lb_status status, const char *file,
                  int line, const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 5, 6)))
#endif
    ;

/* Format and write a diagnostic to `stream` (stderr when NULL). LB_OK is a no-op. */
void lb_error_print(const lb_error *error, FILE *stream, const char *context);

/* Preferred call site form: records __FILE__ and __LINE__ of the caller. */
#define LB_ERROR_SET(error, status, ...) \
    lb_error_set((error), (status), __FILE__, __LINE__, __VA_ARGS__)

#endif /* LINUXBOOK_ERROR_H */
