#include <stdint.h>
#include <string.h>

#include "vector.h"
#include "test_harness.h"

typedef struct sample {
    int id;
    char name[12];
} sample;

int main(void)
{
    lb_test test;
    lb_vector numbers;
    lb_vector records;
    lb_vector broken;
    lb_error error;
    int value;
    int index;
    sample item;
    sample popped;

    lb_test_begin(&test, "vector");
    lb_error_clear(&error);

    lb_vector_init(&numbers, sizeof(int));
    LB_TEST_CHECK(&test, numbers.data == NULL);
    LB_TEST_CHECK(&test, numbers.element_size == sizeof(int));
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 0);
    LB_TEST_CHECK(&test, lb_vector_at(&numbers, 0) == NULL);

    for (index = 0; index < 1000; index++) {
        if (lb_vector_push(&numbers, &index, &error) != LB_OK) {
            break;
        }
    }
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 1000);
    LB_TEST_CHECK(&test, numbers.capacity >= 1000);
    for (index = 0; index < 1000; index++) {
        const int *stored = lb_vector_at_const(&numbers, (size_t)index);
        if (stored == NULL || *stored != index) {
            break;
        }
    }
    LB_TEST_CHECK(&test, index == 1000);
    LB_TEST_CHECK(&test, lb_vector_at(&numbers, 1000) == NULL);
    LB_TEST_CHECK(&test, lb_vector_at_const(&numbers, 1000) == NULL);

    value = *((int *)lb_vector_at(&numbers, 500));
    LB_TEST_CHECK(&test, value == 500);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_vector_reserve(&numbers, SIZE_MAX, &error) == LB_ERR_ALLOC);
    LB_TEST_CHECK(&test, error.code == LB_ERR_ALLOC);
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 1000);
    LB_TEST_CHECK(&test, *((int *)lb_vector_at(&numbers, 0)) == 0);

    LB_TEST_CHECK(&test, lb_vector_pop(&numbers, &value, &error) == LB_OK);
    LB_TEST_CHECK(&test, value == 999);
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 999);

    LB_TEST_CHECK(&test, lb_vector_pop(&numbers, NULL, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 998);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_vector_push(&numbers, NULL, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    lb_vector_clear(&numbers);
    LB_TEST_CHECK(&test, lb_vector_length(&numbers) == 0);
    LB_TEST_CHECK(&test, numbers.capacity >= 1000);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_vector_pop(&numbers, &value, &error) == LB_ERR_NOT_FOUND);
    LB_TEST_CHECK(&test, error.code == LB_ERR_NOT_FOUND);

    lb_vector_free(&numbers);
    LB_TEST_CHECK(&test, numbers.data == NULL);
    LB_TEST_CHECK(&test, numbers.length == 0);
    LB_TEST_CHECK(&test, numbers.capacity == 0);

    /* A vector of structs copies whole elements by value. */
    lb_vector_init(&records, sizeof(sample));
    item.id = 7;
    (void)strcpy(item.name, "alpha");
    LB_TEST_CHECK(&test, lb_vector_push(&records, &item, &error) == LB_OK);
    item.id = 8;
    (void)strcpy(item.name, "beta");
    LB_TEST_CHECK(&test, lb_vector_push(&records, &item, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_vector_length(&records) == 2);
    LB_TEST_CHECK(&test, lb_vector_at(&records, 0) != NULL);
    LB_TEST_CHECK(&test, lb_vector_at(&records, 1) != NULL);
    if (lb_vector_at(&records, 0) != NULL && lb_vector_at(&records, 1) != NULL) {
        const sample *first = lb_vector_at_const(&records, 0);
        const sample *second = lb_vector_at_const(&records, 1);
        LB_TEST_CHECK(&test, first->id == 7 && strcmp(first->name, "alpha") == 0);
        LB_TEST_CHECK(&test, second->id == 8 && strcmp(second->name, "beta") == 0);
    }
    memset(&popped, 0, sizeof(popped));
    LB_TEST_CHECK(&test, lb_vector_pop(&records, &popped, &error) == LB_OK);
    LB_TEST_CHECK(&test, popped.id == 8 && strcmp(popped.name, "beta") == 0);
    lb_vector_free(&records);
    LB_TEST_CHECK(&test, records.data == NULL);
    LB_TEST_CHECK(&test, records.length == 0);
    LB_TEST_CHECK(&test, records.capacity == 0);

    /* A zero-sized element type is rejected rather than dividing by zero. */
    lb_vector_init(&broken, 0);
    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_vector_push(&broken, &value, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_vector_reserve(&broken, 1, &error) == LB_ERR_INVALID_ARGUMENT);
    lb_vector_free(&broken);

    /* Defensive handling of NULL objects. */
    lb_vector_free(NULL);
    lb_vector_clear(NULL);
    LB_TEST_CHECK(&test, lb_vector_length(NULL) == 0);
    LB_TEST_CHECK(&test, lb_vector_at(NULL, 0) == NULL);
    LB_TEST_CHECK(&test, lb_vector_at_const(NULL, 0) == NULL);
    LB_TEST_CHECK(&test, lb_vector_reserve(NULL, 1, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_vector_push(NULL, &value, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_vector_pop(NULL, NULL, &error) == LB_ERR_INVALID_ARGUMENT);

    return lb_test_end(&test);
}
