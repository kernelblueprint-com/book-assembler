#ifndef LINUXBOOK_HTML_PARSER_H
#define LINUXBOOK_HTML_PARSER_H

#include <stddef.h>

#include "document.h"
#include "error.h"

/*
 * HTML5 parser boundary.
 *
 * The publishing engine does not parse HTML itself: it talks only to this
 * interface. The production backend is Gumbo (vendored under third_party/),
 * a C HTML5 parser implementing the WHATWG tree-construction algorithm. A
 * backend converts a complete document into the backend-independent
 * lb_html_document tree defined in document.h.
 *
 * Backend contract:
 *   - create() allocates backend-private state. On success it sets *out_state
 *     (which may be NULL if no state is needed). On failure it leaves
 *     *out_state NULL.
 *   - destroy() releases state and anything it owns. It must accept NULL.
 *   - parse() reads exactly `input_length` bytes from `input`. The buffer is
 *     not required to be NUL-terminated. `source_name` is a borrowed label
 *     for diagnostics. On LB_OK it must set *out_document to a newly created,
 *     fully owned lb_html_document whose root is LB_NODE_DOCUMENT. On failure
 *     it must leave *out_document NULL and must not leak a partial tree.
 *     A failed parse leaves the parser reusable.
 *
 * All callback strings are borrowed for the duration of the call. The wrapper
 * verifies documented postconditions and reports a backend bug as
 * LB_ERR_INTERNAL rather than exposing an invalid document.
 *
 * Milestone 2 status: the default backend is Gumbo; it is registered through
 * lb_html_parser_default_backend() and selected by passing NULL to
 * lb_html_parser_create(). The wrapper and backend remain separable so Gumbo
 * can be replaced by Lexbor or another parser without changing callers.
 */

typedef struct lb_html_parser lb_html_parser; /* wrapper, defined in html_parser.c */

typedef struct lb_html_parser_backend {
    /* Stable short backend name, for example "gumbo". Must not be NULL. */
    const char *name;

    /* Allocate backend-private parser state. */
    lb_status (*create)(void **out_state, lb_error *error);

    /* Free parser state and anything it still owns. Must accept NULL. */
    void (*destroy)(void *state);

    /* Parse one complete document into a newly created document tree. */
    lb_status (*parse)(void *state,
                       const char *input,
                       size_t input_length,
                       const char *source_name,
                       lb_html_document **out_document,
                       lb_error *error);
} lb_html_parser_backend;

/*
 * Backend selected for production use, or NULL when this build has none.
 * A non-NULL result is statically owned by the library; do not free it.
 */
const lb_html_parser_backend *lb_html_parser_default_backend(void);

/* Backend name, or "(none)" when `backend` is NULL or has no name. */
const char *lb_html_parser_backend_name(const lb_html_parser_backend *backend);

/*
 * Create a parser using `backend`. The backend descriptor must remain valid
 * for the lifetime of the parser (in practice it is static). All required
 * callbacks must be non-NULL; otherwise LB_ERR_INVALID_ARGUMENT is returned.
 *
 * Passing NULL selects lb_html_parser_default_backend(); if that is NULL,
 * LB_ERR_UNSUPPORTED is returned and *out_parser is set to NULL.
 */
lb_status lb_html_parser_create(const lb_html_parser_backend *backend,
                                lb_html_parser **out_parser, lb_error *error);

/* Destroy a parser. Documents produced by it remain owned by the caller. */
void lb_html_parser_destroy(lb_html_parser *parser);

/*
 * Parse `input_length` bytes from `input`. `input` must be non-NULL and may be
 * empty. `source_name` may be NULL, in which case "<input>" is recorded on
 * the document. On success *out_document receives a new document that the
 * caller frees with lb_html_document_free(). On failure *out_document is
 * NULL. A NULL parser is LB_ERR_INVALID_ARGUMENT.
 */
lb_status lb_html_parser_parse(lb_html_parser *parser, const char *input,
                               size_t input_length, const char *source_name,
                               lb_html_document **out_document, lb_error *error);

#endif /* LINUXBOOK_HTML_PARSER_H */
