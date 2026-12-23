#ifndef LINUXBOOK_KERNEL_ANALYZER_H
#define LINUXBOOK_KERNEL_ANALYZER_H

#include <stddef.h>
#include <stdio.h>

#include "error.h"
#include "vector.h"

/*
 * Lexical C kernel-source inspection.
 *
 * This is deliberately not a compiler: it tokenizes C translation units,
 * skipping comments, string/character literals, and preprocessor lines other
 * than #define. It recognizes macro names, struct/union/enum tags, typedef
 * names, and top-level function declarations and definitions. Results are
 * symbolic occurrences, not preprocessed or type-checked semantics.
 */

typedef struct lb_c_symbol {
    char *name;
    char *file;
    char *kind; /* "macro", "struct", "union", "enum", "typedef", "function", "declaration", "tag", "reference" */
    size_t line;
} lb_c_symbol;

typedef struct lb_c_symbol_list {
    lb_vector items; /* lb_c_symbol */
} lb_c_symbol_list;

void lb_c_symbol_list_init(lb_c_symbol_list *list);
void lb_c_symbol_list_free(lb_c_symbol_list *list);

/*
 * Extract documented symbol declarations from one C source/header file.
 * The output list is cleared first. Duplicate (name, kind) pairs in one file
 * are reported once, at their first line.
 */
lb_status lb_kernel_scan_file(const char *path, lb_c_symbol_list *out,
                              lb_error *error);

/*
 * Inspect one file inside `kernel_source_dir`. `path` may be absolute or
 * relative to the kernel source directory. Prints one line per symbol to
 * `stream`: line, kind, name.
 */
lb_status lb_kernel_inspect_file(const char *kernel_source_dir, const char *path,
                                 lb_c_symbol_list *symbols, FILE *stream,
                                 lb_error *error);

/*
 * Recursively scan .c and .h files under `kernel_source_dir` for occurrences
 * of `symbol` and print "file:line: kind" lines to `stream`. Returns
 * LB_ERR_NOT_FOUND if the symbol never occurs.
 */
lb_status lb_kernel_inspect_symbol(const char *kernel_source_dir,
                                   const char *symbol, FILE *stream,
                                   lb_error *error);

#endif /* LINUXBOOK_KERNEL_ANALYZER_H */
