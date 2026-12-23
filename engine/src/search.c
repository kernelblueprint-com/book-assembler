#define _POSIX_C_SOURCE 200809L

#include "search.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "document.h"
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
            existing->count++;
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
    const lb_node *child;
    lb_status status;

    if (node == NULL) {
        return LB_OK;
    }
    if (node->type == LB_NODE_TEXT) {
        return index_text(index, chapter_id,
                          (node->text != NULL) ? node->text : "", error);
    }
    if (node->type == LB_NODE_COMMENT || index_skip_element(node)) {
        return LB_OK;
    }
    for (child = node->first_child; child != NULL; child = child->next_sibling) {
        status = index_node_text(index, chapter_id, child, error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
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

static lb_status write_field(FILE *file, const char *value, lb_error *error)
{
    const char *cursor;

    for (cursor = value; *cursor != '\0'; cursor++) {
        char out = (*cursor == '\t' || *cursor == '\n' || *cursor == '\r')
                       ? ' '
                       : *cursor;
        if (fputc(out, file) == EOF) {
            LB_ERROR_SET(error, LB_ERR_IO, "cannot write search index");
            return LB_ERR_IO;
        }
    }
    return LB_OK;
}

lb_status lb_search_index_write(const lb_search_index *index, const char *path,
                                lb_error *error)
{
    FILE *file;
    size_t i;
    lb_status status = LB_OK;

    if (index == NULL || path == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index and path must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    file = fopen(path, "wb");
    if (file == NULL) {
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open search index '%s' for writing",
                     path);
        return LB_ERR_IO;
    }
    if (fputs("# linuxbook-search-index 1\n", file) == EOF) {
        status = LB_ERR_IO;
    }
    for (i = 0; status == LB_OK && i < index->chapters.length; i++) {
        const lb_search_chapter *chapter =
            lb_vector_at_const(&index->chapters, i);
        if (fputs("C\t", file) == EOF) {
            status = LB_ERR_IO;
            break;
        }
        status = write_field(file, chapter->id, error);
        if (status == LB_OK && fputc('\t', file) == EOF) {
            status = LB_ERR_IO;
        }
        if (status == LB_OK) {
            status = write_field(file, chapter->title, error);
        }
        if (status == LB_OK && fputc('\t', file) == EOF) {
            status = LB_ERR_IO;
        }
        if (status == LB_OK) {
            status = write_field(file, chapter->url, error);
        }
        if (status == LB_OK && fputc('\n', file) == EOF) {
            status = LB_ERR_IO;
        }
    }
    for (i = 0; status == LB_OK && i < index->postings.length; i++) {
        const lb_search_posting *posting =
            lb_vector_at_const(&index->postings, i);
        if (fputs("T\t", file) == EOF) {
            status = LB_ERR_IO;
            break;
        }
        status = write_field(file, posting->term, error);
        if (status == LB_OK && fputc('\t', file) == EOF) {
            status = LB_ERR_IO;
        }
        if (status == LB_OK) {
            status = write_field(file, posting->chapter_id, error);
        }
        if (status == LB_OK && fprintf(file, "\t%zu\n", posting->count) < 0) {
            status = LB_ERR_IO;
        }
    }
    if (status == LB_OK && fclose(file) != 0) {
        status = LB_ERR_IO;
    } else if (status != LB_OK) {
        (void)fclose(file);
    }
    if (status != LB_OK && error != NULL && error->code == LB_OK) {
        LB_ERROR_SET(error, LB_ERR_IO, "cannot write search index '%s'", path);
    }
    return status;
}

lb_status lb_search_index_read(const char *path, lb_search_index *index,
                               lb_error *error)
{
    FILE *file;
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    lb_status status = LB_OK;

    if (path == NULL || index == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "search index path and destination must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_search_index_free(index);
    lb_search_index_init(index);

    file = fopen(path, "rb");
    if (file == NULL) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND,
                     "no search index at '%s' (run 'linuxbook index' or 'linuxbook build' first)",
                     path);
        return LB_ERR_NOT_FOUND;
    }

    line = NULL;
    capacity = 0;
    length = getline(&line, &capacity, file);
    if (length < 0 || strncmp(line, "# linuxbook-search-index 1", 26) != 0) {
        status = LB_ERR_PARSE;
        LB_ERROR_SET(error, LB_ERR_PARSE, "'%s' is not a linuxbook search index",
                     path);
    }

    while (status == LB_OK && (length = getline(&line, &capacity, file)) >= 0) {
        char *fields[4];
        int count = 0;
        char *cursor = line;

        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
            line[--length] = '\0';
        }
        while (count < 4) {
            fields[count++] = cursor;
            cursor = strchr(cursor, '\t');
            if (cursor == NULL) {
                break;
            }
            *cursor++ = '\0';
        }
        if (length == 0) {
            continue;
        }
        if (count == 4 && fields[0][0] == 'C') {
            lb_search_chapter chapter;
            chapter.id = lb_strdup(fields[1], error);
            chapter.title = lb_strdup(fields[2], error);
            chapter.url = lb_strdup(fields[3], error);
            if (chapter.id == NULL || chapter.title == NULL || chapter.url == NULL
                || lb_vector_push(&index->chapters, &chapter, error) != LB_OK) {
                free(chapter.id);
                free(chapter.title);
                free(chapter.url);
                status = LB_ERR_ALLOC;
                break;
            }
        } else if (count == 4 && fields[0][0] == 'T') {
            lb_search_posting posting;
            char *end = NULL;
            unsigned long long value = strtoull(fields[3], &end, 10);

            if (end == fields[3] || *end != '\0' || value == 0) {
                status = LB_ERR_PARSE;
                LB_ERROR_SET(error, LB_ERR_PARSE,
                             "malformed posting in search index '%s'", path);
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
                break;
            }
        } else if (count > 0) {
            status = LB_ERR_PARSE;
            LB_ERROR_SET(error, LB_ERR_PARSE,
                         "malformed record in search index '%s'", path);
        }
    }
    if (status == LB_OK && ferror(file)) {
        status = LB_ERR_IO;
        LB_ERROR_SET(error, LB_ERR_IO, "cannot read search index '%s'", path);
    }
    free(line);
    (void)fclose(file);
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
            char *copy = lb_strdup(lb_string_cstr(&term), error);
            if (copy == NULL) {
                status = LB_ERR_ALLOC;
            } else if (lb_vector_push(&terms, &copy, error) != LB_OK) {
                free(copy);
                status = LB_ERR_ALLOC;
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
                        score_data[c] += posting->count;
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
