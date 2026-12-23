#include <string.h>

#include "chapter.h"
#include "document.h"
#include "html_parser.h"
#include "metadata.h"
#include "test_harness.h"

static lb_html_document *parse(const char *html, lb_error *error)
{
    lb_html_parser *parser = NULL;
    lb_html_document *document = NULL;

    if (lb_html_parser_create(NULL, &parser, error) != LB_OK) {
        return NULL;
    }
    (void)lb_html_parser_parse(parser, html, strlen(html), "meta.html", &document,
                               error);
    lb_html_parser_destroy(parser);
    return document;
}

int main(void)
{
    lb_test test;
    lb_error error;
    lb_html_document *document;
    const lb_node *article;
    lb_metadata metadata;
    lb_test_begin(&test, "metadata");
    lb_error_clear(&error);

    document = parse(
        "<article class=\"chapter\" id=\"memory\" data-chapter=\" 05 \" "
        "data-category=\" Memory \" data-kernel-symbol=\"kmalloc\" "
        "data-kernel-file=\"mm/slab.c\" data-kernel-version=\"6.8\" "
        "data-complexity=\"3\" "
        "data-prerequisites=\" 03-virtual-memory , 04-caching, , 03-virtual-memory \">"
        "<h1>Memory</h1></article>", &error);
    LB_TEST_CHECK(&test, document != NULL);
    article = lb_node_find_first_const(document->root, "article", "chapter");
    LB_TEST_CHECK(&test, article != NULL);

    lb_metadata_init(&metadata);
    LB_TEST_CHECK(&test, lb_metadata_extract(&metadata, article, &error) == LB_OK);
    LB_TEST_CHECK(&test, metadata.chapter_number != NULL
                         && strcmp(metadata.chapter_number, "05") == 0);
    LB_TEST_CHECK(&test, metadata.category != NULL
                         && strcmp(metadata.category, "Memory") == 0);
    LB_TEST_CHECK(&test, metadata.kernel_symbol != NULL
                         && strcmp(metadata.kernel_symbol, "kmalloc") == 0);
    LB_TEST_CHECK(&test, metadata.kernel_file != NULL
                         && strcmp(metadata.kernel_file, "mm/slab.c") == 0);
    LB_TEST_CHECK(&test, metadata.kernel_version != NULL
                         && strcmp(metadata.kernel_version, "6.8") == 0);
    LB_TEST_CHECK(&test, metadata.complexity != NULL
                         && strcmp(metadata.complexity, "3") == 0);
    LB_TEST_CHECK(&test, metadata.prerequisite_count == 3);
    LB_TEST_CHECK(&test, metadata.prerequisites != NULL
                         && strcmp(metadata.prerequisites[0], "03-virtual-memory") == 0);
    LB_TEST_CHECK(&test, metadata.prerequisites != NULL
                         && strcmp(metadata.prerequisites[1], "04-caching") == 0);
    LB_TEST_CHECK(&test, metadata.prerequisites != NULL
                         && strcmp(metadata.prerequisites[2], "03-virtual-memory") == 0);
    LB_TEST_CHECK(&test, metadata.prerequisite_text != NULL
                         && strcmp(metadata.prerequisite_text,
                                   "03-virtual-memory , 04-caching, , 03-virtual-memory") == 0);

    /* Re-extracting replaces all previous state. */
    LB_TEST_CHECK(&test, lb_metadata_extract(&metadata, NULL, &error) == LB_OK);
    LB_TEST_CHECK(&test, metadata.chapter_number == NULL);
    LB_TEST_CHECK(&test, metadata.prerequisite_count == 0);
    LB_TEST_CHECK(&test, metadata.prerequisites == NULL);

    /* Whitespace-only attribute values count as unset. */
    LB_TEST_CHECK(&test, lb_node_set_attribute(
        (lb_node *)article, "data-chapter", "   ", &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_metadata_extract(&metadata, article, &error) == LB_OK);
    LB_TEST_CHECK(&test, metadata.chapter_number == NULL);
    LB_TEST_CHECK(&test, metadata.category != NULL);

    /* Missing attributes and a missing node are accepted. */
    lb_metadata_free(&metadata);
    lb_metadata_init(&metadata);
    LB_TEST_CHECK(&test, lb_metadata_extract(&metadata, NULL, &error) == LB_OK);
    LB_TEST_CHECK(&test, metadata.category == NULL);
    LB_TEST_CHECK(&test, lb_metadata_extract(NULL, NULL, &error) == LB_ERR_INVALID_ARGUMENT);

    lb_metadata_free(&metadata);
    LB_TEST_CHECK(&test, metadata.category == NULL);
    lb_html_document_free(document);
    return lb_test_end(&test);
}
