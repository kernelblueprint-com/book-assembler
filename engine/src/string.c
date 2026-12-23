#include "string.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "memory.h"

#define LB_STRING_INITIAL_CAPACITY 32U

void lb_string_init(lb_string *string)
{
    if (string == NULL) {
        return;
    }
    string->data = NULL;
    string->length = 0;
    string->capacity = 0;
}

void lb_string_free(lb_string *string)
{
    if (string == NULL) {
        return;
    }
    free(string->data);
    string->data = NULL;
    string->length = 0;
    string->capacity = 0;
}

void lb_string_clear(lb_string *string)
{
    if (string == NULL) {
        return;
    }
    string->length = 0;
    if (string->data != NULL) {
        string->data[0] = '\0';
    }
}

const char *lb_string_cstr(const lb_string *string)
{
    if (string == NULL || string->data == NULL) {
        return "";
    }
    return string->data;
}

size_t lb_string_length(const lb_string *string)
{
    return (string != NULL) ? string->length : 0;
}

lb_status lb_string_reserve(lb_string *string, size_t additional, lb_error *error)
{
    size_t required;
    size_t capacity;
    char *data;

    if (string == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot reserve space in a NULL string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (string->length == SIZE_MAX
        || additional > SIZE_MAX - string->length - 1) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "string length overflow");
        return LB_ERR_ALLOC;
    }

    required = string->length + additional + 1;
    if (required <= string->capacity) {
        return LB_OK;
    }

    capacity = (string->capacity == 0) ? LB_STRING_INITIAL_CAPACITY : string->capacity;
    while (capacity < required) {
        if (capacity > SIZE_MAX / 2) {
            capacity = required;
            break;
        }
        capacity *= 2;
    }
    if (capacity < required) {
        capacity = required;
    }

    data = lb_reallocarray(string->data, capacity, sizeof(*data), error);
    if (data == NULL) {
        return LB_ERR_ALLOC;
    }

    string->data = data;
    string->capacity = capacity;
    string->data[string->length] = '\0';
    return LB_OK;
}

lb_status lb_string_append_n(lb_string *string, const char *bytes, size_t count,
                             lb_error *error)
{
    lb_status status;

    if (string == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot append to a NULL string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (bytes == NULL) {
        if (count != 0) {
            LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                         "cannot append %zu bytes from NULL", count);
            return LB_ERR_INVALID_ARGUMENT;
        }
        return LB_OK;
    }

    status = lb_string_reserve(string, count, error);
    if (status != LB_OK) {
        return status;
    }
    if (count > 0) {
        memcpy(string->data + string->length, bytes, count);
        string->length += count;
    }
    string->data[string->length] = '\0';
    return LB_OK;
}

lb_status lb_string_append(lb_string *string, const char *text, lb_error *error)
{
    if (text == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot append a NULL string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    return lb_string_append_n(string, text, strlen(text), error);
}

lb_status lb_string_append_char(lb_string *string, char value, lb_error *error)
{
    return lb_string_append_n(string, &value, 1, error);
}

lb_status lb_string_append_format(lb_string *string, lb_error *error,
                                  const char *format, ...)
{
    va_list arguments;
    va_list measure;
    int needed;
    lb_status status;

    if (string == NULL || format == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot format a NULL string or format");
        return LB_ERR_INVALID_ARGUMENT;
    }

    va_start(arguments, format);
    va_copy(measure, arguments);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed < 0) {
        va_end(arguments);
        LB_ERROR_SET(error, LB_ERR_INTERNAL, "could not format appended text");
        return LB_ERR_INTERNAL;
    }

    status = lb_string_reserve(string, (size_t)needed, error);
    if (status != LB_OK) {
        va_end(arguments);
        return status;
    }

    /* Reserve guarantees room for needed bytes plus the existing terminator. */
    (void)vsnprintf(string->data + string->length, (size_t)needed + 1, format,
                    arguments);
    va_end(arguments);
    string->length += (size_t)needed;
    return LB_OK;
}
