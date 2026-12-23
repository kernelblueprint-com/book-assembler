#include "metadata.h"

#include <stdlib.h>
#include <string.h>

#include "memory.h"

static int metadata_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n'
        || value == '\f' || value == '\v';
}

static lb_status trimmed_copy(const char *text, size_t length, char **out,
                              lb_error *error)
{
    size_t start = 0;
    size_t end = length;

    *out = NULL;
    while (start < end && metadata_space(text[start])) {
        start++;
    }
    while (end > start && metadata_space(text[end - 1])) {
        end--;
    }
    if (end == start) {
        return LB_OK; /* unset */
    }
    *out = lb_strndup(text + start, end - start, error);
    return (*out != NULL) ? LB_OK : LB_ERR_ALLOC;
}

static lb_status copy_attribute(const lb_node *node, const char *attribute,
                                char **destination, lb_error *error)
{
    const char *value = lb_node_get_attribute(node, attribute);

    *destination = NULL;
    if (value == NULL) {
        return LB_OK;
    }
    return trimmed_copy(value, strlen(value), destination, error);
}

static lb_status parse_prerequisites(lb_metadata *metadata, const char *text,
                                     lb_error *error)
{
    const char *cursor = text;
    lb_status status;

    status = trimmed_copy(text, strlen(text), &metadata->prerequisite_text, error);
    if (status != LB_OK) {
        return status;
    }

    while (*cursor != '\0') {
        const char *start = cursor;
        const char *end;
        char *item;

        while (*cursor != '\0' && *cursor != ',') {
            cursor++;
        }
        end = cursor;
        while (start < end && metadata_space(*start)) {
            start++;
        }
        while (end > start && metadata_space(end[-1])) {
            end--;
        }
        if (end > start) {
            char **items;
            item = lb_strndup(start, (size_t)(end - start), error);
            if (item == NULL) {
                return LB_ERR_ALLOC;
            }
            items = lb_reallocarray(metadata->prerequisites,
                                    metadata->prerequisite_count + 1,
                                    sizeof(*items), error);
            if (items == NULL) {
                free(item);
                return LB_ERR_ALLOC;
            }
            metadata->prerequisites = items;
            metadata->prerequisites[metadata->prerequisite_count++] = item;
        }
        if (*cursor == ',') {
            cursor++;
        }
    }
    return LB_OK;
}

void lb_metadata_init(lb_metadata *metadata)
{
    if (metadata == NULL) {
        return;
    }
    memset(metadata, 0, sizeof(*metadata));
}

void lb_metadata_free(lb_metadata *metadata)
{
    size_t index;

    if (metadata == NULL) {
        return;
    }
    free(metadata->chapter_number);
    free(metadata->category);
    free(metadata->kernel_symbol);
    free(metadata->kernel_file);
    free(metadata->kernel_version);
    free(metadata->complexity);
    free(metadata->prerequisite_text);
    for (index = 0; index < metadata->prerequisite_count; index++) {
        free(metadata->prerequisites[index]);
    }
    free(metadata->prerequisites);
    memset(metadata, 0, sizeof(*metadata));
}

lb_status lb_metadata_extract(lb_metadata *metadata, const lb_node *article,
                              lb_error *error)
{
    const char *prerequisites;
    lb_status status;

    if (metadata == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "metadata destination must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_metadata_free(metadata);
    if (article == NULL) {
        return LB_OK;
    }

    status = copy_attribute(article, "data-chapter", &metadata->chapter_number, error);
    if (status == LB_OK) {
        status = copy_attribute(article, "data-category", &metadata->category, error);
    }
    if (status == LB_OK) {
        status = copy_attribute(article, "data-kernel-symbol", &metadata->kernel_symbol,
                                error);
    }
    if (status == LB_OK) {
        status = copy_attribute(article, "data-kernel-file", &metadata->kernel_file,
                                error);
    }
    if (status == LB_OK) {
        status = copy_attribute(article, "data-kernel-version", &metadata->kernel_version,
                                error);
    }
    if (status == LB_OK) {
        status = copy_attribute(article, "data-complexity", &metadata->complexity, error);
    }
    if (status == LB_OK) {
        prerequisites = lb_node_get_attribute(article, "data-prerequisites");
        if (prerequisites != NULL) {
            status = parse_prerequisites(metadata, prerequisites, error);
        }
    }

    if (status != LB_OK) {
        lb_metadata_free(metadata);
    }
    return status;
}
