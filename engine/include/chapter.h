#ifndef LINUXBOOK_CHAPTER_H
#define LINUXBOOK_CHAPTER_H

#include <stddef.h>

#include "document.h"
#include "error.h"
#include "metadata.h"
#include "vector.h"

/*
 * Chapter discovery and representation.
 *
 * A book source directory contains:
 *   chapters/<name>.html   one chapter per file, sorted by filename
 *   index.html        optional landing/introduction document
 *
 * Each chapter file must contain an <article class="chapter"> element.
 * The article's id becomes the chapter id; its data-* attributes populate
 * lb_metadata; its first <h1> provides the title; an element with class
 * "chapter-description" provides the description.
 *
 * Loading is tolerant of missing article elements and metadata so that
 * lb_book_validate() can report every problem with a useful diagnostic.
 * Structural failures (missing directory, unreadable files, invalid source
 * paths) are reported by lb_chapter_list_load() itself.
 *
 * Ownership:
 *   - lb_chapter owns its strings, metadata, and parsed document.
 *   - lb_chapter.article borrows a node inside lb_chapter.document.
 *   - lb_chapter_list owns the vector of chapters and the optional index
 *     document; chapter pointers returned by accessors are borrowed and are
 *     invalidated by loading or freeing the list.
 */

typedef struct lb_chapter {
    char *id;                 /* article id attribute, or NULL if missing */
    char *filename;           /* base name inside chapters/, e.g. "01-intro.html" */
    char *source_path;        /* absolute path of the source file */
    char *base_dir;           /* absolute directory containing the source file */
    char *url;                /* "chapters/<id>.html" when id is known, else NULL */
    char *title;              /* normalized first <h1> text, or NULL */
    char *description;        /* normalized .chapter-description text, or NULL */
    lb_metadata metadata;
    lb_html_document *document; /* owned parsed file */
    lb_node *article;           /* borrowed from document, or NULL if absent */
} lb_chapter;

typedef struct lb_chapter_list {
    lb_vector chapters;             /* elements are lb_chapter */
    lb_html_document *index_document; /* owned optional index.html tree */
    char *index_path;               /* absolute source path, or NULL */
    char *source_dir;               /* absolute normalized book source dir */
} lb_chapter_list;

/* Initialize/free one chapter. Free resets the struct to all-zero. */
void lb_chapter_init(lb_chapter *chapter);
void lb_chapter_free(lb_chapter *chapter);

/* Initialize an empty list. Always free an initialized list. */
void lb_chapter_list_init(lb_chapter_list *list);
void lb_chapter_list_free(lb_chapter_list *list);

/*
 * Replace the contents of `list` with the chapters found under `source_dir`.
 * On failure `list` is left empty and all partial state is released.
 * Returns LB_ERR_NOT_FOUND when the chapters directory has no .html files.
 */
lb_status lb_chapter_list_load(lb_chapter_list *list, const char *source_dir,
                               lb_error *error);

size_t lb_chapter_list_count(const lb_chapter_list *list);
const lb_chapter *lb_chapter_list_at(const lb_chapter_list *list, size_t index);

/* Find by article id. Returns NULL when absent. */
const lb_chapter *lb_chapter_list_find(const lb_chapter_list *list, const char *id);

/* Find by file name ("05-memory.html"), id+suffix, or id alone. */
const lb_chapter *lb_chapter_list_find_file(const lb_chapter_list *list,
                                            const char *filename);

#endif /* LINUXBOOK_CHAPTER_H */
