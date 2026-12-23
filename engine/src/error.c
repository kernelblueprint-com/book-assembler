#include "error.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const char *lb_status_name(lb_status status)
{
    switch (status) {
    case LB_OK:
        return "ok";
    case LB_ERR_INVALID_ARGUMENT:
        return "invalid argument";
    case LB_ERR_ALLOC:
        return "out of memory";
    case LB_ERR_IO:
        return "I/O error";
    case LB_ERR_CONFIG:
        return "configuration error";
    case LB_ERR_PARSE:
        return "parse error";
    case LB_ERR_UNSUPPORTED:
        return "unsupported";
    case LB_ERR_NOT_FOUND:
        return "not found";
    case LB_ERR_DUPLICATE:
        return "duplicate";
    case LB_ERR_INTERNAL:
        return "internal error";
    }
    return "unknown error";
}

void lb_error_clear(lb_error *error)
{
    if (error == NULL) {
        return;
    }
    error->code = LB_OK;
    error->file = NULL;
    error->line = 0;
    error->message[0] = '\0';
}

void lb_error_set(lb_error *error, lb_status status, const char *file,
                  int line, const char *format, ...)
{
    va_list arguments;

    if (error == NULL) {
        return;
    }
    if (status == LB_OK) {
        lb_error_clear(error);
        return;
    }

    error->code = status;
    error->file = (file != NULL) ? file : "(unknown)";
    error->line = line;

    if (format == NULL) {
        (void)snprintf(error->message, sizeof(error->message),
                       "%s (no detail provided)", lb_status_name(status));
        return;
    }

    va_start(arguments, format);
    if (vsnprintf(error->message, sizeof(error->message), format, arguments) < 0) {
        /* Encoding errors are unusual, but the error object must stay valid. */
        (void)snprintf(error->message, sizeof(error->message),
                       "%s (diagnostic formatting failed)",
                       lb_status_name(status));
    }
    va_end(arguments);
}

void lb_error_print(const lb_error *error, FILE *stream, const char *context)
{
    FILE *destination;

    if (error == NULL || error->code == LB_OK) {
        return;
    }

    destination = (stream != NULL) ? stream : stderr;
    (void)fprintf(destination, "linuxbook: error: ");
    if (context != NULL && context[0] != '\0') {
        (void)fprintf(destination, "%s: ", context);
    }
    (void)fprintf(destination, "%s (%s:%d)\n", error->message,
                  (error->file != NULL) ? error->file : "(unknown)", error->line);
}
