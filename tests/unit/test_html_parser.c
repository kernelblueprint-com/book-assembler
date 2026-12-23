#include <stdlib.h>
#include <string.h>

#include "html_parser.h"
#include "memory.h"
#include "test_harness.h"

/* Define the opaque document type for the mock backend. */
struct lb_html_document {
    int magic;
};

#define MOCK_DOCUMENT_MAGIC 0x4C42444F

/*
 * The backend create callback receives no user context, so the mock records
 * lifecycle events in this test-local object. Production code has no such
 * global state.
 */
typedef struct mock_log {
    int creates;
    int destroys;
    int parses;
    int document_destroys;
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
                            const char *source_name, lb_html_document **out_document,
                            lb_error *error)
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

    document = lb_malloc(sizeof(*document), error);
    if (document == NULL) {
        return LB_ERR_ALLOC;
    }
    document->magic = MOCK_DOCUMENT_MAGIC;
    *out_document = document;
    return LB_OK;
}

static void mock_document_destroy(void *state, lb_html_document *document)
{
    (void)state;
    log_state.document_destroys++;
    if (document != NULL && document->magic == MOCK_DOCUMENT_MAGIC) {
        document->magic = 0;
    }
    free(document);
}

static const lb_html_parser_backend mock_backend = {
    "mock",
    mock_create,
    mock_destroy,
    mock_parse,
    mock_document_destroy
};

static const lb_html_parser_backend incomplete_backend = {
    "incomplete",
    mock_create,
    mock_destroy,
    NULL,
    mock_document_destroy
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

    LB_TEST_CHECK(&test, lb_html_parser_default_backend() == NULL);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_backend_name(NULL), "(none)") == 0);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_backend_name(&mock_backend), "mock") == 0);

    /* No production backend is linked yet: creation must fail honestly. */
    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(NULL, &parser, &error) == LB_ERR_UNSUPPORTED);
    LB_TEST_CHECK(&test, parser == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_UNSUPPORTED);
    LB_TEST_CHECK(&test, strstr(error.message, "no HTML5 parser backend") != NULL);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&incomplete_backend, &parser, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, parser == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&mock_backend, NULL, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);

    /* Successful create, two independent documents, and cleanup order. */
    error.code = LB_OK;
    LB_TEST_CHECK(&test, lb_html_parser_create(&mock_backend, &parser, &error) == LB_OK);
    LB_TEST_CHECK(&test, parser != NULL);
    LB_TEST_CHECK(&test, error.code == LB_OK);
    LB_TEST_CHECK(&test, log_state.creates == 1);
    if (parser != NULL) {
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, sizeof(input) - 1,
                                                  "unit.html", &document, &error) == LB_OK);
        LB_TEST_CHECK(&test, document != NULL);
        LB_TEST_CHECK(&test, document != NULL && document->magic == MOCK_DOCUMENT_MAGIC);
        LB_TEST_CHECK(&test, log_state.parses == 1);
        LB_TEST_CHECK(&test, log_state.last_input_length == sizeof(input) - 1);
        LB_TEST_CHECK(&test, strcmp(log_state.last_source, "unit.html") == 0);

        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "", 0, NULL, &second, &error) == LB_OK);
        LB_TEST_CHECK(&test, second != NULL);
        LB_TEST_CHECK(&test, document != second);
        LB_TEST_CHECK(&test, strcmp(log_state.last_source, "<input>") == 0);
        LB_TEST_CHECK(&test, log_state.last_input_length == 0);

        lb_html_document_destroy(parser, document);
        document = NULL;
        lb_html_document_destroy(parser, second);
        second = NULL;
        lb_html_document_destroy(parser, NULL);
        LB_TEST_CHECK(&test, log_state.document_destroys == 2);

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
        lb_html_document_destroy(parser, document);
        document = NULL;

        /* A backend claiming success without a document is caught. */
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, "omit", 4, "odd.html",
                                                  &document, &error) == LB_ERR_INTERNAL);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INTERNAL);
        LB_TEST_CHECK(&test, strstr(error.message, "without a document") != NULL);

        /* Invalid wrapper arguments. */
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(NULL, input, 1, "x", &document, &error) == LB_ERR_INVALID_ARGUMENT);
        LB_TEST_CHECK(&test, document == NULL);
        LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, NULL, 0, "x", &document, &error) == LB_ERR_INVALID_ARGUMENT);
        error.code = LB_OK;
        LB_TEST_CHECK(&test, lb_html_parser_parse(parser, input, 1, "x", NULL, &error) == LB_ERR_INVALID_ARGUMENT);

        lb_html_document_destroy(NULL, document);
        lb_html_parser_destroy(parser);
        parser = NULL;
        LB_TEST_CHECK(&test, log_state.destroys == 1);
    }

    /* Defensive NULL handling. */
    lb_html_document_destroy(NULL, NULL);
    lb_html_parser_destroy(NULL);
    LB_TEST_CHECK(&test, 1);

    return lb_test_end(&test);
}
