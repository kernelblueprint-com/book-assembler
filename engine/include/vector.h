#ifndef LINUXBOOK_VECTOR_H
#define LINUXBOOK_VECTOR_H

#include <stddef.h>

#include "error.h"

/*
 * Generic contiguous vector.
 *
 * The vector owns one heap block storing `length` elements of `element_size`
 * bytes each. Element type is fixed at initialization. Elements are copied
 * in and out by value; the vector never owns pointers stored inside elements.
 *
 * Growth invalidates every pointer previously returned by lb_vector_at().
 * Call lb_vector_init() before use and lb_vector_free() to release memory.
 */

typedef struct lb_vector {
    unsigned char *data;
    size_t length;
    size_t capacity;
    size_t element_size;
} lb_vector;

/* Initialize an empty vector. `element_size` must be greater than zero. */
void lb_vector_init(lb_vector *vector, size_t element_size);

/* Release the buffer and reset all fields to zero. */
void lb_vector_free(lb_vector *vector);

/* Set length to zero while retaining capacity. */
void lb_vector_clear(lb_vector *vector);

/* Number of stored elements. Returns 0 for NULL. */
size_t lb_vector_length(const lb_vector *vector);

/* Pointer to element `index`, or NULL when out of range. Invalidated by growth. */
void *lb_vector_at(lb_vector *vector, size_t index);
const void *lb_vector_at_const(const lb_vector *vector, size_t index);

/* Ensure room for `additional` elements without changing length. */
lb_status lb_vector_reserve(lb_vector *vector, size_t additional, lb_error *error);

/* Copy `element` to the end of the vector. */
lb_status lb_vector_push(lb_vector *vector, const void *element, lb_error *error);

/*
 * Remove the last element. If `out` is non-NULL, the removed element is
 * copied there. An empty vector fails with LB_ERR_NOT_FOUND.
 */
lb_status lb_vector_pop(lb_vector *vector, void *out, lb_error *error);

#endif /* LINUXBOOK_VECTOR_H */
