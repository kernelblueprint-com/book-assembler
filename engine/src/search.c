#define _POSIX_C_SOURCE 200809L

#include "search.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "document.h"
#include "file.h"
#include "html_parser.h"
#include "memory.h"
#include "string.h"

static char ascii_lower(char value)
{
    if (value >= 'A' && value <= 'Z') {
        return (char)(value - 'A' + 'a');
    }
    return value;
}

static int is_word_char(char value)
{
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z')
        || (value >= '0' && value <= '9');
}

void lb_search_index_init(lb_search_index *index)
{
    if (index == NULL) {
        return;
    }
    lb_vector_init(&index->chapters, sizeof(lb_search_chapter));
    lb_vector_init(&index->postings, sizeof(lb_search_posting));
}

void lb_search_index_free(lb_search_index *index)
{
    size_t i;

    if (index == NULL) {
        return;
    }
    for (i = 0; i < index->chapters.length; i++) {
        lb_search_chapter *chapter = lb_vector_at(&index->chapters, i);
        if (chapter != NULL) {
            free(chapter->id);
            free(chapter->title);
            free(chapter->url);
        }
    }
    for (i = 0; i < index->postings.length; i++) {
        lb_search_posting *posting = lb_vector_at(&index->postings, i);
        if (posting != NULL) {
            free(posting->term);
            free(posting->chapter_id);
        }
    }
    lb_vector_free(&index->chapters);
    lb_vector_free(&index->postings);
}

static lb_status add_posting(lb_search_index *index, const char *term,
                             const char *chapter_id, lb_error *error)
{
    size_t i;
    lb_search_posting posting;

    for (i = 0; i < index->postings.length; i++) {
        lb_search_posting *existing = lb_vector_at(&index->postings, i);
        if (strcmp(existing->term, term) == 0
            && strcmp(existing->chapter_id, chapter_id) == 0) {
            if (existing->count < SIZE_MAX) {
                existing->count++;
            }
            return LB_OK;
        }
    }
    posting.term = lb_strdup(term, error);
    posting.chapter_id = lb_strdup(chapter_id, error);
    posting.count = 1;
    if (posting.term == NULL || posting.chapter_id == NULL) {
        free(posting.term);
        free(posting.chapter_id);
        return LB_ERR_ALLOC;
    }
    if (lb_vector_push(&index->postings, &posting, error) != LB_OK) {
        free(posting.term);
        free(posting.chapter_id);
        return LB_ERR_ALLOC;
    }
    return LB_OK;
}

static lb_status index_text(lb_search_index *index, const char *chapter_id,
                            const char *text, lb_error *error)
{
    const char *cursor = text;

    while (*cursor != '\0') {
        lb_string word;
        const char *start;
        lb_status status = LB_OK;

        while (*cursor != '\0' && !is_word_char(*cursor)) {
            cursor++;
        }
        start = cursor;
        while (*cursor != '\0' && is_word_char(*cursor)) {
            cursor++;
        }
        if ((size_t)(cursor - start) < 2) {
            continue;
        }
        lb_string_init(&word);
        while (start < cursor) {
            status = lb_string_append_char(&word, ascii_lower(*start), error);
            if (status != LB_OK) {
                break;
            }
            start++;
        }
        if (status == LB_OK) {
            status = add_posting(index, lb_string_cstr(&word), chapter_id, error);
        }
        lb_string_free(&word);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

static int index_skip_element(const lb_node *node)
{
    const char *name = node->name;

    if (node->type != LB_NODE_ELEMENT || name == NULL) {
        return 0;
    }
    return strcmp(name, "script") == 0 || strcmp(name, "style") == 0
        || strcmp(name, "template") == 0;
}

/*
 * Tokenize each text node separately. The public text-content helper
 * deliberately does not synthesize whitespace between elements, so indexing
 * the concatenated string would merge words such as </h1><p> boundaries.
 */
static lb_status index_node_text(lb_search_index *index, const char *chapter_id,
                                 const lb_node *node, lb_error *error)
{
    lb_vector stack;
    lb_status status = LB_OK;

    if (node == NULL) {
        return LB_OK;
    }
    lb_vector_init(&stack, sizeof(const lb_node *));
    status = lb_vector_push(&stack, &node, error);
    while (status == LB_OK && stack.length > 0) {
        const lb_node *current = NULL;
        const lb_node *child;
        lb_vector children;
        size_t child_index;

        (void)lb_vector_pop(&stack, &current, NULL);
        if (current->type == LB_NODE_TEXT) {
            status = index_text(index, chapter_id,
                                (current->text != NULL) ? current->text : "",
                                error);
            continue;
        }
        if (current->type == LB_NODE_COMMENT || index_skip_element(current)) {
            continue;
        }
        lb_vector_init(&children, sizeof(const lb_node *));
        for (child = current->first_child; child != NULL;
             child = child->next_sibling) {
            if (lb_vector_push(&children, &child, error) != LB_OK) {
                status = LB_ERR_ALLOC;
                break;
            }
        }
        for (child_index = children.length; status == LB_OK && child_index > 0; child_index--) {
            const lb_node **slot = lb_vector_at(&children, child_index - 1);
            if (slot != NULL) {
                status = lb_vector_push(&stack, slot, error);
            }
        }
        lb_vector_free(&children);
    }
    lb_vector_free(&stack);
    return status;
}

static int compare_postings(const void *left, const void *right)
{
    const lb_search_posting *a = left;
    const lb_search_posting *b = right;
    int order = strcmp(a->term, b->term);

    if (order != 0) {
        return order;
    }
    return strcmp(a->chapter_id, b->chapter_id);
}

lb_status lb_search_index_build(const lb_chapter_list *list,
                                lb_search_index *index, lb_error *error)
{
    size_t i;
    lb_status status = LB_OK;

    if (index == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index build requires a chapter list and index");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_search_index_free(index);
    lb_search_index_init(index);
    if (list == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index build requires a chapter list and index");
        return LB_ERR_INVALID_ARGUMENT;
    }

    for (i = 0; i < list->chapters.length && status == LB_OK; i++) {
        const lb_chapter *chapter = lb_chapter_list_at(list, i);
        lb_search_chapter entry;
        lb_string url;

        entry.id = lb_strdup((chapter->id != NULL) ? chapter->id : "", error);
        entry.title = lb_strdup((chapter->title != NULL) ? chapter->title : "",
                                error);
        lb_string_init(&url);
        status = lb_string_append(&url, "chapters/", error);
        if (status == LB_OK) {
            status = lb_string_append(&url, (chapter->id != NULL) ? chapter->id
                                                                  : "chapter",
                                      error);
        }
        if (status == LB_OK) {
            status = lb_string_append(&url, ".html", error);
        }
        entry.url = (status == LB_OK) ? lb_strdup(lb_string_cstr(&url), error)
                                      : NULL;
        if (status == LB_OK && entry.url == NULL) {
            status = LB_ERR_ALLOC;
        }
        lb_string_free(&url);
        if (entry.id == NULL || entry.title == NULL || entry.url == NULL) {
            free(entry.id);
            free(entry.title);
            free(entry.url);
            if (status == LB_OK) {
                status = LB_ERR_ALLOC;
            }
            break;
        }
        status = lb_vector_push(&index->chapters, &entry, error);
        if (status != LB_OK) {
            free(entry.id);
            free(entry.title);
            free(entry.url);
            break;
        }

        if (chapter->article != NULL) {
            status = index_node_text(index, entry.id, chapter->article, error);
        }
    }
    if (status == LB_OK && index->postings.length > 1) {
        qsort(index->postings.data, index->postings.length,
              index->postings.element_size, compare_postings);
    }
    if (status != LB_OK) {
        lb_search_index_free(index);
        lb_search_index_init(index);
    }
    return status;
}

static lb_status append_field(lb_string *out, const char *value,
                              lb_error *error)
{
    const char *cursor;

    for (cursor = (value != NULL) ? value : ""; *cursor != '\0'; cursor++) {
        char byte = (*cursor == '\t' || *cursor == '\n' || *cursor == '\r')
                        ? ' '
                        : *cursor;
        lb_status status = lb_string_append_char(out, byte, error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

lb_status lb_search_index_write(const lb_search_index *index, const char *path,
                                lb_error *error)
{
    lb_string out;
    size_t i;
    lb_status status = LB_OK;

    if (index == NULL || path == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index and path must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_string_init(&out);
    status = lb_string_append(&out, "# linuxbook-search-index 1\n", error);
    for (i = 0; status == LB_OK && i < index->chapters.length; i++) {
        const lb_search_chapter *chapter =
            lb_vector_at_const(&index->chapters, i);
        status = lb_string_append(&out, "C\t", error);
        if (status == LB_OK) {
            status = append_field(&out, chapter->id, error);
        }
        if (status == LB_OK) {
            status = lb_string_append_char(&out, '\t', error);
        }
        if (status == LB_OK) {
            status = append_field(&out, chapter->title, error);
        }
        if (status == LB_OK) {
            status = lb_string_append_char(&out, '\t', error);
        }
        if (status == LB_OK) {
            status = append_field(&out, chapter->url, error);
        }
        if (status == LB_OK) {
            status = lb_string_append_char(&out, '\n', error);
        }
    }
    for (i = 0; status == LB_OK && i < index->postings.length; i++) {
        const lb_search_posting *posting =
            lb_vector_at_const(&index->postings, i);
        status = lb_string_append(&out, "T\t", error);
        if (status == LB_OK) {
            status = append_field(&out, posting->term, error);
        }
        if (status == LB_OK) {
            status = lb_string_append_char(&out, '\t', error);
        }
        if (status == LB_OK) {
            status = append_field(&out, posting->chapter_id, error);
        }
        if (status == LB_OK) {
            status = lb_string_append_format(&out, error, "\t%zu\n",
                                             posting->count);
        }
    }
    if (status == LB_OK) {
        status = lb_file_write_all(path, lb_string_cstr(&out),
                                   lb_string_length(&out), error);
    }
    lb_string_free(&out);
    return status;
}

lb_status lb_search_index_read(const char *path, lb_search_index *index,
                               lb_error *error)
{
    char *data = NULL;
    size_t length = 0;
    size_t offset = 0;
    unsigned long line_number = 0;
    lb_status status = LB_OK;

    if (path == NULL || index == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index path and destination must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_search_index_free(index);
    lb_search_index_init(index);

    status = lb_file_read_all(path, &data, &length, error);
    if (status != LB_OK) {
        /* Preserve the friendly not-found diagnostic for the common case. */
        struct stat info;
        if (stat(path, &info) != 0) {
            LB_ERROR_SET(error, LB_ERR_NOT_FOUND,
                         "no search index at '%s' (run 'linuxbook index' or "
                         "'linuxbook build' first)", path);
            return LB_ERR_NOT_FOUND;
        }
        return status;
    }
    if (memchr(data, '\0', length) != NULL) {
        LB_ERROR_SET(error, LB_ERR_PARSE,
                     "search index '%s' contains a NUL byte", path);
        free(data);
        return LB_ERR_PARSE;
    }

    while (status == LB_OK && offset <= length) {
        size_t line_start = offset;
        size_t line_length;
        char *line;
        char *fields[5];
        int count = 0;
        char *cursor;

        while (offset < length && data[offset] != '\n') {
            offset++;
        }
        line_length = offset - line_start;
        if (offset < length) {
            offset++; /* consume newline */
        } else if (line_length == 0) {
            break;
        }
        line_number++;
        if (line_length > 0 && data[line_start + line_length - 1] == '\r') {
            line_length--;
        }
        if (line_length > 1024 * 1024) {
            LB_ERROR_SET(error, LB_ERR_PARSE,
                         "search index '%s':%lu: line too long", path,
                         line_number);
            status = LB_ERR_PARSE;
            break;
        }
        line = lb_strndup(data + line_start, line_length, error);
        if (line == NULL) {
            status = LB_ERR_ALLOC;
            break;
        }
        if (line_number == 1) {
            if (strcmp(line, "# linuxbook-search-index 1") != 0) {
                LB_ERROR_SET(error, LB_ERR_PARSE,
                             "'%s' is not a linuxbook search index", path);
                status = LB_ERR_PARSE;
            }
            free(line);
            continue;
        }
        if (line[0] == '\0') {
            free(line);
            continue;
        }
        cursor = line;
        while (count < 5) {
            fields[count++] = cursor;
            cursor = strchr(cursor, '\t');
            if (cursor == NULL) {
                break;
            }
            *cursor++ = '\0';
        }
        if (count == 4 && strcmp(fields[0], "C") == 0 && fields[1][0] != '\0') {
            lb_search_chapter chapter;
            size_t existing;
            int duplicate = 0;

            for (existing = 0; existing < index->chapters.length; existing++) {
                const lb_search_chapter *seen =
                    lb_vector_at_const(&index->chapters, existing);
                if (strcmp(seen->id, fields[1]) == 0) {
                    duplicate = 1;
                    break;
                }
            }
            if (duplicate) {
                LB_ERROR_SET(error, LB_ERR_PARSE,
                             "search index '%s':%lu: duplicate chapter '%s'",
                             path, line_number, fields[1]);
                status = LB_ERR_PARSE;
                free(line);
                break;
            }
            chapter.id = lb_strdup(fields[1], error);
            chapter.title = lb_strdup(fields[2], error);
            chapter.url = lb_strdup(fields[3], error);
            if (chapter.id == NULL || chapter.title == NULL
                || chapter.url == NULL
                || lb_vector_push(&index->chapters, &chapter, error) != LB_OK) {
                free(chapter.id);
                free(chapter.title);
                free(chapter.url);
                status = LB_ERR_ALLOC;
            }
        } else if (count == 4 && strcmp(fields[0], "T") == 0
                   && fields[1][0] != '\0' && fields[2][0] != '\0') {
            lb_search_posting posting;
            const char *digits = fields[3];
            unsigned long long value = 0;
            int valid = digits[0] != '\0';

            for (; valid && *digits != '\0'; digits++) {
                if (*digits < '0' || *digits > '9') {
                    valid = 0;
                    break;
                }
                if (value > (18446744073709551615ULL - 9ULL) / 10ULL) {
                    valid = 0;
                    break;
                }
                value = value * 10ULL + (unsigned long long)(*digits - '0');
            }
            if (!valid || value == 0 || value > (unsigned long long)SIZE_MAX) {
                LB_ERROR_SET(error, LB_ERR_PARSE,
                             "search index '%s':%lu: malformed posting count",
                             path, line_number);
                status = LB_ERR_PARSE;
                free(line);
                break;
            }
            posting.term = lb_strdup(fields[1], error);
            posting.chapter_id = lb_strdup(fields[2], error);
            posting.count = (size_t)value;
            if (posting.term == NULL || posting.chapter_id == NULL
                || lb_vector_push(&index->postings, &posting, error) != LB_OK) {
                free(posting.term);
                free(posting.chapter_id);
                status = LB_ERR_ALLOC;
            }
        } else {
            LB_ERROR_SET(error, LB_ERR_PARSE,
                         "search index '%s':%lu: malformed record", path,
                         line_number);
            status = LB_ERR_PARSE;
        }
        free(line);
        if (offset >= length && line_length == 0) {
            break;
        }
    }
    if (status == LB_OK && line_number == 0) {
        LB_ERROR_SET(error, LB_ERR_PARSE,
                     "'%s' is not a linuxbook search index", path);
        status = LB_ERR_PARSE;
    }
    free(data);
    if (status != LB_OK) {
        lb_search_index_free(index);
        lb_search_index_init(index);
    }
    return status;
}

lb_status lb_search_query(const lb_search_index *index, const char *query,
                          FILE *stream, lb_error *error)
{
    lb_vector terms;    /* char * lower-cased query terms */
    lb_vector scores;   /* size_t per chapter */
    const char *cursor;
    size_t i;
    size_t matched = 0;
    lb_status status = LB_OK;

    if (index == NULL || query == NULL || stream == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search requires an index, query, and output stream");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (query[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT, "search query must not be empty");
        return LB_ERR_INVALID_ARGUMENT;
    }

    lb_vector_init(&terms, sizeof(char *));
    lb_vector_init(&scores, sizeof(size_t));
    for (i = 0; i < index->chapters.length; i++) {
        size_t zero = 0;
        status = lb_vector_push(&scores, &zero, error);
        if (status != LB_OK) {
            break;
        }
    }

    cursor = query;
    while (status == LB_OK && *cursor != '\0') {
        lb_string term;
        const char *start;

        while (*cursor != '\0' && !is_word_char(*cursor)) {
            cursor++;
        }
        start = cursor;
        while (*cursor != '\0' && is_word_char(*cursor)) {
            cursor++;
        }
        if (cursor == start) {
            continue;
        }
        lb_string_init(&term);
        while (start < cursor) {
            status = lb_string_append_char(&term, ascii_lower(*start), error);
            if (status != LB_OK) {
                break;
            }
            start++;
        }
        if (status == LB_OK) {
            size_t existing;
            int duplicate = 0;
            for (existing = 0; existing < terms.length; existing++) {
                char *const *seen = lb_vector_at_const(&terms, existing);
                if (strcmp(*seen, lb_string_cstr(&term)) == 0) {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate) {
                char *copy = lb_strdup(lb_string_cstr(&term), error);
                if (copy == NULL) {
                    status = LB_ERR_ALLOC;
                } else if (lb_vector_push(&terms, &copy, error) != LB_OK) {
                    free(copy);
                    status = LB_ERR_ALLOC;
                }
            }
        }
        lb_string_free(&term);
    }

    if (status == LB_OK && terms.length == 0) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search query must contain a word of letters or digits");
        status = LB_ERR_INVALID_ARGUMENT;
    }
    if (status != LB_OK) {
        goto done;
    }

    {
        size_t *score_data = (size_t *)scores.data;
        unsigned char *coverage;

        if (terms.length != 0
            && index->chapters.length > SIZE_MAX / terms.length) {
            LB_ERROR_SET(error, LB_ERR_ALLOC, "search query is too large");
            status = LB_ERR_ALLOC;
            goto done;
        }
        coverage = lb_calloc(index->chapters.length * terms.length, 1, error);
        if (coverage == NULL && index->chapters.length * terms.length > 0) {
            status = LB_ERR_ALLOC;
            goto done;
        }

        for (i = 0; i < index->postings.length; i++) {
            const lb_search_posting *posting =
                lb_vector_at_const(&index->postings, i);
            size_t c;

            for (c = 0; c < index->chapters.length; c++) {
                const lb_search_chapter *chapter =
                    lb_vector_at_const(&index->chapters, c);
                if (strcmp(chapter->id, posting->chapter_id) == 0) {
                    size_t t;
                    int contributes = 0;

                    for (t = 0; t < terms.length; t++) {
                        char *const *term = lb_vector_at_const(&terms, t);
                        if (strncmp(posting->term, *term, strlen(*term)) == 0) {
                            coverage[c * terms.length + t] = 1;
                            contributes = 1;
                        }
                    }
                    if (contributes) {
                        /* Saturate below the SIZE_MAX "already emitted"
                         * sentinel used by the ranking loop. */
                        if (score_data[c] > SIZE_MAX - 1 - posting->count) {
                            score_data[c] = SIZE_MAX - 1;
                        } else {
                            score_data[c] += posting->count;
                        }
                    }
                    break;
                }
            }
        }

        /* Selection sort: highest score first, chapter order breaks ties. */
        for (i = 0; i < index->chapters.length; i++) {
            size_t best = SIZE_MAX;
            size_t best_score = 0;
            size_t c;
            int covered = 1;

            for (c = 0; c < index->chapters.length; c++) {
                if (score_data[c] == 0 || score_data[c] == SIZE_MAX) {
                    continue;
                }
                if (best == SIZE_MAX || score_data[c] > best_score) {
                    best = c;
                    best_score = score_data[c];
                }
            }
            if (best == SIZE_MAX) {
                break;
            }
            {
                size_t t;
                for (t = 0; t < terms.length; t++) {
                    if (!coverage[best * terms.length + t]) {
                        covered = 0;
                        break;
                    }
                }
            }
            if (covered) {
                const lb_search_chapter *chapter =
                    lb_vector_at_const(&index->chapters, best);
                if (fprintf(stream, "%s\t%s\t%zu\t%s\n", chapter->id,
                            chapter->title, score_data[best], chapter->url) < 0) {
                    free(coverage);
                    status = LB_ERR_IO;
                    LB_ERROR_SET(error, LB_ERR_IO, "cannot write search result");
                    goto done;
                }
                matched++;
            }
            score_data[best] = SIZE_MAX;
        }
        free(coverage);
    }
    if (matched == 0) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND, "no chapter matches '%s'", query);
        status = LB_ERR_NOT_FOUND;
    }

done:
    for (i = 0; i < terms.length; i++) {
        char **term = lb_vector_at(&terms, i);
        free(*term);
    }
    lb_vector_free(&terms);
    lb_vector_free(&scores);
    return status;
}
