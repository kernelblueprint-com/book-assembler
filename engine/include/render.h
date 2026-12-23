#ifndef LINUXBOOK_RENDER_H
#define LINUXBOOK_RENDER_H

#include <stdio.h>

#include "chapter.h"
#include "config.h"
#include "error.h"
#include "string.h"

/*
 * HTML rendering for the publishing engine.
 *
 * The parser backend produces a backend-independent lb_node tree; this module
 * serializes elements back to HTML5, escapes text and attribute values, and
 * wraps chapters in complete standalone pages with the project stylesheet.
 * Rendering is deterministic: no timestamps or host-specific data appear in
 * the output.
 */

/* Escape text (&, <, >) for an element body. */
lb_status lb_html_escape_text(lb_string *out, const char *text, lb_error *error);

/* Escape an attribute value (&, <, >, ", '). */
lb_status lb_html_escape_attribute(lb_string *out, const char *text,
                                   lb_error *error);

/*
 * Serialize one node and its subtree (outer HTML) into `out`.
 * Document nodes serialize their children. NULL is a no-op.
 */
lb_status lb_node_serialize(const lb_node *node, lb_string *out, lb_error *error);

/* Render the table of contents as plain text into `stream`. */
lb_status lb_render_toc_text(const lb_chapter_list *list, FILE *stream,
                             lb_error *error);

/* Render a standalone table-of-contents page. */
lb_status lb_render_toc_page(const lb_chapter_list *list, const lb_config *config,
                             lb_string *out, lb_error *error);

/* Render one chapter as a complete standalone HTML page. */
lb_status lb_render_chapter_page(const lb_chapter_list *list,
                                 const lb_chapter *chapter,
                                 const lb_config *config, lb_string *out,
                                 lb_error *error);

/* Render the book landing page (parsed index.html or a generated overview). */
lb_status lb_render_index_page(const lb_chapter_list *list,
                               const lb_config *config, lb_string *out,
                               lb_error *error);

/*
 * Write the complete standalone publication into config->output_dir:
 * index.html, toc.html, chapters/<name>.html, assets/css/main.css and
 * search-index.tsv. Callers should validate first; the build additionally
 * refuses unsafe/duplicate chapter ids and an output tree overlapping the
 * source tree, and writes files atomically, skipping unchanged outputs.
 * *out_chapters receives the number of chapter pages written (optional).
 */
lb_status lb_book_build(const lb_config *config, const lb_chapter_list *list,
                        size_t *out_chapters, lb_error *error);

/* Default stylesheet embedded in the binary and written by the build. */
const char *lb_default_stylesheet(void);

#endif /* LINUXBOOK_RENDER_H */
