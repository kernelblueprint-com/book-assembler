#include "vector.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "memory.h"

#define LB_VECTOR_INITIAL_CAPACITY 8U

void lb_vector_init(lb_vector *vector, size_t element_size)
{
    if (vector == NULL) {
        return;
    }
    vector->data = NULL;
    vector->length = 0;
    vector->capacity = 0;
    vector->element_size = element_size;
}

void lb_vector_free(lb_vector *vector)
{
    if (vector == NULL) {
        return;
    }
    free(vector->data);
    vector->data = NULL;
    vector->length = 0;
    vector->capacity = 0;
    /* element_size is kept so a freed vector still describes its element type. */
}

void lb_vector_clear(lb_vector *vector)
{
    if (vector == NULL) {
        return;
    }
    vector->length = 0;
}

size_t lb_vector_length(const lb_vector *vector)
{
    return (vector != NULL) ? vector->length : 0;
}

void *lb_vector_at(lb_vector *vector, size_t index)
{
    if (vector == NULL || vector->data == NULL || index >= vector->length) {
        return NULL;
    }
    return vector->data + index * vector->element_size;
}

const void *lb_vector_at_const(const lb_vector *vector, size_t index)
{
    if (vector == NULL || vector->data == NULL || index >= vector->length) {
        return NULL;
    }
    return vector->data + index * vector->element_size;
}

lb_status lb_vector_reserve(lb_vector *vector, size_t additional, lb_error *error)
{
    size_t required;
    size_t capacity;
    unsigned char *data;

    if (vector == NULL || vector->element_size == 0) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "vector is NULL or has a zero element size");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (additional > SIZE_MAX - vector->length) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "vector length overflow");
        return LB_ERR_ALLOC;
    }

    required = vector->length + additional;
    if (required <= vector->capacity) {
        return LB_OK;
    }

    capacity = (vector->capacity == 0) ? LB_VECTOR_INITIAL_CAPACITY : vector->capacity;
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
    if (capacity > SIZE_MAX / vector->element_size) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "vector capacity overflow");
        return LB_ERR_ALLOC;
    }

    data = lb_reallocarray(vector->data, capacity, vector->element_size, error);
    if (data == NULL) {
        return LB_ERR_ALLOC;
    }

    vector->data = data;
    vector->capacity = capacity;
    return LB_OK;
}

lb_status lb_vector_push(lb_vector *vector, const void *element, lb_error *error)
{
    lb_status status;

    if (vector == NULL || element == NULL || vector->element_size == 0) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot push a NULL element or use an uninitialized vector");
        return LB_ERR_INVALID_ARGUMENT;
    }

    status = lb_vector_reserve(vector, 1, error);
    if (status != LB_OK) {
        return status;
    }

    memcpy(vector->data + vector->length * vector->element_size, element,
           vector->element_size);
    vector->length++;
    return LB_OK;
}

lb_status lb_vector_pop(lb_vector *vector, void *out, lb_error *error)
{
    if (vector == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT, "cannot pop from a NULL vector");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (vector->length == 0) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND, "cannot pop from an empty vector");
        return LB_ERR_NOT_FOUND;
    }

    vector->length--;
    if (out != NULL) {
        memcpy(out, vector->data + vector->length * vector->element_size,
               vector->element_size);
    }
    return LB_OK;
}
