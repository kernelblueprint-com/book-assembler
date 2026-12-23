#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "chapter.h"
#include "config.h"
#include "document.h"
#include "file.h"
#include "html_parser.h"
#include "render.h"
#include "search.h"
#include "string.h"
#include "test_harness.h"
#include "validation.h"

/* Regression tests for the 2026-12-23 audit round. */

static int write_text(const char *path, const char *content)
{
    FILE *file = fopen(path, "wb");
    size_t length = strlen(content);
    int ok;
    if (file == NULL) {
        return 0;
    }
    ok = fwrite(content, 1, length, file) == length;
    return fclose(file) == 0 && ok;
}

int main(void)
{
    lb_test test;
    lb_error error;
    char root[] = "/tmp/lbtest-audit-XXXXXX";
    char path[1024];
    char target[1024];

    lb_test_begin(&test, "audit");
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, mkdtemp(root) != NULL);

    /* Markup names cannot break out of a tag. */
    LB_TEST_CHECK(&test, lb_node_create_element("div onmouseover=x", &error)
                             == NULL);
    LB_TEST_CHECK(&test, lb_node_create_element("div>", &error) == NULL);
    {
        lb_node *node = lb_node_create_element("div", &error);
        LB_TEST_CHECK(&test, node != NULL);
        LB_TEST_CHECK(&test,
                      lb_node_set_attribute(node, "x\" onclick=\"y", "v",
                                            &error)
                          == LB_ERR_INVALID_ARGUMENT);
        LB_TEST_CHECK(&test,
                      lb_node_set_attribute(node, "data-ok", "v", &error)
                          == LB_OK);
        lb_node_free(node);
    }

    /* Appending an ancestor (cycle) is refused; freeing a linked subtree
     * unlinks it instead of leaving dangling pointers. */
    {
        lb_node *parent = lb_node_create_element("div", &error);
        lb_node *child = lb_node_create_element("span", &error);
        lb_node *sibling = lb_node_create_element("p", &error);
        LB_TEST_CHECK(&test, lb_node_append_child(parent, child, &error)
                                 == LB_OK);
        LB_TEST_CHECK(&test, lb_node_append_child(parent, sibling, &error)
                                 == LB_OK);
        LB_TEST_CHECK(&test, lb_node_append_child(child, parent, &error)
                                 == LB_ERR_INVALID_ARGUMENT);
        lb_node_free(child);
        LB_TEST_CHECK(&test, parent->first_child == sibling);
        LB_TEST_CHECK(&test, parent->last_child == sibling);
        lb_node_free(parent);
    }

    /* Comment and raw-text content cannot terminate their element early. */
    {
        lb_node *comment = lb_node_create_comment("x --> <script>bad</script>",
                                                  26, &error);
        lb_node *script = lb_node_create_element("script", &error);
        lb_node *text = lb_node_create_text("a</script><b>c", 15, &error);
        lb_string out;
        lb_string_init(&out);
        LB_TEST_CHECK(&test, lb_node_serialize(comment, &out, &error) == LB_OK);
        LB_TEST_CHECK(&test, strstr(lb_string_cstr(&out), "--> <script>")
                                 == NULL);
        lb_string_clear(&out);
        LB_TEST_CHECK(&test, lb_node_append_child(script, text, &error)
                                 == LB_OK);
        LB_TEST_CHECK(&test, lb_node_serialize(script, &out, &error) == LB_OK);
        LB_TEST_CHECK(&test, strstr(lb_string_cstr(&out), "<\\/script>")
                                 != NULL);
        lb_string_free(&out);
        lb_node_free(comment);
        lb_node_free(script);
    }

    /* Deeply nested markup: parse, find, text, serialize, validate and
     * index without recursion (stack exhaustion). */
    {
        lb_string html;
        lb_html_parser *parser = NULL;
        lb_html_document *document = NULL;
        lb_string serialized;
        lb_string text;
        int depth;

        lb_string_init(&html);
        (void)lb_string_append(&html,
                               "<article class=\"chapter\" id=\"deep\" "
                               "data-chapter=\"1\" data-category=\"T\">"
                               "<h1>Deep</h1>",
                               &error);
        for (depth = 0; depth < 20000; depth++) {
            (void)lb_string_append(&html, "<div>", &error);
        }
        (void)lb_string_append(&html, "bottom word", &error);
        for (depth = 0; depth < 20000; depth++) {
            (void)lb_string_append(&html, "</div>", &error);
        }
        (void)lb_string_append(&html, "</article>", &error);

        LB_TEST_CHECK(&test,
                      lb_html_parser_create(NULL, &parser, &error) == LB_OK);
        LB_TEST_CHECK(&test,
                      lb_html_parser_parse(parser, lb_string_cstr(&html),
                                           lb_string_length(&html),
                                           "deep.html", &document, &error)
                          == LB_OK);
        LB_TEST_CHECK(&test, document != NULL);
        LB_TEST_CHECK(&test,
                      lb_node_find_first(document->root, "article", "chapter")
                          != NULL);
        lb_string_init(&text);
        LB_TEST_CHECK(&test,
                      lb_node_text_content(document->root, &text, &error)
                          == LB_OK);
        LB_TEST_CHECK(&test, strstr(lb_string_cstr(&text), "bottom word")
                                 != NULL);
        lb_string_free(&text);
        lb_string_init(&serialized);
        LB_TEST_CHECK(&test,
                      lb_node_serialize(document->root, &serialized, &error)
                          == LB_OK);
        LB_TEST_CHECK(&test, lb_string_length(&serialized) > 100000);
        lb_string_free(&serialized);
        lb_html_document_free(document);
        lb_html_parser_destroy(parser);
        lb_string_free(&html);
    }

    /* Atomic writes replace a symlink instead of following it, and leave an
     * unchanged file's mtime alone. */
    {
        struct stat before;
        struct stat after;

        (void)snprintf(target, sizeof(target), "%s/victim.txt", root);
        (void)snprintf(path, sizeof(path), "%s/link.txt", root);
        LB_TEST_CHECK(&test, write_text(target, "original"));
        LB_TEST_CHECK(&test, symlink(target, path) == 0);
        LB_TEST_CHECK(&test,
                      lb_file_write_all(path, "replaced", 8, &error) == LB_OK);
        {
            char *data = NULL;
            size_t length = 0;
            LB_TEST_CHECK(&test,
                          lb_file_read_all(target, &data, &length, &error)
                              == LB_OK);
            LB_TEST_CHECK(&test, data != NULL && strcmp(data, "original") == 0);
            free(data);
            data = NULL;
            LB_TEST_CHECK(&test,
                          lb_file_read_all(path, &data, &length, &error)
                              == LB_OK);
            LB_TEST_CHECK(&test, data != NULL && strcmp(data, "replaced") == 0);
            free(data);
        }
        LB_TEST_CHECK(&test, stat(path, &before) == 0);
        LB_TEST_CHECK(&test,
                      lb_file_write_all(path, "replaced", 8, &error) == LB_OK);
        LB_TEST_CHECK(&test, stat(path, &after) == 0);
        LB_TEST_CHECK(&test, before.st_mtime == after.st_mtime
                                 && before.st_ino == after.st_ino);
        /* Symlinked reads are refused. */
        (void)snprintf(path, sizeof(path), "%s/readlink.txt", root);
        LB_TEST_CHECK(&test, symlink(target, path) == 0);
        {
            char *data = NULL;
            size_t length = 0;
            int is_regular = 1;
            LB_TEST_CHECK(&test,
                          lb_file_read_all(path, &data, &length, &error)
                              != LB_OK);
            LB_TEST_CHECK(&test,
                          lb_file_is_regular(path, &is_regular, &error)
                              == LB_OK);
            LB_TEST_CHECK(&test, is_regular == 0);
        }
    }

    /* Build refuses a traversal chapter id even without prior validation. */
    {
        char book[1024];
        char chapters[2048];
        char chapter_path[3072];
        char conf_path[2048];
        lb_config config;
        lb_chapter_list list;

        (void)snprintf(book, sizeof(book), "%s/book", root);
        (void)snprintf(chapters, sizeof(chapters), "%s/chapters", book);
        (void)snprintf(chapter_path, sizeof(chapter_path), "%s/01-evil.html",
                       chapters);
        (void)snprintf(conf_path, sizeof(conf_path), "%s/book.conf", book);
        LB_TEST_CHECK(&test, mkdir(book, 0755) == 0);
        LB_TEST_CHECK(&test, mkdir(chapters, 0755) == 0);
        LB_TEST_CHECK(&test,
                      write_text(chapter_path,
                                 "<article class=\"chapter\" "
                                 "id=\"../../evil\" data-chapter=\"1\" "
                                 "data-category=\"T\"><h1>Evil</h1>"
                                 "</article>"));
        LB_TEST_CHECK(&test,
                      write_text(conf_path,
                                 "source_dir = .\noutput_dir = ../out\n"));
        lb_config_init(&config);
        LB_TEST_CHECK(&test, lb_config_load(&config, conf_path, &error)
                                 == LB_OK);
        lb_chapter_list_init(&list);
        LB_TEST_CHECK(&test,
                      lb_chapter_list_load(&list, config.source_dir, &error)
                          == LB_OK);
        LB_TEST_CHECK(&test,
                      lb_book_build(&config, &list, NULL, &error)
                          == LB_ERR_PARSE);
        (void)snprintf(path, sizeof(path), "%s/evil.html", root);
        LB_TEST_CHECK(&test, access(path, F_OK) != 0);
        lb_chapter_list_free(&list);
        lb_config_free(&config);
    }

    /* Strict search-index parsing. */
    {
        lb_search_index index;
        lb_search_index_init(&index);
        (void)snprintf(path, sizeof(path), "%s/bad.tsv", root);

        LB_TEST_CHECK(&test, write_text(path,
                                        "# linuxbook-search-index 1 junk\n"
                                        "C\tintro\tIntro\tchapters/intro.html\n"));
        LB_TEST_CHECK(&test, lb_search_index_read(path, &index, &error)
                                 == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, write_text(path,
                                        "# linuxbook-search-index 1\n"
                                        "Cjunk\tintro\tIntro\tu\n"));
        LB_TEST_CHECK(&test, lb_search_index_read(path, &index, &error)
                                 == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, write_text(path,
                                        "# linuxbook-search-index 1\n"
                                        "C\tintro\tIntro\tu\n"
                                        "T\tmemory\tintro\t-1\n"));
        LB_TEST_CHECK(&test, lb_search_index_read(path, &index, &error)
                                 == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, write_text(path,
                                        "# linuxbook-search-index 1\n"
                                        "C\tintro\tIntro\tu\n"
                                        "C\tintro\tAgain\tu\n"));
        LB_TEST_CHECK(&test, lb_search_index_read(path, &index, &error)
                                 == LB_ERR_PARSE);
        LB_TEST_CHECK(&test, write_text(path,
                                        "# linuxbook-search-index 1\n"
                                        "C\tintro\tIntro\tchapters/intro.html\n"
                                        "T\tmemory\tintro\t3\n"));
        LB_TEST_CHECK(&test, lb_search_index_read(path, &index, &error)
                                 == LB_OK);
        lb_search_index_free(&index);
    }

    /* Validation: prerequisite cycle is an error; unsafe markup warns. */
    {
        char book[1024];
        char chapters[2048];
        char chapter_path[3072];
        lb_chapter_list list;
        lb_diagnostic_list diagnostics;

        (void)snprintf(book, sizeof(book), "%s/cycle", root);
        (void)snprintf(chapters, sizeof(chapters), "%s/chapters", book);
        LB_TEST_CHECK(&test, mkdir(book, 0755) == 0);
        LB_TEST_CHECK(&test, mkdir(chapters, 0755) == 0);
        (void)snprintf(chapter_path, sizeof(chapter_path), "%s/01-a.html",
                       chapters);
        LB_TEST_CHECK(&test,
                      write_text(chapter_path,
                                 "<article class=\"chapter\" id=\"a\" "
                                 "data-chapter=\"1\" data-category=\"T\" "
                                 "data-prerequisites=\"b\"><h1>A</h1>"
                                 "<p class=\"chapter-description\">a</p>"
                                 "<a href=\"javascript:bad()\" "
                                 "onclick=\"x()\">x</a><img src=\"i.png\">"
                                 "</article>"));
        (void)snprintf(chapter_path, sizeof(chapter_path), "%s/02-b.html",
                       chapters);
        LB_TEST_CHECK(&test,
                      write_text(chapter_path,
                                 "<article class=\"chapter\" id=\"b\" "
                                 "data-chapter=\"2\" data-category=\"T\" "
                                 "data-prerequisites=\"a\"><h1>B</h1>"
                                 "<p class=\"chapter-description\">b</p>"
                                 "<a href=\"a.html#missing\">cross</a>"
                                 "</article>"));
        lb_chapter_list_init(&list);
        LB_TEST_CHECK(&test, lb_chapter_list_load(&list, book, &error)
                                 == LB_OK);
        lb_diagnostic_list_init(&diagnostics);
        LB_TEST_CHECK(&test, lb_book_validate(&list, &diagnostics, &error)
                                 == LB_OK);
        LB_TEST_CHECK(&test, diagnostics.error_count >= 2);
        LB_TEST_CHECK(&test, diagnostics.warning_count >= 3);
        lb_diagnostic_list_free(&diagnostics);
        lb_chapter_list_free(&list);
    }

    return lb_test_end(&test);
}
