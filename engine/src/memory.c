#include "memory.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void *lb_malloc(size_t size, lb_error *error)
{
    void *block;

    /* Allocate one byte for zero-sized requests so NULL always means failure. */
    block = malloc(size == 0 ? 1 : size);
    if (block == NULL) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "cannot allocate %zu byte(s)", size);
    }
    return block;
}

void *lb_calloc(size_t count, size_t size, lb_error *error)
{
    void *block;

    if (size != 0 && count > SIZE_MAX / size) {
        LB_ERROR_SET(error, LB_ERR_ALLOC,
                     "allocation size overflow (%zu elements of %zu bytes)",
                     count, size);
        return NULL;
    }

    if (count == 0 || size == 0) {
        return lb_malloc(0, error);
    }

    block = calloc(count, size);
    if (block == NULL) {
        LB_ERROR_SET(error, LB_ERR_ALLOC,
                     "cannot allocate %zu element(s) of %zu byte(s)",
                     count, size);
    }
    return block;
}

void *lb_reallocarray(void *pointer, size_t count, size_t size, lb_error *error)
{
    void *block;

    if (size != 0 && count > SIZE_MAX / size) {
        LB_ERROR_SET(error, LB_ERR_ALLOC,
                     "allocation size overflow (%zu elements of %zu bytes)",
                     count, size);
        return NULL;
    }

    block = realloc(pointer, count == 0 || size == 0 ? 1 : count * size);
    if (block == NULL) {
        LB_ERROR_SET(error, LB_ERR_ALLOC,
                     "cannot resize allocation to %zu element(s) of %zu byte(s)",
                     count, size);
    }
    return block;
}

char *lb_strdup(const char *text, lb_error *error)
{
    return lb_strndup(text, (text != NULL) ? strlen(text) : 0, error);
}

char *lb_strndup(const char *text, size_t length, lb_error *error)
{
    char *copy;
    size_t actual_length;

    if (text == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot copy a NULL string");
        return NULL;
    }

    actual_length = 0;
    while (actual_length < length && text[actual_length] != '\0') {
        actual_length++;
    }

    if (actual_length == SIZE_MAX) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "string is too long to copy");
        return NULL;
    }

    copy = lb_malloc(actual_length + 1, error);
    if (copy == NULL) {
        return NULL;
    }

    if (actual_length > 0) {
        memcpy(copy, text, actual_length);
    }
    copy[actual_length] = '\0';
    return copy;
}
