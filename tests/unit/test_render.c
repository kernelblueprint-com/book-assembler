#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "chapter.h"
#include "config.h"
#include "render.h"
#include "test_harness.h"

static int write_file(const char *directory, const char *name, const char *content)
{
    char path[1024];
    FILE *file;
    size_t length = strlen(content);

    (void)snprintf(path, sizeof(path), "%s/%s", directory, name);
    file = fopen(path, "wb");
    if (file == NULL) {
        return 0;
    }
    if (fwrite(content, 1, length, file) != length) {
        (void)fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static int file_contains(const char *path, const char *needle)
{
    FILE *file = fopen(path, "rb");
    char buffer[16384];
    size_t length;

    if (file == NULL) {
        return 0;
    }
    length = fread(buffer, 1, sizeof(buffer) - 1, file);
    buffer[length] = '\0';
    (void)fclose(file);
    return strstr(buffer, needle) != NULL;
}

static void cleanup(const char *root)
{
    char path[4096];

    (void)snprintf(path, sizeof(path), "%s/out/chapters/alpha.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out/chapters/beta.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out/chapters", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/out/assets/css/main.css", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out/assets/css", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/out/assets", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/out/index.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out/toc.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out/search-index.tsv", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/out", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/book/chapters/02-beta.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/book/chapters/01-alpha.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/book/chapters", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/book/index.html", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/book", root);
    (void)rmdir(path);
    (void)rmdir(root);
}

int main(void)
{
    lb_test test;
    lb_error error;
    char root[] = "/tmp/opencode/lbtest-render-XXXXXX";
    char book[1024];
    char chapters[2048];
    char out[2048];
    char path[4096];
    char title[] = "Test <Book> & More";
    char language[] = "en";
    lb_config config;
    lb_chapter_list list;
    lb_string page;
    FILE *stream;
    char toc[1024];
    size_t chapters_written = 0;

    lb_test_begin(&test, "render");
    LB_TEST_CHECK(&test, mkdtemp(root) != NULL);
    (void)snprintf(book, sizeof(book), "%s/book", root);
    (void)snprintf(chapters, sizeof(chapters), "%s/chapters", book);
    (void)snprintf(out, sizeof(out), "%s/out", root);
    LB_TEST_CHECK(&test, mkdir(book, 0755) == 0);
    LB_TEST_CHECK(&test, mkdir(chapters, 0755) == 0);
    LB_TEST_CHECK(&test, write_file(book, "index.html",
        "<!doctype html><html><body><main><h1>Home &amp; away</h1>"
        "<p>Intro paragraph.</p><script>bad()</script></main></body></html>") == 1);
    LB_TEST_CHECK(&test, write_file(chapters, "01-alpha.html",
        "<article class=\"chapter\" id=\"alpha\" data-chapter=\"1\" "
        "data-category=\"Basics\" data-complexity=\"1\">"
        "<h1>Memory &lt;basics&gt;</h1>"
        "<p class=\"chapter-description\">First &amp; foremost.</p>"
        "<pre><code>if (a &lt; b) { return; }</code></pre>"
        "<img src=\"x.png\" alt=\"a &quot;quote&quot;\"></article>") == 1);
    LB_TEST_CHECK(&test, write_file(chapters, "02-beta.html",
        "<article class=\"chapter\" id=\"beta\" data-chapter=\"2\" "
        "data-category=\"Advanced\" data-complexity=\"4\">"
        "<h1>Beta</h1></article>") == 1);

    memset(&config, 0, sizeof(config));
    config.title = title;
    config.language = language;
    config.source_dir = book;
    config.output_dir = out;

    lb_chapter_list_init(&list);
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, book, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 2);

    lb_string_init(&page);
    LB_TEST_CHECK(&test, lb_render_toc_page(&list, &config, &page, &error) == LB_OK);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "Memory &lt;basics&gt;") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "Test &lt;Book&gt; &amp; More") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "chapters/alpha.html") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "toc-category") != NULL);

    LB_TEST_CHECK(&test, lb_render_chapter_page(&list, lb_chapter_list_at(&list, 0),
                                                &config, &page, &error) == LB_OK);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "<!DOCTYPE html>") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "<title>Memory &lt;basics&gt; — Test &lt;Book&gt; &amp; More</title>") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "href=\"../assets/css/main.css\"") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "&lt;pre&gt;") == NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "<pre><code>if (a &lt; b) { return; }</code></pre>") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "alt=\"a &quot;quote&quot;\"") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "next-chapter") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "previous-chapter") == NULL);

    LB_TEST_CHECK(&test, lb_render_index_page(&list, &config, &page, &error) == LB_OK);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "<h1>Home &amp; away</h1>") != NULL);
    LB_TEST_CHECK(&test, strstr(lb_string_cstr(&page), "Intro paragraph.") != NULL);

    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        size_t length;
        LB_TEST_CHECK(&test, lb_render_toc_text(&list, stream, &error) == LB_OK);
        rewind(stream);
        length = fread(toc, 1, sizeof(toc) - 1, stream);
        toc[length] = '\0';
        LB_TEST_CHECK(&test, strstr(toc, "1  Memory <basics>  [Basics]  alpha") != NULL);
        LB_TEST_CHECK(&test, strstr(toc, "2  Beta  [Advanced]  beta") != NULL);
        (void)fclose(stream);
    }
    LB_TEST_CHECK(&test, lb_render_toc_text(NULL, stdout, &error) == LB_ERR_INVALID_ARGUMENT);

    LB_TEST_CHECK(&test, lb_book_build(&config, &list, &chapters_written, &error) == LB_OK);
    LB_TEST_CHECK(&test, chapters_written == 2);
    (void)snprintf(path, sizeof(path), "%s/index.html", out);
    LB_TEST_CHECK(&test, file_contains(path, "Home &amp; away"));
    (void)snprintf(path, sizeof(path), "%s/toc.html", out);
    LB_TEST_CHECK(&test, file_contains(path, "chapters/alpha.html"));
    (void)snprintf(path, sizeof(path), "%s/chapters/alpha.html", out);
    LB_TEST_CHECK(&test, file_contains(path, "Memory &lt;basics&gt;"));
    LB_TEST_CHECK(&test, file_contains(path, "href=\"../chapters/beta.html\""));
    (void)snprintf(path, sizeof(path), "%s/chapters/beta.html", out);
    LB_TEST_CHECK(&test, file_contains(path, "href=\"../chapters/alpha.html\""));
    (void)snprintf(path, sizeof(path), "%s/assets/css/main.css", out);
    LB_TEST_CHECK(&test, file_contains(path, "@media print"));
    (void)snprintf(path, sizeof(path), "%s/search-index.tsv", out);
    LB_TEST_CHECK(&test, file_contains(path, "# linuxbook-search-index 1"));
    LB_TEST_CHECK(&test, file_contains(path, "C\talpha\tMemory <basics>\tchapters/alpha.html"));
    LB_TEST_CHECK(&test, lb_book_build(NULL, &list, NULL, &error) == LB_ERR_INVALID_ARGUMENT);

    lb_string_free(&page);
    lb_chapter_list_free(&list);
    cleanup(root);
    return lb_test_end(&test);
}
