#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kernel_analyzer.h"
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

static int stream_contains(FILE *stream, const char *needle)
{
    char buffer[8192];
    size_t length;

    rewind(stream);
    length = fread(buffer, 1, sizeof(buffer) - 1, stream);
    buffer[length] = '\0';
    return strstr(buffer, needle) != NULL;
}

static void cleanup(const char *root)
{
    char path[1024];

    (void)snprintf(path, sizeof(path), "%s/include/sample.h", root);
    (void)remove(path);
    (void)snprintf(path, sizeof(path), "%s/include", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof(path), "%s/sample.c", root);
    (void)remove(path);
    (void)rmdir(root);
}

int main(void)
{
    lb_test test;
    lb_error error;
    char root[] = "/tmp/opencode/lbtest-kernel-XXXXXX";
    char include[1024];
    char sample[1024];
    char found_file[1024];
    lb_c_symbol_list symbols;
    FILE *stream;
    const char *sample_source =
        "#include <linux/foo.h>\n"
        "#define MAX_ITEMS 16\n"
        "struct task_info { int pid; };\n"
        "typedef unsigned long flags_t;\n"
        "static int helper(int value);\n"
        "static int helper(int value) { return value + MAX_ITEMS; }\n"
        "void caller(void) { char *s = \"helper MAX_ITEMS\"; /* helper */ helper(1); }\n";

    lb_test_begin(&test, "kernel_analyzer");
    lb_error_clear(&error);
    LB_TEST_CHECK(&test, mkdtemp(root) != NULL);
    (void)snprintf(include, sizeof(include), "%s/include", root);
    (void)snprintf(sample, sizeof(sample), "%s/sample.c", root);
    LB_TEST_CHECK(&test, mkdir(include, 0755) == 0);
    LB_TEST_CHECK(&test, write_file(root, "sample.c", sample_source) == 1);
    LB_TEST_CHECK(&test, write_file(include, "sample.h",
        "struct extra { int field; };\n#define EXTRA_FLAG 1\n") == 1);

    lb_c_symbol_list_init(&symbols);
    LB_TEST_CHECK(&test, lb_kernel_scan_file(sample, &symbols, &error) == LB_OK);
    LB_TEST_CHECK(&test, symbols.items.length >= 6);
    {
        int found_macro = 0, found_struct = 0, found_typedef = 0;
        int found_decl = 0, found_def = 0, found_caller = 0;
        size_t i;

        for (i = 0; i < symbols.items.length; i++) {
            const lb_c_symbol *symbol = lb_vector_at_const(&symbols.items, i);
            if (strcmp(symbol->name, "MAX_ITEMS") == 0
                && strcmp(symbol->kind, "macro") == 0 && symbol->line == 2) {
                found_macro++;
            }
            if (strcmp(symbol->name, "task_info") == 0
                && strcmp(symbol->kind, "struct") == 0 && symbol->line == 3) {
                found_struct++;
            }
            if (strcmp(symbol->name, "flags_t") == 0
                && strcmp(symbol->kind, "typedef") == 0 && symbol->line == 4) {
                found_typedef++;
            }
            if (strcmp(symbol->name, "helper") == 0
                && strcmp(symbol->kind, "declaration") == 0 && symbol->line == 5) {
                found_decl++;
            }
            if (strcmp(symbol->name, "helper") == 0
                && strcmp(symbol->kind, "function") == 0 && symbol->line == 6) {
                found_def++;
            }
            if (strcmp(symbol->name, "caller") == 0
                && strcmp(symbol->kind, "function") == 0 && symbol->line == 7) {
                found_caller++;
            }
        }
        LB_TEST_CHECK(&test, found_macro == 1);
        LB_TEST_CHECK(&test, found_struct == 1);
        LB_TEST_CHECK(&test, found_typedef == 1);
        LB_TEST_CHECK(&test, found_decl == 1);
        LB_TEST_CHECK(&test, found_def == 1);
        LB_TEST_CHECK(&test, found_caller == 1);
    }

    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_file(root, "sample.c", &symbols,
                                                    stream, &error) == LB_OK);
        LB_TEST_CHECK(&test, stream_contains(stream, "2\tmacro\tMAX_ITEMS\n"));
        LB_TEST_CHECK(&test, stream_contains(stream, "6\tfunction\thelper\n"));
        LB_TEST_CHECK(&test, !stream_contains(stream, "MAX_ITEMS  16"));
        (void)fclose(stream);
    }

    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_symbol(root, "helper", stream, &error)
                             == LB_OK);
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.c:5: declaration\n"));
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.c:6: function\n"));
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.c:7: reference\n"));
        (void)fclose(stream);
    }

    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_symbol(root, "MAX_ITEMS", stream, &error)
                             == LB_OK);
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.c:2: macro\n"));
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.c:6: reference\n"));
        LB_TEST_CHECK(&test, !stream_contains(stream, "sample.c:7:"));
        (void)fclose(stream);
    }

    /* Recursive scan reaches headers, too. */
    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_symbol(root, "extra", stream, &error)
                             == LB_OK);
        LB_TEST_CHECK(&test, stream_contains(stream, "sample.h:1: tag\n"));
        (void)fclose(stream);
    }

    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_symbol(root, "not_there", stream, &error)
                             == LB_ERR_NOT_FOUND);
        LB_TEST_CHECK(&test, lb_kernel_inspect_symbol(root, "9bad", stream, &error)
                             == LB_ERR_INVALID_ARGUMENT);
        LB_TEST_CHECK(&test, lb_kernel_inspect_file(root, "missing.c", &symbols,
                                                    stream, &error) == LB_ERR_NOT_FOUND);
        (void)fclose(stream);
    }
    LB_TEST_CHECK(&test, lb_kernel_scan_file("/no/such/file.c", &symbols, &error)
                         == LB_ERR_IO);
    LB_TEST_CHECK(&test, symbols.items.length == 0);

    /* Resolve and report an absolute file path. */
    (void)snprintf(found_file, sizeof(found_file), "%s/include/sample.h", root);
    stream = tmpfile();
    LB_TEST_CHECK(&test, stream != NULL);
    if (stream != NULL) {
        LB_TEST_CHECK(&test, lb_kernel_inspect_file(root, found_file, &symbols,
                                                    stream, &error) == LB_OK);
        LB_TEST_CHECK(&test, stream_contains(stream, "1\tstruct\textra\n"));
        LB_TEST_CHECK(&test, stream_contains(stream, "2\tmacro\tEXTRA_FLAG\n"));
        (void)fclose(stream);
    }

    lb_c_symbol_list_free(&symbols);
    LB_TEST_CHECK(&test, symbols.items.length == 0);
    cleanup(root);
    return lb_test_end(&test);
}
