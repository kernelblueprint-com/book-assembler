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

static lb_status warn(lb_diagnostic_list *diagnostics, const char *source,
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
    status = lb_diagnostic_list_add(diagnostics, LB_DIAGNOSTIC_WARNING, source,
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

typedef struct link_list {
    lb_vector hrefs; /* char * */
} link_list;

static void link_list_init(link_list *list)
{
    lb_vector_init(&list->hrefs, sizeof(char *));
}

static void link_list_free(link_list *list)
{
    size_t index;
    for (index = 0; index < list->hrefs.length; index++) {
        char **slot = lb_vector_at(&list->hrefs, index);
        if (slot != NULL) {
            free(*slot);
        }
    }
    lb_vector_free(&list->hrefs);
}

static int ascii_starts_with_ci(const char *text, const char *prefix)
{
    while (*prefix != '\0') {
        char left = *text;
        char right = *prefix;
        if (left >= 'A' && left <= 'Z') {
            left = (char)(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z') {
            right = (char)(right - 'A' + 'a');
        }
        if (left != right || left == '\0') {
            return 0;
        }
        text++;
        prefix++;
    }
    return 1;
}

static int name_is_ci(const char *name, const char *expected)
{
    return name != NULL && ascii_starts_with_ci(name, expected)
        && name[strlen(expected)] == '\0';
}

static const char *trimmed_url(const char *value)
{
    while (*value == ' ' || *value == '\t' || *value == '\n'
           || *value == '\r') {
        value++;
    }
    return value;
}

static int unsafe_url(const char *value)
{
    const char *url = trimmed_url(value);
    return ascii_starts_with_ci(url, "javascript:")
        || ascii_starts_with_ci(url, "vbscript:")
        || ascii_starts_with_ci(url, "data:text/html");
}

/*
 * One iterative pre-order walk collecting element ids and hrefs and warning
 * about publish-time hazards. Iterative because deeply nested input must not
 * exhaust the C stack.
 */
static lb_status collect_document(lb_node *root, id_set *ids, link_list *links,
                                  const char *source,
                                  lb_diagnostic_list *diagnostics,
                                  lb_error *error)
{
    lb_vector stack;
    lb_status status = LB_OK;
    int previous_heading = 0;
    int h1_count = 0;

    lb_vector_init(&stack, sizeof(lb_node *));
    if (root != NULL) {
        status = lb_vector_push(&stack, &root, error);
    }
    while (status == LB_OK && stack.length > 0) {
        lb_node *node = NULL;
        lb_node *child;
        lb_vector children;
        size_t index;

        (void)lb_vector_pop(&stack, &node, NULL);
        if (node->type == LB_NODE_ELEMENT) {
            const char *id = lb_node_get_attribute(node, "id");
            const char *href = lb_node_get_attribute(node, "href");
            size_t attribute;

            if (id != NULL && id[0] != '\0') {
                int duplicate = 0;
                status = id_set_add(ids, id, &duplicate, error);
                if (status == LB_OK && duplicate) {
                    status = report(diagnostics, source, error,
                                    "duplicate element id '%s'", id);
                }
                if (status != LB_OK) {
                    break;
                }
            }
            if (href != NULL && href[0] != '\0') {
                char *copy = lb_strdup(href, error);
                if (copy == NULL
                    || lb_vector_push(&links->hrefs, &copy, error) != LB_OK) {
                    free(copy);
                    status = LB_ERR_ALLOC;
                    break;
                }
            }
            for (attribute = 0; attribute < node->attribute_count;
                 attribute++) {
                const char *name = node->attributes[attribute].name;
                const char *value = node->attributes[attribute].value;
                if (name != NULL && strlen(name) > 2
                    && ascii_starts_with_ci(name, "on")) {
                    status = warn(diagnostics, source, error,
                                  "inline event handler '%s' will be "
                                  "published as authored", name);
                } else if (value != NULL
                           && (name_is_ci(name, "href")
                               || name_is_ci(name, "src")
                               || name_is_ci(name, "action")
                               || name_is_ci(name, "formaction"))
                           && unsafe_url(value)) {
                    status = warn(diagnostics, source, error,
                                  "unsafe URL in %s attribute: '%s'",
                                  name, value);
                }
                if (status != LB_OK) {
                    break;
                }
            }
            if (status != LB_OK) {
                break;
            }
            if (name_is_ci(node->name, "script")) {
                status = warn(diagnostics, source, error,
                              "<script> element will be published as authored");
            } else if (name_is_ci(node->name, "iframe")
                       || name_is_ci(node->name, "object")
                       || name_is_ci(node->name, "embed")) {
                status = warn(diagnostics, source, error,
                              "<%s> embed will be published as authored",
                              node->name);
            } else if (name_is_ci(node->name, "img")) {
                const char *alt = lb_node_get_attribute(node, "alt");
                if (alt == NULL || alt[0] == '\0') {
                    status = warn(diagnostics, source, error,
                                  "<img> without alt text");
                }
            }
            if (status != LB_OK) {
                break;
            }
            if (node->name != NULL && (node->name[0] == 'h' || node->name[0] == 'H')
                && node->name[1] >= '1' && node->name[1] <= '6'
                && node->name[2] == '\0') {
                int level = node->name[1] - '0';
                if (level == 1) {
                    h1_count++;
                    if (h1_count > 1) {
                        status = warn(diagnostics, source, error,
                                      "more than one <h1> in one document");
                    }
                }
                if (status == LB_OK && previous_heading > 0
                    && level > previous_heading + 1) {
                    status = warn(diagnostics, source, error,
                                  "heading level jumps from h%d to h%d",
                                  previous_heading, level);
                }
                previous_heading = level;
                if (status != LB_OK) {
                    break;
                }
            }
        }
        lb_vector_init(&children, sizeof(lb_node *));
        for (child = node->first_child; child != NULL;
             child = child->next_sibling) {
            if (lb_vector_push(&children, &child, error) != LB_OK) {
                status = LB_ERR_ALLOC;
                break;
            }
        }
        for (index = children.length; status == LB_OK && index > 0; index--) {
            lb_node **slot = lb_vector_at(&children, index - 1);
            if (slot != NULL) {
                status = lb_vector_push(&stack, slot, error);
            }
        }
        lb_vector_free(&children);
    }
    lb_vector_free(&stack);
    return status;
}

static int has_scheme(const char *href)
{
    const char *cursor;
    for (cursor = href; *cursor != '\0'; cursor++) {
        if (*cursor == ':') {
            return cursor != href;
        }
        if (!((*cursor >= 'a' && *cursor <= 'z')
              || (*cursor >= 'A' && *cursor <= 'Z')
              || (*cursor >= '0' && *cursor <= '9') || *cursor == '+'
              || *cursor == '-' || *cursor == '.')) {
            return 0;
        }
    }
    return 0;
}

/*
 * Check collected hrefs: same-document fragments, cross-chapter links of the
 * forms "other.html", "chapters/other.html", "../chapters/other.html"
 * (optionally with #fragment), and generated pages (index/toc). External and
 * scheme URLs are left alone; unknown relative .html targets warn.
 */
static lb_status check_links(const lb_chapter_list *list,
                             const id_set *all_ids, size_t chapter_count,
                             const id_set *own_ids, const link_list *links,
                             const char *source,
                             lb_diagnostic_list *diagnostics, lb_error *error)
{
    size_t index;

    for (index = 0; index < links->hrefs.length; index++) {
        char *const *slot = lb_vector_at_const(&links->hrefs, index);
        const char *href = trimmed_url(*slot);
        const char *fragment;
        char page[256];
        size_t page_length;
        const char *base;
        lb_status status;

        if (href[0] == '#') {
            if (href[1] != '\0' && !id_set_contains(own_ids, href + 1)) {
                status = report(diagnostics, source, error,
                                "link to missing fragment '%s'", href);
                if (status != LB_OK) {
                    return status;
                }
            }
            continue;
        }
        if (has_scheme(href) || (href[0] == '/' && href[1] == '/')) {
            continue;
        }
        fragment = strchr(href, '#');
        page_length = (fragment != NULL) ? (size_t)(fragment - href)
                                         : strlen(href);
        if (page_length == 0 || page_length >= sizeof(page)) {
            continue;
        }
        memcpy(page, href, page_length);
        page[page_length] = '\0';
        if (page_length <= 5 || strcmp(page + page_length - 5, ".html") != 0) {
            continue;
        }
        base = strrchr(page, '/');
        base = (base != NULL) ? base + 1 : page;
        if (strcmp(base, "index.html") == 0 || strcmp(base, "toc.html") == 0) {
            continue;
        }
        {
            char target[256];
            size_t target_length = strlen(base) - 5;
            size_t chapter_index;
            int found = 0;

            memcpy(target, base, target_length);
            target[target_length] = '\0';
            for (chapter_index = 0; chapter_index < list->chapters.length;
                 chapter_index++) {
                const lb_chapter *chapter =
                    lb_chapter_list_at(list, chapter_index);
                if ((chapter->id != NULL && strcmp(chapter->id, target) == 0)
                    || (chapter->filename != NULL
                        && strcmp(chapter->filename, base) == 0)) {
                    found = 1;
                    if (fragment != NULL && fragment[1] != '\0'
                        && chapter_index < chapter_count
                        && !id_set_contains(&all_ids[chapter_index],
                                            fragment + 1)) {
                        status = report(diagnostics, source, error,
                                        "link '%s' points at missing "
                                        "fragment in chapter '%s'",
                                        href, target);
                        if (status != LB_OK) {
                            return status;
                        }
                    }
                    break;
                }
            }
            if (!found) {
                status = warn(diagnostics, source, error,
                              "link '%s' does not name a chapter or "
                              "generated page", href);
                if (status != LB_OK) {
                    return status;
                }
            }
        }
    }
    return LB_OK;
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

    /* Pre-collect every chapter's element ids so cross-chapter fragment
     * links can be checked in the main pass. */
    {
        id_set *all_ids = lb_calloc(list->chapters.length, sizeof(id_set),
                                     error);
        link_list *all_links = lb_calloc(list->chapters.length,
                                         sizeof(link_list), error);
        size_t collect_index;

        if (all_ids == NULL || all_links == NULL) {
            free(all_ids);
            free(all_links);
            return LB_ERR_ALLOC;
        }
        for (collect_index = 0; collect_index < list->chapters.length;
             collect_index++) {
            const lb_chapter *chapter =
                lb_chapter_list_at(list, collect_index);
            const char *source = (chapter->filename != NULL)
                                     ? chapter->filename
                                     : "<chapter>";
            id_set_init(&all_ids[collect_index]);
            link_list_init(&all_links[collect_index]);
            if (status == LB_OK && chapter->document != NULL
                && chapter->document->root != NULL) {
                status = collect_document(chapter->document->root,
                                          &all_ids[collect_index],
                                          &all_links[collect_index], source,
                                          diagnostics, error);
            }
        }
        if (status == LB_OK) {
            for (collect_index = 0; collect_index < list->chapters.length;
                 collect_index++) {
                const lb_chapter *chapter =
                    lb_chapter_list_at(list, collect_index);
                const char *source = (chapter->filename != NULL)
                                         ? chapter->filename
                                         : "<chapter>";
                status = check_links(list, all_ids, list->chapters.length,
                                     &all_ids[collect_index],
                                     &all_links[collect_index], source,
                                     diagnostics, error);
                if (status != LB_OK) {
                    break;
                }
            }
        }
        for (collect_index = 0; collect_index < list->chapters.length;
             collect_index++) {
            id_set_free(&all_ids[collect_index]);
            link_list_free(&all_links[collect_index]);
        }
        free(all_ids);
        free(all_links);
        if (status != LB_OK) {
            return status;
        }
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

        if (status == LB_OK && chapter->description == NULL) {
            status = warn(diagnostics, source, error,
                          "no chapter-description; the TOC entry will have "
                          "no summary");
        }
        if (status == LB_OK && chapter->title != NULL) {
            for (other = 0; other < index; other++) {
                const lb_chapter *previous =
                    lb_vector_at_const(&list->chapters, other);
                if (previous->title != NULL
                    && strcmp(previous->title, chapter->title) == 0) {
                    status = warn(diagnostics, source, error,
                                  "duplicate chapter title '%s' (also in %s)",
                                  chapter->title,
                                  (previous->filename != NULL)
                                      ? previous->filename
                                      : "<chapter>");
                    break;
                }
            }
        }
    }

    if (status == LB_OK && list->index_document != NULL
        && list->index_document->root != NULL) {
        const char *label = (list->index_path != NULL) ? list->index_path
                                                       : "index.html";
        id_set ids;
        link_list links;
        id_set_init(&ids);
        link_list_init(&links);
        status = collect_document(list->index_document->root, &ids, &links,
                                  label, diagnostics, error);
        if (status == LB_OK) {
            /* Cross-chapter targets from the landing page resolve against
             * chapter ids; fragment targets inside chapters are checked by
             * the chapter pass, so only same-document fragments matter here
             * and check_links handles both with an empty chapter id table
             * guarded by chapter_count. */
            status = check_links(list, NULL, 0, &ids, &links, label,
                                 diagnostics, error);
        }
        id_set_free(&ids);
        link_list_free(&links);
    }

    /* Prerequisite cycles make a reading order impossible. Kahn's
     * algorithm over chapters whose prerequisites all exist. */
    if (status == LB_OK && list->chapters.length > 0) {
        size_t count = list->chapters.length;
        size_t *indegree = lb_calloc(count, sizeof(size_t), error);
        unsigned char *done = lb_calloc(count, 1, error);
        size_t progressed = 1;
        size_t remaining = count;

        if (indegree == NULL || done == NULL) {
            free(indegree);
            free(done);
            return LB_ERR_ALLOC;
        }
        for (index = 0; index < count; index++) {
            const lb_chapter *chapter = lb_chapter_list_at(list, index);
            size_t prerequisite;
            for (prerequisite = 0;
                 prerequisite < chapter->metadata.prerequisite_count;
                 prerequisite++) {
                if (lb_chapter_list_find(
                        list, chapter->metadata.prerequisites[prerequisite])
                    != NULL) {
                    indegree[index]++;
                }
            }
        }
        while (progressed && remaining > 0) {
            progressed = 0;
            for (index = 0; index < count; index++) {
                size_t other;
                if (done[index] || indegree[index] > 0) {
                    continue;
                }
                done[index] = 1;
                remaining--;
                progressed = 1;
                for (other = 0; other < count; other++) {
                    const lb_chapter *chapter =
                        lb_chapter_list_at(list, other);
                    const lb_chapter *finished =
                        lb_chapter_list_at(list, index);
                    size_t prerequisite;
                    if (done[other] || finished->id == NULL) {
                        continue;
                    }
                    for (prerequisite = 0;
                         prerequisite < chapter->metadata.prerequisite_count;
                         prerequisite++) {
                        if (strcmp(chapter->metadata
                                       .prerequisites[prerequisite],
                                   finished->id)
                            == 0) {
                            indegree[other]--;
                        }
                    }
                }
            }
        }
        if (remaining > 0) {
            for (index = 0; index < count; index++) {
                if (!done[index]) {
                    const lb_chapter *chapter =
                        lb_chapter_list_at(list, index);
                    status = report(diagnostics,
                                    (chapter->filename != NULL)
                                        ? chapter->filename
                                        : "<chapter>",
                                    error,
                                    "prerequisite cycle involving chapter "
                                    "'%s'",
                                    (chapter->id != NULL) ? chapter->id
                                                          : "?");
                    break;
                }
            }
        }
        free(indegree);
        free(done);
    }
    return status;
}
