#include <stdlib.h>
#include <string.h>

#include "document.h"
#include "html_gumbo.h"
#include "html_parser.h"
#include "memory.h"
#include "test_harness.h"

/*
 * The backend create callback receives no user context, so the mock records
 * lifecycle events in this test-local object. Production code has no such
 * global state.
 */
typedef struct mock_log {
    int creates;
    int destroys;
    int parses;
    size_t last_input_length;
    char last_source[64];
} mock_log;

typedef struct mock_state {
    int generation;
} mock_state;

static mock_log log_state;

static lb_status mock_create(void **out_state, lb_error *error)
{
    mock_state *state = lb_malloc(sizeof(*state), error);

    if (state == NULL) {
        return LB_ERR_ALLOC;
    }
    state->generation = 1;
    log_state.creates++;
    *out_state = state;
    return LB_OK;
}

static void mock_destroy(void *state)
{
    log_state.destroys++;
    free(state);
}

static lb_status mock_parse(void *state, const char *input, size_t input_length,
                            const char *source_name,
                            lb_html_document **out_document, lb_error *error)
{
    mock_state *mock = state;
    lb_html_document *document;

    log_state.parses++;
    log_state.last_input_length = input_length;
    (void)snprintf(log_state.last_source, sizeof(log_state.last_source), "%s",
                   source_name);

    if (mock == NULL || mock->generation != 1) {
        LB_ERROR_SET(error, LB_ERR_INTERNAL, "mock parser state is invalid");
        return LB_ERR_INTERNAL;
    }
    if (input_length >= 3 && memcmp(input, "bad", 3) == 0) {
        LB_ERROR_SET(error, LB_ERR_PARSE, "mock rejected input from '%s'",
                     source_name);
        return LB_ERR_PARSE;
    }
    if (input_length >= 4 && memcmp(input, "omit", 4) == 0) {
        /* Deliberately violates the backend contract to test wrapper checks. */
        *out_document = NULL;
        return LB_OK;
    }
    if (input_length >= 6 && memcmp(input, "noroot", 6) == 0) {
        /* Success with a document that has no root must also be rejected. */
        document = lb_malloc(sizeof(*document), error);
        if (document == NULL) {
            return LB_ERR_ALLOC;
        }
        memset(document, 0, sizeof(*document));
        *out_document = document;
        return LB_OK;
    }

    document = lb_html_document_create(error);
    if (document != NULL) {
        if (lb_html_document_set_source(document, source_name, error) != LB_OK) {
            lb_html_document_free(document);
            document = NULL;
        }
    }
    *out_document = document;
    return (document != NULL) ? LB_OK : LB_ERR_ALLOC;
}

static const lb_html_parser_backend mock_backend = {
    "mock",
    mock_create,
    mock_destroy,
    mock_parse
};

static const lb_html_parser_backend incomplete_backend = {
    "incomplete",
    mock_create,
    mock_destroy,
    NULL
};

static const lb_html_parser_backend nameless_backend = {
    "",
    mock_create,
    mock_destroy,
    mock_parse
};

static lb_status failing_create(void **out_state, lb_error *error)
{
    *out_state = NULL;
    LB_ERROR_SET(error, LB_ERR_IO, "cannot start mock backend");
    return LB_ERR_IO;
}

static const lb_html_parser_backend failing_backend = {
    "failing",
    failing_create,
    mock_destroy,
    mock_parse
};

int main(void)
{
    lb_test test;
    lb_error error;
    lb_html_parser *parser = NULL;
    lb_html_document *document = NULL;
    lb_html_document *second = NULL;
    const char input[] = "<p>hello</p>";

    lb_test_begin(&test, "html_parser");
    lb_error_clear(&error);
    memset(&log_state, 0, sizeof(log_state));

    LB_TEST_CHECK(&test, lb_html_parser_default_backend() != NULL);
    LB_TEST_CHECK(&test, lb_html_parser_default_backend() == lb_html_gumbo_backend());
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_default_backend()->name, "gumbo") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_backend_name(NULL), "(none)") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_backend_name(&nameless_backend), "(none)") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_backend_name(&mock_backend), "mock") == 0);

    LB_TEST_CHECK(&test, lb_html_parser_create(&incomplete_backend, &parser, &error)
                         == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, parser == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&nameless_backend, &parser, &error)
                         == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&mock_backend, NULL, &error)
                         == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&failing_backend, &parser, &error)
                         == LB_ERR_IO);
    LB_TEST_CHECK(&test, parser == NULL);
    LB_TEST_CHECK(&test, strstr(error.message, "cannot start mock backend") != NULL);

    /* Successful create, two independent documents, and cleanup. */
    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&mock_backend, &parser, &error) == LB_OK);
    LB_TEST_CHECK(&test, parser != NULL);
    LB_TEST_CHECK(&test, error.code == LB_OK);
    LB_TEST_CHECK(&test, log_state.creates == 1);
    if (parser != NULL) {
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, sizeof(input) - 1,
                                                  "unit.html", &document, &error) == LB_OK);
        LB_TEST_CHECK(&test, document != NULL && document->root != NULL);
        LB_TEST_CHECK(&test, document != NULL
                             && strcmp(document->source_name, "unit.html") == 0);
        LB_TEST_CHECK(&test, log_state.parses == 1);
        LB_TEST_CHECK(&test, log_state.last_input_length == sizeof(input) - 1);
        LB_TEST_CHECK(&test, strcmp(log_state.last_source, "unit.html") == 0);

        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "", 0, NULL, &second, &error) == LB_OK);
        LB_TEST_CHECK(&test, second != NULL);
        LB_TEST_CHECK(&test, document != second);
        LB_TEST_CHECK(&test, strcmp(log_state.last_source, "<input>") == 0);
        LB_TEST_CHECK(&test, log_state.last_input_length == 0);

        lb_html_document_free(document);
        document = NULL;
        lb_html_document_free(second);
        second = NULL;
        lb_html_document_free(NULL);

        /* A failed parse leaves the parser reusable and reports the error. */
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "bad input", 9, "broken.html",
                                                  &document, &error) == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, strstr(error.message, "broken.html") != NULL);

        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, sizeof(input) - 1,
                                                  "again.html", &document, &error) == LB_OK);
        LB_TEST_CHECK(&test, document != NULL);
        lb_html_document_free(document);
        document = NULL;

        /* A backend claiming success without a document is caught. */
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "omit", 4, "odd.html",
                                                  &document, &error) == LB_ERR_INTERNAL);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INTERNAL);
        LB_TEST_CHECK(&test, strstr(error.message, "without a valid document") != NULL);

        /* Success with a rootless document is caught and released. */
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "noroot", 6, "odd.html",
                                                  &document, &error) == LB_ERR_INTERNAL);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INTERNAL);

        /* Invalid wrapper arguments clear the output. */
        document = (lb_html_document *)&parser;
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(NULL, input, 1, "x", &document, &error)
                             == LB_ERR_INVALID_ARGUMENT);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, NULL, 0, "x", &document, &error)
                             == LB_ERR_INVALID_ARGUMENT);
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, 1, "x", NULL, &error)
                             == LB_ERR_INVALID_ARGUMENT);

        lb_html_parser_destroy(parser);
        parser = NULL;
        LB_TEST_CHECK(&test, log_state.destroys == 1);
    }

    /* Default backend parses real HTML without a custom backend descriptor. */
    LB_TEST_CHECK(&test, lb_html_parser_create(NULL, &parser, &error) == LB_OK);
    if (parser != NULL) {
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, sizeof(input) - 1,
                                                  NULL, &document, &error) == LB_OK);
        LB_TEST_CHECK(&test, document != NULL
                             && lb_node_find_first(document->root, "p", NULL) != NULL);
        lb_html_document_free(document);
        lb_html_parser_destroy(parser);
    }

    /* Defensive NULL handling. */
    lb_html_parser_destroy(NULL);
    LB_TEST_CHECK(&test, 1);

    return lb_test_end(&test);
}
