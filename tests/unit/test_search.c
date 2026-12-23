#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "chapter.h"
#include "search.h"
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

static void cleanup(const char *root)
{
    char path[1024];
    int i;

    for (i = 0; i < 2; i++) {
        (void)snprintf(path, sizeof(path), "%s/chapters/%s", root,
                       i == 0 ? "01-a.html" : "02-b.html");
        (void)remove(path);
    }
    (void)snprintf(path, sizeof(path), "%s/chapters", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/index.tsv", root);
    (void)remove(path);
    (void)rmdir(root);
}

static int query(lb_search_index *index, const char *text, char *out,
                 size_t out_size)
{
    FILE *stream = tmpfile();
    size_t length;

    if (stream == NULL) {
        return 0;
    }
    if (lb_search_query(index, text, stream, NULL) != LB_OK) {
        (void)fclose(stream);
        return 0;
    }
    rewind(stream);
    length = fread(out, 1, out_size - 1, stream);
    out[length] = '\0';
    (void)fclose(stream);
    return 1;
}

int main(void)
{
    lb_test test;
    lb_error error;
    char root[] = "/tmp/opencode/lbtest-search-XXXXXX";
    char chapters[1024];
    char index_path[1024];
    char out[512];
    lb_chapter_list list;
    lb_search_index index;
    lb_search_index loaded;

    lb_test_begin(&test, "search");
    LB_TEST_CHECK(&test, mkdtemp(root) != NULL);
    (void)snprintf(chapters, sizeof(chapters), "%s/chapters", root);
    (void)snprintf(index_path, sizeof(index_path), "%s/index.tsv", root);
    LB_TEST_CHECK(&test, mkdir(chapters, 0755) == 0);
    LB_TEST_CHECK(&test, write_file(chapters, "01-a.html",
        "<article class=\"chapter\" id=\"alpha\" data-chapter=\"1\" "
        "data-category=\"Memory\"><h1>Alpha</h1>"
        "<p>Memory management and virtual memory.</p>"
        "<script>memory scriptword</script></article>") == 1);
    LB_TEST_CHECK(&test, write_file(chapters, "02-b.html",
        "<article class=\"chapter\" id=\"beta\" data-chapter=\"2\" "
        "data-category=\"Memory\"><h1>Beta</h1>"
        "<p>Memory barriers.</p></article>") == 1);

    lb_chapter_list_init(&list);
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, root, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 2);

    lb_search_index_init(&index);
    LB_TEST_CHECK(&test, lb_search_index_build(&list, &index, &error) == LB_OK);
    LB_TEST_CHECK(&test, index.chapters.length == 2);
    LB_TEST_CHECK(&test, index.postings.length > 0);
    LB_TEST_CHECK(&test, lb_search_index_build(NULL, &index, &error) == LB_ERR_INVALID_ARGUMENT);
    LB_TEST_CHECK(&test, index.chapters.length == 0);

    LB_TEST_CHECK(&test, lb_search_index_build(&list, &index, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_search_index_write(&index, index_path, &error) == LB_OK);

    LB_TEST_CHECK(&test, query(&index, "memory", out, sizeof(out)) == 1);
    LB_TEST_CHECK(&test, strstr(out, "alpha\tAlpha\t2\tchapters/alpha.html") != NULL);
    LB_TEST_CHECK(&test, strstr(out, "beta\tBeta\t1\tchapters/beta.html") != NULL);
    LB_TEST_CHECK(&test, strstr(out, "alpha") < strstr(out, "beta"));
    LB_TEST_CHECK(&test, query(&index, "MEMORY virtual", out, sizeof(out)) == 1);
    LB_TEST_CHECK(&test, strstr(out, "alpha") != NULL && strstr(out, "beta") == NULL);
    LB_TEST_CHECK(&test, query(&index, "memo", out, sizeof(out)) == 1);
    LB_TEST_CHECK(&test, strstr(out, "alpha") != NULL && strstr(out, "beta") != NULL);
    LB_TEST_CHECK(&test, query(&index, "scriptword", out, sizeof(out)) == 0);
    LB_TEST_CHECK(&test, query(&index, "no-such-term", out, sizeof(out)) == 0);
    LB_TEST_CHECK(&test, query(&index, "the", out, sizeof(out)) == 0);

    /* Persist/reload round trip. */
    lb_search_index_init(&loaded);
    LB_TEST_CHECK(&test, lb_search_index_read(index_path, &loaded, &error) == LB_OK);
    LB_TEST_CHECK(&test, loaded.chapters.length == index.chapters.length);
    LB_TEST_CHECK(&test, loaded.postings.length == index.postings.length);
    LB_TEST_CHECK(&test, query(&loaded, "memory", out, sizeof(out)) == 1);
    LB_TEST_CHECK(&test, strstr(out, "alpha\tAlpha\t2\tchapters/alpha.html") != NULL);
    LB_TEST_CHECK(&test, query(&loaded, "memo", out, sizeof(out)) == 1);
    LB_TEST_CHECK(&test, query(&loaded, "", out, sizeof(out)) == 0);
    lb_search_index_free(&loaded);
    LB_TEST_CHECK(&test, loaded.chapters.length == 0);

    LB_TEST_CHECK(&test, lb_search_index_read("/no/such/index.tsv", &loaded, &error)
                         == LB_ERR_NOT_FOUND);
    LB_TEST_CHECK(&test, write_file(root, "bad.tsv", "not an index\n") == 1);
    {
        char bad[1024];
        (void)snprintf(bad, sizeof(bad), "%s/bad.tsv", root);
        LB_TEST_CHECK(&test, lb_search_index_read(bad, &loaded, &error) == LB_ERR_PARSE);
        (void)remove(bad);
    }

    lb_search_index_free(&index);
    lb_search_index_free(&loaded);
    lb_chapter_list_free(&list);
    cleanup(root);
    return lb_test_end(&test);
}
