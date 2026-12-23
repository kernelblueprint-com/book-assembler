#include "chapter.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "file.h"
#include "html_parser.h"
#include "memory.h"
#include "path.h"
#include "string.h"

static int chapter_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n'
        || value == '\f' || value == '\v';
}

static int has_html_suffix(const char *name)
{
    size_t length = strlen(name);

    return length > 5 && strcmp(name + length - 5, ".html") == 0;
}

static int compare_names(const void *left, const void *right)
{
    const char *const *left_name = left;
    const char *const *right_name = right;

    return strcmp(*left_name, *right_name);
}

static void free_name_vector(lb_vector *names)
{
    size_t index;

    for (index = 0; index < names->length; index++) {
        char **slot = lb_vector_at(names, index);
        if (slot != NULL) {
            free(*slot);
        }
    }
    lb_vector_free(names);
}

void lb_chapter_init(lb_chapter *chapter)
{
    if (chapter == NULL) {
        return;
    }
    memset(chapter, 0, sizeof(*chapter));
    lb_metadata_init(&chapter->metadata);
}

void lb_chapter_free(lb_chapter *chapter)
{
    if (chapter == NULL) {
        return;
    }
    free(chapter->id);
    free(chapter->filename);
    free(chapter->source_path);
    free(chapter->base_dir);
    free(chapter->url);
    free(chapter->title);
    free(chapter->description);
    lb_metadata_free(&chapter->metadata);
    lb_html_document_free(chapter->document);
    memset(chapter, 0, sizeof(*chapter));
}

void lb_chapter_list_init(lb_chapter_list *list)
{
    if (list == NULL) {
        return;
    }
    memset(list, 0, sizeof(*list));
    lb_vector_init(&list->chapters, sizeof(lb_chapter));
}

void lb_chapter_list_free(lb_chapter_list *list)
{
    size_t index;

    if (list == NULL) {
        return;
    }
    for (index = 0; index < list->chapters.length; index++) {
        lb_chapter *chapter = lb_vector_at(&list->chapters, index);
        if (chapter != NULL) {
            lb_chapter_free(chapter);
        }
    }
    lb_vector_free(&list->chapters);
    lb_html_document_free(list->index_document);
    free(list->index_path);
    free(list->source_dir);
    memset(list, 0, sizeof(*list));
}

/* Collapse runs of ASCII whitespace and trim the ends. Returns NULL if empty. */
static char *normalize_whitespace(lb_string *raw, lb_error *error)
{
    lb_string normalized;
    lb_status status = LB_OK;
    size_t index;
    int pending_space = 0;
    char *result = NULL;

    lb_string_init(&normalized);
    for (index = 0; index < raw->length; index++) {
        char value = raw->data[index];
        if (chapter_space(value)) {
            if (normalized.length > 0) {
                pending_space = 1;
            }
            continue;
        }
        if (pending_space) {
            status = lb_string_append_char(&normalized, ' ', error);
            if (status != LB_OK) {
                break;
            }
            pending_space = 0;
        }
        status = lb_string_append_char(&normalized, value, error);
        if (status != LB_OK) {
            break;
        }
    }
    if (status == LB_OK && normalized.length > 0) {
        result = lb_strdup(lb_string_cstr(&normalized), error);
    }
    lb_string_free(&normalized);
    return result;
}

static lb_status node_text_if_present(const lb_node *node, char **out,
                                      lb_error *error)
{
    lb_string raw;
    lb_status status;
    char *normalized;

    *out = NULL;
    if (node == NULL) {
        return LB_OK;
    }
    lb_string_init(&raw);
    status = lb_node_text_content(node, &raw, error);
    if (status != LB_OK) {
        lb_string_free(&raw);
        return status;
    }
    normalized = normalize_whitespace(&raw, error);
    status = ((normalized == NULL) && error != NULL && error->code == LB_ERR_ALLOC)
                 ? LB_ERR_ALLOC
                 : LB_OK;
    lb_string_free(&raw);
    if (status != LB_OK) {
        return status;
    }
    *out = normalized;
    return LB_OK;
}

static lb_status parse_document_file(lb_html_parser *parser, const char *path,
                                     lb_html_document **out_document,
                                     lb_error *error)
{
    char *data = NULL;
    size_t length = 0;
    lb_status status;

    *out_document = NULL;
    status = lb_file_read_all(path, &data, &length, error);
    if (status != LB_OK) {
        return status;
    }
    status = lb_html_parser_parse(parser, data, length, path, out_document, error);
    free(data);
    return status;
}

static lb_status collect_chapter_files(const char *chapters_dir, lb_vector *names,
                                       lb_error *error)
{
    DIR *directory;
    struct dirent *entry;
    lb_status status = LB_OK;

    lb_vector_init(names, sizeof(char *));
    directory = opendir(chapters_dir);
    if (directory == NULL) {
        LB_ERROR_SET(error, LB_ERR_IO, "cannot open chapters directory '%s': %s",
                     chapters_dir, strerror(errno));
        return LB_ERR_IO;
    }

    while ((entry = readdir(directory)) != NULL) {
        char *path = NULL;
        int is_regular = 0;
        char *name_copy;

        if (entry->d_name[0] == '.' || !has_html_suffix(entry->d_name)) {
            continue;
        }
        status = lb_path_resolve(chapters_dir, entry->d_name, &path, error);
        if (status == LB_OK) {
            status = lb_file_is_regular(path, &is_regular, error);
        }
        free(path);
        if (status != LB_OK) {
            break;
        }
        if (!is_regular) {
            continue;
        }
        name_copy = lb_strdup(entry->d_name, error);
        if (name_copy == NULL) {
            status = LB_ERR_ALLOC;
            break;
        }
        status = lb_vector_push(names, &name_copy, error);
        if (status != LB_OK) {
            free(name_copy);
            break;
        }
    }
    if (closedir(directory) != 0 && status == LB_OK) {
        LB_ERROR_SET(error, LB_ERR_IO, "cannot close chapters directory '%s': %s",
                     chapters_dir, strerror(errno));
        status = LB_ERR_IO;
    }
    if (status == LB_OK && names->length == 0) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND,
                     "no .html chapter files found in '%s'", chapters_dir);
        status = LB_ERR_NOT_FOUND;
    }
    if (status != LB_OK) {
        free_name_vector(names);
        return status;
    }

    qsort(names->data, names->length, names->element_size, compare_names);
    return LB_OK;
}

static lb_status load_chapter(lb_html_parser *parser, const char *chapters_dir,
                              const char *name, lb_chapter *chapter,
                              lb_error *error)
{
    const char *id;
    const lb_node *heading;
    const lb_node *description;
    lb_status status;
    lb_string url;

    lb_chapter_init(chapter);
    chapter->filename = lb_strdup(name, error);
    if (chapter->filename == NULL) {
        return LB_ERR_ALLOC;
    }
    status = lb_path_resolve(chapters_dir, name, &chapter->source_path, error);
    if (status != LB_OK) {
        return status;
    }
    status = lb_path_directory(chapter->source_path, &chapter->base_dir, error);
    if (status != LB_OK) {
        return status;
    }
    status = parse_document_file(parser, chapter->source_path, &chapter->document,
                                 error);
    if (status != LB_OK) {
        return status;
    }

    chapter->article = lb_node_find_first(chapter->document->root, "article",
                                          "chapter");
    if (chapter->article == NULL) {
        return LB_OK;
    }

    id = lb_node_get_attribute(chapter->article, "id");
    if (id != NULL && id[0] != '\0') {
        chapter->id = lb_strdup(id, error);
        if (chapter->id == NULL) {
            return LB_ERR_ALLOC;
        }
    }
    status = lb_metadata_extract(&chapter->metadata, chapter->article, error);
    if (status != LB_OK) {
        return status;
    }

    heading = lb_node_find_first_const(chapter->article, "h1", NULL);
    status = node_text_if_present(heading, &chapter->title, error);
    if (status != LB_OK) {
        return status;
    }
    description = lb_node_find_first_const(chapter->article, NULL,
                                           "chapter-description");
    status = node_text_if_present(description, &chapter->description, error);
    if (status != LB_OK) {
        return status;
    }

    if (chapter->id != NULL) {
        lb_string_init(&url);
        status = lb_string_append(&url, "chapters/", error);
        if (status == LB_OK) {
            status = lb_string_append(&url, chapter->id, error);
        }
        if (status == LB_OK) {
            status = lb_string_append(&url, ".html", error);
        }
        if (status == LB_OK) {
            chapter->url = lb_strdup(lb_string_cstr(&url), error);
            if (chapter->url == NULL) {
                status = LB_ERR_ALLOC;
            }
        }
        lb_string_free(&url);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

lb_status lb_chapter_list_load(lb_chapter_list *list, const char *source_dir,
                               lb_error *error)
{
    char *absolute_source = NULL;
    char *chapters_dir = NULL;
    char *index_path = NULL;
    lb_vector names;
    lb_html_parser *parser = NULL;
    lb_status status;
    size_t index;
    int index_is_regular = 0;
    int names_initialized = 0;

    if (list == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "chapter list must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_chapter_list_free(list);
    lb_chapter_list_init(list);

    status = lb_path_absolute(source_dir, &absolute_source, error);
    if (status != LB_OK) {
        goto fail;
    }
    status = lb_path_resolve(absolute_source, "chapters", &chapters_dir, error);
    if (status != LB_OK) {
        goto fail;
    }

    status = collect_chapter_files(chapters_dir, &names, error);
    if (status != LB_OK) {
        goto fail;
    }
    names_initialized = 1;

    status = lb_html_parser_create(NULL, &parser, error);
    if (status != LB_OK) {
        goto fail;
    }

    for (index = 0; index < names.length; index++) {
        char *const *name = lb_vector_at(&names, index);
        lb_chapter chapter;

        status = load_chapter(parser, chapters_dir, *name, &chapter, error);
        if (status != LB_OK) {
            lb_chapter_free(&chapter);
            goto fail;
        }
        status = lb_vector_push(&list->chapters, &chapter, error);
        if (status != LB_OK) {
            lb_chapter_free(&chapter);
            goto fail;
        }
    }

    status = lb_path_resolve(absolute_source, "index.html", &index_path, error);
    if (status != LB_OK) {
        goto fail;
    }
    status = lb_file_is_regular(index_path, &index_is_regular, error);
    if (status != LB_OK) {
        goto fail;
    }
    if (index_is_regular) {
        status = parse_document_file(parser, index_path, &list->index_document,
                                     error);
        if (status != LB_OK) {
            goto fail;
        }
    }

    list->source_dir = absolute_source;
    list->index_path = index_is_regular ? index_path : NULL;
    absolute_source = NULL;
    if (!index_is_regular) {
        free(index_path);
    }
    index_path = NULL;

    lb_html_parser_destroy(parser);
    free(chapters_dir);
    free(index_path);
    free(absolute_source);
    free_name_vector(&names);
    return LB_OK;

fail:
    lb_html_parser_destroy(parser);
    free(chapters_dir);
    free(index_path);
    free(absolute_source);
    if (names_initialized) {
        free_name_vector(&names);
    }
    lb_chapter_list_free(list);
    return status;
}

size_t lb_chapter_list_count(const lb_chapter_list *list)
{
    return (list != NULL) ? lb_vector_length(&list->chapters) : 0;
}

const lb_chapter *lb_chapter_list_at(const lb_chapter_list *list, size_t index)
{
    if (list == NULL) {
        return NULL;
    }
    return lb_vector_at_const(&list->chapters, index);
}

const lb_chapter *lb_chapter_list_find(const lb_chapter_list *list, const char *id)
{
    size_t index;

    if (list == NULL || id == NULL) {
        return NULL;
    }
    for (index = 0; index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_vector_at_const(&list->chapters, index);
        if (chapter->id != NULL && strcmp(chapter->id, id) == 0) {
            return chapter;
        }
    }
    return NULL;
}

const lb_chapter *lb_chapter_list_find_file(const lb_chapter_list *list,
                                            const char *filename)
{
    size_t index;

    if (list == NULL || filename == NULL) {
        return NULL;
    }
    for (index = 0; index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_vector_at_const(&list->chapters, index);
        if (chapter->filename != NULL && strcmp(chapter->filename, filename) == 0) {
            return chapter;
        }
    }
    for (index = 0; index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_vector_at_const(&list->chapters, index);
        if (chapter->id != NULL && strcmp(chapter->id, filename) == 0) {
            return chapter;
        }
    }
    return NULL;
}
