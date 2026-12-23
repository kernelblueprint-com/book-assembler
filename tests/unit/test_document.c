#include <stdio.h>
#include <string.h>

#include "document.h"
#include "html_gumbo.h"
#include "html_parser.h"
#include "render.h"
#include "string.h"
#include "test_harness.h"

static lb_html_document *parse(const char *html, lb_error *error)
{
    lb_html_parser *parser = NULL;
    lb_html_document *document = NULL;

    if (lb_html_parser_create(NULL, &parser, error) != LB_OK) {
        return NULL;
    }
    if (lb_html_parser_parse(parser, html, strlen(html), "mem.html", &document,
                             error) != LB_OK) {
        document = NULL;
    }
    lb_html_parser_destroy(parser);
    return document;
}

int main(void)
{
    lb_test test;
    lb_error error;
    lb_html_parser *parser = NULL;
    lb_html_document *document;
    lb_node *article;
    lb_node *created;
    lb_node *child;
    lb_string text;
    lb_string serialized;
    const char *html =
        "<!doctype html><html><body>"
        "<article class=\"chapter feature\" id=\"intro\" Data-X=\"A &amp; B\">"
        "<h1>Hello <em>World</em></h1><p>Tom &amp; Jerry</p><br>"
        "<script>var x = '<p>';</script><!-- note --></article>"
        "</body></html>";

    lb_test_begin(&test, "document");
    lb_error_clear(&error);

    LB_TEST_CHECK(&test, lb_html_parser_default_backend() != NULL);
    LB_TEST_CHECK(&test, strcmp(lb_html_parser_default_backend()->name, "gumbo") == 0);
    LB_TEST_CHECK(&test, lb_html_gumbo_backend() == lb_html_parser_default_backend());
    LB_TEST_CHECK(&test, lb_html_parser_create(NULL, &parser, &error) == LB_OK);
    LB_TEST_CHECK(&test, parser != NULL);
    LB_TEST_CHECK(&test, lb_html_parser_parse(parser, html, strlen(html), NULL,
                                              &document, &error) == LB_OK);
    LB_TEST_CHECK(&test, document != NULL && document->root != NULL);
    LB_TEST_CHECK(&test, document->root->type == LB_NODE_DOCUMENT);
    LB_TEST_CHECK(&test, strcmp(document->source_name, "<input>") == 0);

    article = lb_node_find_first(document->root, "ARTICLE", "chapter");
    LB_TEST_CHECK(&test, article != NULL && article->type == LB_NODE_ELEMENT);
    LB_TEST_CHECK(&test, article != NULL
                         && strcmp(lb_node_get_attribute(article, "ID"), "intro") == 0);
    LB_TEST_CHECK(&test, article != NULL
                         && strcmp(lb_node_get_attribute(article, "data-x"), "A & B") == 0);
    LB_TEST_CHECK(&test, article != NULL && lb_node_has_class(article, "feature"));
    LB_TEST_CHECK(&test, article != NULL && !lb_node_has_class(article, "feat"));
    LB_TEST_CHECK(&test, article != NULL
                         && lb_node_find_first(article, "h1", NULL) != NULL);
    LB_TEST_CHECK(&test, lb_node_find_first(document->root, "missing", NULL) == NULL);

    lb_string_init(&text);
    LB_TEST_CHECK(&test, lb_node_text_content(article, &text, &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&text), "Hello WorldTom & Jerry") == 0);
    lb_string_free(&text);

    lb_string_init(&serialized);
    LB_TEST_CHECK(&test, lb_node_serialize(article, &serialized, &error) == LB_OK);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&serialized), "data-x=\"A &amp; B\"") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&serialized), "Tom &amp; Jerry") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&serialized), "<br>") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&serialized), "<!-- note -->") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&serialized), "var x = '<p>';") != NULL);
    lb_string_free(&serialized);

    /* Escape helpers cover quotes only in attribute mode. */
    lb_string_init(&serialized);
    LB_TEST_CHECK(&test, lb_html_escape_text(&serialized, "a<b>&\"c\"", &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&serialized), "a&lt;b&gt;&amp;\"c\"") == 0);
    lb_string_clear(&serialized);
    LB_TEST_CHECK(&test, lb_html_escape_attribute(&serialized, "a\"b'c", &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_string_cstr(&serialized), "a&quot;b&#39;c") == 0);
    lb_string_free(&serialized);

    lb_html_document_free(document);
    lb_html_parser_destroy(parser);

    /* Malformed input is repaired by the HTML5 tree builder. */
    document = parse("<p>one<p>two<ul><li>x</ul>", &error);
    LB_TEST_CHECK(&test, document != NULL);
    if (document != NULL) {
        lb_node *p = lb_node_find_first(document->root, "p", NULL);
        LB_TEST_CHECK(&test, p != NULL && p->next_sibling != NULL
                             && p->next_sibling->type == LB_NODE_ELEMENT
                             && strcmp(p->next_sibling->name, "p") == 0);
        LB_TEST_CHECK(&test, lb_node_find_first(document->root, "li", NULL) != NULL);
        lb_html_document_free(document);
    }

    /* Tree ownership API: appends reject attached nodes and free deeply. */
    created = lb_node_create_element("div", &error);
    LB_TEST_CHECK(&test, created != NULL);
    child = lb_node_create_text("child", 5, &error);
    LB_TEST_CHECK(&test, child != NULL);
    LB_TEST_CHECK(&test, lb_node_append_child(created, child, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_node_append_child(created, child, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_node_create_element("", &error) == NULL);
    LB_TEST_CHECK(&test, error.code == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, lb_node_set_attribute(created, "class", "a b", &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_node_set_attribute(created, "CLASS", "c", &error) == LB_OK);
    LB_TEST_CHECK(&test, strcmp(lb_node_get_attribute(created, "class"), "c") == 0);
    LB_TEST_CHECK(&test, created->attribute_count == 1);
    lb_node_free(created);

    /* Deep trees are freed iteratively. */
    created = lb_node_create_element("div", &error);
    {
        lb_node *cursor = created;
        int depth;
        for (depth = 0; depth < 20000; depth++) {
            lb_node *next = lb_node_create_element("span", &error);
            if (next == NULL || lb_node_append_child(cursor, next, &error) != LB_OK) {
                lb_node_free(next);
                break;
            }
            cursor = next;
        }
        LB_TEST_CHECK(&test, depth == 20000);
    }
    lb_node_free(created);

    return lb_test_end(&test);
}
