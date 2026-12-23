#include "validation.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "document.h"
#include "memory.h"
#include "path.h"
#include "string.h"

void lb_diagnostic_list_init(lb_diagnostic_list *list)
{
    if (list == NULL) {
        return;
    }
    lb_vector_init(&list->items, sizeof(lb_diagnostic));
    list->error_count = 0;
    list->warning_count = 0;
}

void lb_diagnostic_list_free(lb_diagnostic_list *list)
{
    size_t index;

    if (list == NULL) {
        return;
    }
    for (index = 0; index < list->items.length; index++) {
        lb_diagnostic *diagnostic = lb_vector_at(&list->items, index);
        if (diagnostic != NULL) {
            free(diagnostic->source);
            free(diagnostic->message);
        }
    }
    lb_vector_free(&list->items);
    list->error_count = 0;
    list->warning_count = 0;
}

lb_status lb_diagnostic_list_add(lb_diagnostic_list *list,
                                 lb_diagnostic_severity severity,
                                 const char *source, lb_error *error,
                                 const char *format, ...)
{
    va_list arguments;
    va_list measure;
    int needed;
    lb_diagnostic diagnostic;
    lb_status status;

    if (list == NULL || format == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "diagnostic list and format must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    diagnostic.severity = severity;
    diagnostic.source = lb_strdup((source != NULL) ? source : "<book>", error);
    diagnostic.message = NULL;
    if (diagnostic.source == NULL) {
        return LB_ERR_ALLOC;
    }

    va_start(arguments, format);
    va_copy(measure, arguments);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed < 0) {
        va_end(arguments);
        free(diagnostic.source);
        LB_ERROR_SET(error, LB_ERR_INTERNAL, "could not format diagnostic");
        return LB_ERR_INTERNAL;
    }
    diagnostic.message = lb_malloc((size_t)needed + 1, error);
    if (diagnostic.message == NULL) {
        va_end(arguments);
        free(diagnostic.source);
        return LB_ERR_ALLOC;
    }
    (void)vsnprintf(diagnostic.message, (size_t)needed + 1, format, arguments);
    va_end(arguments);

    status = lb_vector_push(&list->items, &diagnostic, error);
    if (status != LB_OK) {
        free(diagnostic.source);
        free(diagnostic.message);
        return status;
    }
    if (severity == LB_DIAGNOSTIC_ERROR) {
        list->error_count++;
    } else {
        list->warning_count++;
    }
    return LB_OK;
}

static lb_status report(lb_diagnostic_list *diagnostics, const char *source,
                        lb_error *error, const char *format, ...)
{
    va_list arguments;
    va_list measure;
    int needed;
    char *message;
    lb_status status;

    va_start(arguments, format);
    va_copy(measure, arguments);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed < 0) {
        va_end(arguments);
        LB_ERROR_SET(error, LB_ERR_INTERNAL, "could not format diagnostic");
        return LB_ERR_INTERNAL;
    }
    message = lb_malloc((size_t)needed + 1, error);
    if (message == NULL) {
        va_end(arguments);
        return LB_ERR_ALLOC;
    }
    (void)vsnprintf(message, (size_t)needed + 1, format, arguments);
    va_end(arguments);

    status = lb_diagnostic_list_add(diagnostics, LB_DIAGNOSTIC_ERROR, source,
                                    error, "%s", message);
    free(message);
    return status;
}

static int valid_slug(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;

    if (text == NULL || text[0] == '\0') {
        return 0;
    }
    for (; *cursor != '\0'; cursor++) {
        if (!((*cursor >= 'a' && *cursor <= 'z')
              || (*cursor >= '0' && *cursor <= '9') || *cursor == '-'
              || *cursor == '_')) {
            return 0;
        }
    }
    return 1;
}

static int complexity_is_valid(const char *text)
{
    if (text == NULL) {
        return 1;
    }
    return text[0] >= '1' && text[0] <= '5' && text[1] == '\0';
}

/* Id strings collected from one document. */
typedef struct id_set {
    lb_vector names; /* char * */
} id_set;

static void id_set_init(id_set *set)
{
    lb_vector_init(&set->names, sizeof(char *));
}

static void id_set_free(id_set *set)
{
    size_t index;

    for (index = 0; index < set->names.length; index++) {
        char **slot = lb_vector_at(&set->names, index);
        if (slot != NULL) {
            free(*slot);
        }
    }
    lb_vector_free(&set->names);
}

static int id_set_contains(const id_set *set, const char *id)
{
    size_t index;

    for (index = 0; index < set->names.length; index++) {
        char *const *slot = lb_vector_at_const(&set->names, index);
        if (slot != NULL && strcmp(*slot, id) == 0) {
            return 1;
        }
    }
    return 0;
}

static lb_status id_set_add(id_set *set, const char *id, int *was_present,
                            lb_error *error)
{
    char *copy;
    lb_status status;

    *was_present = id_set_contains(set, id);
    if (*was_present) {
        return LB_OK;
    }
    copy = lb_strdup(id, error);
    if (copy == NULL) {
        return LB_ERR_ALLOC;
    }
    status = lb_vector_push(&set->names, &copy, error);
    if (status != LB_OK) {
        free(copy);
    }
    return status;
}

static lb_status scan_ids(lb_node *root, id_set *ids, const char *source,
                          lb_diagnostic_list *diagnostics, lb_error *error)
{
    lb_node *node;
    lb_status status;

    for (node = root; node != NULL; node = node->next_sibling) {
        const char *id;
        int duplicate = 0;

        if (node->type == LB_NODE_ELEMENT) {
            id = lb_node_get_attribute(node, "id");
            if (id != NULL && id[0] != '\0') {
                status = id_set_add(ids, id, &duplicate, error);
                if (status != LB_OK) {
                    return status;
                }
                if (duplicate) {
                    status = report(diagnostics, source, error,
                                    "duplicate element id '%s'", id);
                    if (status != LB_OK) {
                        return status;
                    }
                }
            }
        }
        status = scan_ids(node->first_child, ids, source, diagnostics, error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

static lb_status check_fragments(lb_node *root, const id_set *ids,
                                 const char *source,
                                 lb_diagnostic_list *diagnostics,
                                 lb_error *error)
{
    lb_node *node;
    lb_status status;

    for (node = root; node != NULL; node = node->next_sibling) {
        if (node->type == LB_NODE_ELEMENT) {
            const char *id_attr = lb_node_get_attribute(node, "id");
            const char *href = lb_node_get_attribute(node, "href");
            int is_anchor = (id_attr != NULL && id_attr[0] != '\0');

            if (href != NULL && href[0] == '#' && href[1] != '\0'
                && !id_set_contains(ids, href + 1)) {
                status = report(diagnostics, source, error,
                                "link to missing fragment '%s'", href);
                if (status != LB_OK) {
                    return status;
                }
            }
            (void)is_anchor;
        }
        status = check_fragments(node->first_child, ids, source, diagnostics,
                                 error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

static lb_status validate_document_ids(const lb_html_document *document,
                                       const char *source,
                                       lb_diagnostic_list *diagnostics,
                                       lb_error *error)
{
    id_set ids;
    lb_status status;

    if (document == NULL || document->root == NULL) {
        return LB_OK;
    }
    id_set_init(&ids);
    status = scan_ids(document->root->first_child, &ids, source, diagnostics,
                      error);
    if (status == LB_OK) {
        status = check_fragments(document->root->first_child, &ids, source,
                                 diagnostics, error);
    }
    id_set_free(&ids);
    return status;
}

lb_status lb_book_validate(const lb_chapter_list *list,
                           lb_diagnostic_list *diagnostics, lb_error *error)
{
    size_t index;
    lb_status status = LB_OK;

    if (list == NULL || diagnostics == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "chapter list and diagnostic list must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_diagnostic_list_free(diagnostics);
    lb_diagnostic_list_init(diagnostics);

    if (list->chapters.length == 0) {
        return report(diagnostics, "<book>", error, "the book has no chapters");
    }

    for (index = 0; index < list->chapters.length && status == LB_OK; index++) {
        const lb_chapter *chapter =
            lb_vector_at_const(&list->chapters, index);
        const char *source = (chapter->filename != NULL)
                                 ? chapter->filename
                                 : "<chapter>";
        size_t other;

        if (chapter->article == NULL) {
            status = report(diagnostics, source, error,
                            "missing <article class=\"chapter\"> element");
            continue;
        }
        if (chapter->id == NULL || chapter->id[0] == '\0') {
            status = report(diagnostics, source, error,
                            "chapter <article> is missing an id attribute");
        } else if (!valid_slug(chapter->id)) {
            status = report(diagnostics, source, error,
                            "chapter id '%s' must use lowercase letters, digits, '-' or '_'",
                            chapter->id);
        }
        if (status != LB_OK) {
            continue;
        }
        if (chapter->title == NULL || chapter->title[0] == '\0') {
            status = report(diagnostics, source, error,
                            "chapter has no <h1> title");
        }
        if (chapter->metadata.chapter_number == NULL) {
            status = report(diagnostics, source, error,
                            "missing data-chapter attribute");
        }
        if (chapter->metadata.category == NULL) {
            status = report(diagnostics, source, error,
                            "missing data-category attribute");
        }
        if (!complexity_is_valid(chapter->metadata.complexity)) {
            status = report(diagnostics, source, error,
                            "data-complexity must be an integer from 1 through 5, got '%s'",
                            chapter->metadata.complexity);
        }

        if (chapter->id != NULL) {
            for (other = 0; other < index; other++) {
                const lb_chapter *previous =
                    lb_vector_at_const(&list->chapters, other);
                if (previous->id != NULL
                    && strcmp(previous->id, chapter->id) == 0) {
                    status = report(diagnostics, source, error,
                                    "duplicate chapter id '%s' (also in %s)",
                                    chapter->id,
                                    (previous->filename != NULL)
                                        ? previous->filename
                                        : "<chapter>");
                    break;
                }
            }
        }

        for (other = 0;
             status == LB_OK && other < chapter->metadata.prerequisite_count;
             other++) {
            const char *prerequisite = chapter->metadata.prerequisites[other];
            if (chapter->id != NULL && strcmp(prerequisite, chapter->id) == 0) {
                status = report(diagnostics, source, error,
                                "chapter lists itself as a prerequisite");
            } else if (lb_chapter_list_find(list, prerequisite) == NULL) {
                status = report(diagnostics, source, error,
                                "prerequisite '%s' does not name a chapter",
                                prerequisite);
            }
        }

        if (status == LB_OK) {
            status = validate_document_ids(chapter->document, source,
                                           diagnostics, error);
        }
    }

    if (status == LB_OK && list->index_document != NULL) {
        const char *label = (list->index_path != NULL) ? list->index_path
                                                       : "index.html";
        status = validate_document_ids(list->index_document, label,
                                       diagnostics, error);
    }
    return status;
}
