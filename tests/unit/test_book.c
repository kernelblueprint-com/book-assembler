#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "chapter.h"
#include "test_harness.h"
#include "validation.h"

static int remove_tree(const char *path)
{
    struct stat info;

    if (lstat(path, &info) != 0) {
        return 0;
    }
    if (S_ISDIR(info.st_mode)) {
        DIR *dir = opendir(path);
        struct dirent *entry;

        if (dir == NULL) {
            return 0;
        }
        while ((entry = readdir(dir)) != NULL) {
            char child[1024];
            if (strcmp(entry->d_name, ".") == 0
                || strcmp(entry->d_name, "..") == 0) {
                continue;
            }
            (void)snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
            (void)remove_tree(child);
        }
        (void)closedir(dir);
        return rmdir(path) == 0;
    }
    return remove(path) == 0;
}

static int write_file(const char *directory, const char *name,
                      const char *content)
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

static int make_chapter(const char *book, const char *name, const char *content)
{
    char path[1024];

    (void)snprintf(path, sizeof(path), "%s/chapters", book);
    (void)mkdir(path, 0755);
    return write_file(path, name, content);
}

static int has_message(const lb_diagnostic_list *list, const char *needle)
{
    size_t i;

    for (i = 0; i < list->items.length; i++) {
        const lb_diagnostic *diagnostic = lb_vector_at_const(&list->items, i);
        if (diagnostic->message != NULL
            && strstr(diagnostic->message, needle) != NULL) {
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    lb_test test;
    lb_error error;
    lb_chapter_list list;
    lb_diagnostic_list diagnostics;
    char root[] = "/tmp/lbtest-book-XXXXXX";
    char book[1024];
    char other[1024];
    char empty[1024];
    const lb_chapter *chapter;
    size_t i;

    lb_test_begin(&test, "chapter");
    LB_TEST_CHECK(&test, mkdtemp(root) != NULL);
    lb_string_init(NULL);
    (void)snprintf(book, sizeof(book), "%s/valid", root);
    (void)snprintf(other, sizeof(other), "%s/invalid", root);
    (void)snprintf(empty, sizeof(empty), "%s/empty", root);
    LB_TEST_CHECK(&test, mkdir(book, 0755) == 0);
    LB_TEST_CHECK(&test, mkdir(other, 0755) == 0);
    LB_TEST_CHECK(&test, mkdir(empty, 0755) == 0);

    LB_TEST_CHECK(&test, make_chapter(book, "02-memory.html",
        "<!doctype html><html><body><article class=\"chapter\" id=\"memory\" "
        "data-chapter=\"2\" data-category=\"Memory\" data-complexity=\"2\" "
        "data-prerequisites=\"intro\">"
        "<h1>Memory <em>Management</em></h1>"
        "<p class=\"chapter-description\"> How   memory works. </p>"
        "<p id=\"s\">See <a href=\"#s\">this</a>.</p></article></body></html>") == 1);
    LB_TEST_CHECK(&test, make_chapter(book, "01-intro.html",
        "<article class=\"chapter\" id=\"intro\" data-chapter=\"1\" "
        "data-category=\"Foundations\" data-complexity=\"1\">"
        "<h1>Introduction</h1></article>") == 1);
    LB_TEST_CHECK(&test, make_chapter(book, "notes.txt", "ignored") == 1);
    LB_TEST_CHECK(&test, write_file(book, "index.html",
        "<!doctype html><html><body><main><h1>Welcome</h1></main></body></html>") == 1);

    lb_chapter_list_init(&list);
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, book, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 2);
    LB_TEST_CHECK(&test, list.index_document != NULL);
    LB_TEST_CHECK(&test, list.index_path != NULL
                         && strstr(list.index_path, "/valid/index.html") != NULL);
    LB_TEST_CHECK(&test, list.source_dir != NULL
                         && strstr(list.source_dir, "/valid") != NULL);

    chapter = lb_chapter_list_at(&list, 0);
    LB_TEST_CHECK(&test, chapter != NULL && strcmp(chapter->id, "intro") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && strcmp(chapter->filename, "01-intro.html") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && strcmp(chapter->title, "Introduction") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && chapter->description == NULL);
    LB_TEST_CHECK(&test, chapter != NULL && strcmp(chapter->url, "chapters/intro.html") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && chapter->article != NULL);
    LB_TEST_CHECK(&test, chapter != NULL
                         && strcmp(chapter->metadata.chapter_number, "1") == 0);

    chapter = lb_chapter_list_at(&list, 1);
    LB_TEST_CHECK(&test, chapter != NULL && strcmp(chapter->id, "memory") == 0);
    LB_TEST_CHECK(&test, chapter != NULL
                         && strcmp(chapter->title, "Memory Management") == 0);
    LB_TEST_CHECK(&test, chapter != NULL
                         && strcmp(chapter->description, "How memory works.") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && chapter->metadata.prerequisite_count == 1
                         && strcmp(chapter->metadata.prerequisites[0], "intro") == 0);
    LB_TEST_CHECK(&test, chapter != NULL && chapter->base_dir != NULL
                         && strstr(chapter->base_dir, "/valid/chapters") != NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_find(&list, "memory") != NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_find(&list, "nope") == NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_find_file(&list, "01-intro.html") != NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_find_file(&list, "intro") != NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_find_file(&list, "missing.html") == NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_at(&list, 2) == NULL);
    LB_TEST_CHECK(&test, lb_chapter_list_at(NULL, 0) == NULL);

    lb_diagnostic_list_init(&diagnostics);
    LB_TEST_CHECK(&test, lb_book_validate(&list, &diagnostics, &error) == LB_OK);
    /* No errors; the intro chapter has no description, which warns. */
    LB_TEST_CHECK(&test, diagnostics.error_count == 0
                         && diagnostics.warning_count == 1);
    LB_TEST_CHECK(&test, diagnostics.items.length == 1);
    LB_TEST_CHECK(&test, has_message(&diagnostics, "chapter-description"));

    /* Loading again replaces the previous contents without leaking. */
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, book, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 2);
    lb_chapter_list_free(&list);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 0);
    LB_TEST_CHECK(&test, list.index_document == NULL);

    /* Empty and missing chapter directories are reported honestly. */
    LB_TEST_CHECK(&test, make_chapter(empty, ".keep", "") == 1);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, empty, &error) == LB_ERR_NOT_FOUND);
    LB_TEST_CHECK(&test, error.code == LB_ERR_NOT_FOUND);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 0);
    (void)snprintf(book, sizeof(book), "%s/no-such-dir", root);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, book, &error) == LB_ERR_IO);
    LB_TEST_CHECK(&test, lb_chapter_list_load(NULL, empty, &error) == LB_ERR_INVALID_ARGUMENT);

    /* Invalid book: every problem is collected in one validation pass. */
    LB_TEST_CHECK(&test, make_chapter(other, "01-broken.html",
        "<article class=\"chapter\" id=\"Bad ID\" data-complexity=\"9\" "
        "data-prerequisites=\"missing,self-link\">"
        "<h1>Broken</h1><p id=\"dup\">a</p><p id=\"dup\">b</p>"
        "<a href=\"#nowhere\">bad</a></article>") == 1);
    LB_TEST_CHECK(&test, make_chapter(other, "02-self.html",
        "<article class=\"chapter\" id=\"self-link\" data-chapter=\"2\" "
        "data-category=\"Tests\" data-prerequisites=\"self-link\">"
        "<h1>Self</h1></article>") == 1);
    LB_TEST_CHECK(&test, make_chapter(other, "03-dup.html",
        "<article class=\"chapter\" id=\"self-link\" data-chapter=\"3\" "
        "data-category=\"Tests\"><h1>Again</h1></article>") == 1);
    LB_TEST_CHECK(&test, make_chapter(other, "04-noarticle.html",
        "<html><body><p>not a chapter</p></body></html>") == 1);
    LB_TEST_CHECK(&test, make_chapter(other, "05-notitle.html",
        "<article class=\"chapter\" id=\"no-title\" data-chapter=\"5\" "
        "data-category=\"Tests\"><p>no heading</p></article>") == 1);
    LB_TEST_CHECK(&test, lb_chapter_list_load(&list, other, &error) == LB_OK);
    LB_TEST_CHECK(&test, lb_chapter_list_count(&list) == 5);
    LB_TEST_CHECK(&test, lb_book_validate(&list, &diagnostics, &error) == LB_OK);
    LB_TEST_CHECK(&test, diagnostics.error_count >= 8);
    LB_TEST_CHECK(&test, has_message(&diagnostics, "missing <article"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "must use lowercase"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "missing data-chapter"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "missing data-category"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "data-complexity"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "prerequisite 'missing'"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "lists itself"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "duplicate chapter id"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "duplicate element id 'dup'"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "missing fragment '#nowhere'"));
    LB_TEST_CHECK(&test, has_message(&diagnostics, "no <h1> title"));
    for (i = 0; i < diagnostics.items.length; i++) {
        const lb_diagnostic *diagnostic = lb_vector_at_const(&diagnostics.items, i);
        LB_TEST_CHECK(&test, diagnostic->source != NULL
                             && diagnostic->message != NULL
                             && (diagnostic->severity == LB_DIAGNOSTIC_ERROR
                                 || diagnostic->severity
                                        == LB_DIAGNOSTIC_WARNING));
    }
    LB_TEST_CHECK(&test, lb_book_validate(NULL, &diagnostics, &error) == LB_ERR_INVALID_ARGUMENT);

    lb_diagnostic_list_free(&diagnostics);
    lb_chapter_list_free(&list);
    LB_TEST_CHECK(&test, remove_tree(root) == 1);
    return lb_test_end(&test);
}
