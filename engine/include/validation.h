#ifndef LINUXBOOK_VALIDATION_H
#define LINUXBOOK_VALIDATION_H

#include <stddef.h>

#include "chapter.h"
#include "error.h"
#include "vector.h"

/*
 * Book validation diagnostics.
 *
 * A diagnostic list owns every lb_diagnostic in it. Each diagnostic owns its
 * source label and message. Errors make a book invalid; warnings do not.
 */

typedef enum lb_diagnostic_severity {
    LB_DIAGNOSTIC_ERROR = 0,
    LB_DIAGNOSTIC_WARNING
} lb_diagnostic_severity;

typedef struct lb_diagnostic {
    lb_diagnostic_severity severity;
    char *source;   /* file name or label, owned */
    char *message;  /* human-readable detail, owned */
} lb_diagnostic;

typedef struct lb_diagnostic_list {
    lb_vector items; /* lb_diagnostic */
    size_t error_count;
    size_t warning_count;
} lb_diagnostic_list;

void lb_diagnostic_list_init(lb_diagnostic_list *list);
void lb_diagnostic_list_free(lb_diagnostic_list *list);

/* Add a diagnostic. `format` is printf-style. */
lb_status lb_diagnostic_list_add(lb_diagnostic_list *list,
                                 lb_diagnostic_severity severity,
                                 const char *source, lb_error *error,
                                 const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 5, 6)))
#endif
    ;

/*
 * Validate the entire loaded book:
 *   - every chapter has an <article class="chapter"> with a valid, unique id,
 *     a non-empty title, data-chapter, and data-category;
 *   - data-complexity, when present, is an integer from 1 through 5;
 *   - data-prerequisites name existing chapters and never the chapter itself;
 *   - element ids are unique within each document;
 *   - href="#fragment" links resolve inside the same document.
 *
 * All problems are collected in `diagnostics`; only an allocation failure
 * returns a non-LB_OK status. `diagnostics` is cleared first.
 */
lb_status lb_book_validate(const lb_chapter_list *list,
                           lb_diagnostic_list *diagnostics, lb_error *error);

#endif /* LINUXBOOK_VALIDATION_H */
