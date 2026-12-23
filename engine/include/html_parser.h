#ifndef LINUXBOOK_HTML_PARSER_H
#define LINUXBOOK_HTML_PARSER_H

#include <stddef.h>

#include "error.h"

/*
 * HTML5 parser boundary.
 *
 * The publishing engine does not parse HTML itself: it talks only to this
 * interface. A backend (Lexbor is the intended production choice) implements
 * the lb_html_parser_backend contract and converts a complete document into
 * the engine's document representation (lb_html_document). Keeping that
 * representation opaque here lets the backend be replaced without touching
 * callers.
 *
 * Backend contract:
 *   - create() allocates backend-private state. On success it must set
 *     *out_state; the state may be NULL only if the backend needs none.
 *     On failure it must leave *out_state NULL.
 *   - destroy() releases state and all resources it owns, including any
 *     documents that have not been destroyed individually.
 *   - parse() reads the complete input buffer (not NUL-terminated as a
 *     document contract; bytes beyond input_length are not part of it).
 *     `source_name` is a borrowed label for diagnostics, never owned.
 *     On LB_OK it must set *out_document to a non-NULL document owned by the
 *     caller and tied to this parser. On failure it sets *out_document NULL.
 *     A failed parse must leave the parser reusable.
 *   - document_destroy() releases one document produced by parse().
 *
 * All callback strings are borrowed for the duration of the call. Callbacks
 * must report failures through lb_error_set()/LB_ERROR_SET() and return an
 * lb_status. The wrapper validates required outputs so a buggy backend
 * produces LB_ERR_INTERNAL instead of undefined behaviour.
 *
 * Milestone 1 status: the interface, dispatch, and lifetime rules are
 * implemented, but no HTML5 backend is linked yet. Therefore
 * lb_html_parser_default_backend() returns NULL and the CLI reports
 * LB_ERR_UNSUPPORTED for document-dependent commands. Milestone 2 adds the
 * backend; callers of this header will not need to change.
 *
 * Lifetime: a document must be destroyed before the parser that produced it.
 * Documents are independent of one another and more than one may be alive at
 * once.
 */

typedef struct lb_html_parser lb_html_parser;   /* engine wrapper, defined in html_parser.c */
typedef struct lb_html_document lb_html_document; /* backend/engine document representation */

typedef struct lb_html_parser_backend {
    /* Stable short backend name, for example "lexbor". Must not be NULL. */
    const char *name;

    /* Allocate backend-private parser state. */
    lb_status (*create)(void **out_state, lb_error *error);

    /* Free parser state and anything it still owns. Must accept NULL. */
    void (*destroy)(void *state);

    /* Parse one complete document into a newly created output document. */
    lb_status (*parse)(void *state,
                       const char *input,
                       size_t input_length,
                       const char *source_name,
                       lb_html_document **out_document,
                       lb_error *error);

    /* Free one document previously produced by parse(). Must accept NULL. */
    void (*document_destroy)(void *state, lb_html_document *document);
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

/* Destroy a parser. Also releases any documents still owned by the backend. */
void lb_html_parser_destroy(lb_html_parser *parser);

/*
 * Parse `input_length` bytes from `input`. `input` must be non-NULL, but may
 * be an empty buffer. `source_name` may be NULL, in which case "<input>" is
 * passed to the backend. On success *out_document receives the new document.
 * On failure *out_document is NULL. A NULL parser is LB_ERR_INVALID_ARGUMENT.
 */
lb_status lb_html_parser_parse(lb_html_parser *parser, const char *input,
                               size_t input_length, const char *source_name,
                               lb_html_document **out_document, lb_error *error);

/*
 * Destroy a document through the parser that created it. Passing NULL for
 * `document` is a no-op. `parser` must be the creating parser and must still
 * be alive.
 */
void lb_html_document_destroy(lb_html_parser *parser, lb_html_document *document);

#endif /* LINUXBOOK_HTML_PARSER_H */
