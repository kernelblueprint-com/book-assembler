#include "html_parser.h"

#include <stdlib.h>

#include "memory.h"

struct lb_html_parser {
    const lb_html_parser_backend *backend;
    void *state;
};

const lb_html_parser_backend *lb_html_parser_default_backend(void)
{
    /*
     * Milestone 1 intentionally ships no HTML5 backend. The Lexbor adapter
     * arrives in Milestone 2 and will be the only production backend selected
     * here. Returning NULL is a truthful capability answer, not a stub parser.
     */
    return NULL;
}

const char *lb_html_parser_backend_name(const lb_html_parser_backend *backend)
{
    if (backend == NULL || backend->name == NULL || backend->name[0] == '\0') {
        return "(none)";
    }
    return backend->name;
}

static int backend_is_complete(const lb_html_parser_backend *backend)
{
    return backend != NULL
        && backend->name != NULL
        && backend->name[0] != '\0'
        && backend->create != NULL
        && backend->destroy != NULL
        && backend->parse != NULL
        && backend->document_destroy != NULL;
}

lb_status lb_html_parser_create(const lb_html_parser_backend *backend,
                                lb_html_parser **out_parser, lb_error *error)
{
    lb_html_parser *parser;
    lb_status status;

    if (out_parser == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "parser output pointer must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    *out_parser = NULL;

    if (backend == NULL) {
        backend = lb_html_parser_default_backend();
        if (backend == NULL) {
            LB_ERROR_SET(error, LB_ERR_UNSUPPORTED,
                         "no HTML5 parser backend is linked into this build");
            return LB_ERR_UNSUPPORTED;
        }
    }
    if (!backend_is_complete(backend)) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "HTML parser backend descriptor is incomplete");
        return LB_ERR_INVALID_ARGUMENT;
    }

    parser = lb_malloc(sizeof(*parser), error);
    if (parser == NULL) {
        return LB_ERR_ALLOC;
    }
    parser->backend = backend;
    parser->state = NULL;

    status = backend->create(&parser->state, error);
    if (status != LB_OK) {
        if (error != NULL && error->code == LB_OK) {
            LB_ERROR_SET(error, status,
                         "HTML parser backend '%s' failed to initialize",
                         backend->name);
        }
        free(parser);
        return status;
    }

    *out_parser = parser;
    return LB_OK;
}

void lb_html_parser_destroy(lb_html_parser *parser)
{
    if (parser == NULL) {
        return;
    }
    parser->backend->destroy(parser->state);
    free(parser);
}

lb_status lb_html_parser_parse(lb_html_parser *parser, const char *input,
                               size_t input_length, const char *source_name,
                               lb_html_document **out_document, lb_error *error)
{
    lb_status status;
    const char *label;

    if (out_document != NULL) {
        *out_document = NULL;
    }
    if (parser == NULL || out_document == NULL || input == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "parser, input, and output document must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }

    label = (source_name != NULL) ? source_name : "<input>";
    status = parser->backend->parse(parser->state, input, input_length, label,
                                    out_document, error);
    if (status != LB_OK) {
        *out_document = NULL;
        return status;
    }
    if (*out_document == NULL) {
        LB_ERROR_SET(error, LB_ERR_INTERNAL,
                     "HTML parser backend '%s' reported success without a document",
                     parser->backend->name);
        return LB_ERR_INTERNAL;
    }
    return LB_OK;
}

void lb_html_document_destroy(lb_html_parser *parser, lb_html_document *document)
{
    if (parser == NULL || document == NULL) {
        return;
    }
    parser->backend->document_destroy(parser->state, document);
}
