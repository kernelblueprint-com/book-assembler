#ifndef LINUXBOOK_SEARCH_H
#define LINUXBOOK_SEARCH_H

#include <stddef.h>

#include "chapter.h"
#include "error.h"
#include "vector.h"

/*
 * Offline search index.
 *
 * Index format (UTF-8 text, tab-separated fields, one record per line):
 *
 *   # linuxbook-search-index 1
 *   C <tab> chapter_id <tab> title <tab> url
 *   T <tab> term <tab> chapter_id <tab> count
 *
 * Terms are lower-cased ASCII alphanumeric words of at least two characters.
 * Chapter records come first, then term records sorted by (term, chapter).
 * Tabs and newlines inside values are replaced by spaces when written.
 */

typedef struct lb_search_chapter {
    char *id;
    char *title;
    char *url;
} lb_search_chapter;

typedef struct lb_search_posting {
    char *term;
    char *chapter_id;
    size_t count;
} lb_search_posting;

typedef struct lb_search_index {
    lb_vector chapters;  /* lb_search_chapter */
    lb_vector postings;  /* lb_search_posting */
} lb_search_index;

void lb_search_index_init(lb_search_index *index);
void lb_search_index_free(lb_search_index *index);

/* Build an in-memory index from the loaded chapters. */
lb_status lb_search_index_build(const lb_chapter_list *list, lb_search_index *index,
                                lb_error *error);

/* Serialize the index to `path` (normally <output_dir>/search-index.tsv). */
lb_status lb_search_index_write(const lb_search_index *index, const char *path,
                                lb_error *error);

/* Load an index previously written by lb_search_index_write(). */
lb_status lb_search_index_read(const char *path, lb_search_index *index,
                               lb_error *error);

/*
 * Search the index for `query`. Every whitespace-separated query term must
 * match by case-insensitive prefix; results are ranked by total occurrences
 * (descending) then chapter order. Prints human-readable results to `stream`.
 * Returns LB_ERR_NOT_FOUND when nothing matches.
 */
lb_status lb_search_query(const lb_search_index *index, const char *query,
                          FILE *stream, lb_error *error);

#endif /* LINUXBOOK_SEARCH_H */
