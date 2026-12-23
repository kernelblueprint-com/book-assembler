#ifndef LINUXBOOK_METADATA_H
#define LINUXBOOK_METADATA_H

#include <stddef.h>

#include "error.h"
#include "document.h"

/*
 * Chapter metadata carried by <article class="chapter"> data-* attributes:
 *
 *   data-chapter           chapter number/label (required by validation)
 *   data-category          subject category   (required by validation)
 *   data-kernel-symbol     related kernel symbol
 *   data-kernel-file       related kernel source file
 *   data-kernel-version    kernel version the details apply to
 *   data-complexity        1..5 (validated)
 *   data-prerequisites     comma-separated chapter ids (validated)
 *
 * The metadata object owns all of its strings. Missing attributes are NULL;
 * empty attribute values are treated as unset. lb_metadata_extract() leaves
 * the object empty when it fails.
 */

typedef struct lb_metadata {
    char *chapter_number;
    char *category;
    char *kernel_symbol;
    char *kernel_file;
    char *kernel_version;
    char *complexity;
    char *prerequisite_text;    /* trimmed original list, or NULL */
    char **prerequisites;       /* owned array of owned trimmed ids */
    size_t prerequisite_count;
} lb_metadata;

/* Zero-initialize metadata. */
void lb_metadata_init(lb_metadata *metadata);

/* Release every owned string and zero the struct. */
void lb_metadata_free(lb_metadata *metadata);

/*
 * Extract metadata from `article` (normally the chapter's <article> element).
 * `article` may be any node; missing attributes simply remain unset.
 */
lb_status lb_metadata_extract(lb_metadata *metadata, const lb_node *article,
                              lb_error *error);

#endif /* LINUXBOOK_METADATA_H */
