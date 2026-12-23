#ifndef LINUXBOOK_CONFIG_H
#define LINUXBOOK_CONFIG_H

#include <stdio.h>

#include "error.h"

/*
 * Book configuration.
 *
 * Configuration file syntax (UTF-8/ASCII text, one setting per line):
 *
 *   # comment line
 *   key = value
 *
 * - Leading and trailing ASCII whitespace around key and value is ignored.
 * - A line whose first non-whitespace byte is '#' is a comment.
 * - Inline comments are not recognized: '#' inside a value is literal data.
 * - Keys are lower-case and may appear at most once.
 * - Values must be non-empty. No quote processing is performed; quotes are
 *   literal characters.
 *
 * Supported keys and defaults:
 *   title              "Linux Internals"
 *   language           "en"
 *   source_dir         "book"   (directory holding book source documents)
 *   output_dir         "output" (directory for generated HTML)
 *   kernel_source_dir  unset    (optional Linux kernel source tree)
 *
 * Title and language are stored verbatim. Relative directory values are
 * resolved against the directory containing the configuration file and then
 * normalized lexically ('.' and '..' components are folded). The resolved
 * paths are absolute but are not required to exist yet.
 */

#define LB_CONFIG_DEFAULT_PATH "book/book.conf"

typedef struct lb_config {
    char *config_path;        /* absolute, normalized path of loaded file */
    char *title;
    char *language;
    char *source_dir;         /* absolute, normalized */
    char *output_dir;         /* absolute, normalized */
    char *kernel_source_dir;  /* absolute, normalized, or NULL when unset */
} lb_config;

/*
 * Initialize a config to the all-zero state. No allocation is performed.
 * Always call lb_config_free() on an initialized config, including after a
 * failed lb_config_load().
 */
void lb_config_init(lb_config *config);

/* Release every owned string and reset the struct to all-zero. */
void lb_config_free(lb_config *config);

/*
 * Load `path` into `config`, replacing any previous contents.
 *
 * On success `config` owns freshly allocated strings. On failure all
 * partially loaded state is released, `config` is left zeroed, and the
 * returned status is LB_ERR_CONFIG (bad syntax/value), LB_ERR_IO (cannot read
 * the file), or LB_ERR_ALLOC. Diagnostics include the configuration file
 * name and line number where applicable.
 */
lb_status lb_config_load(lb_config *config, const char *path, lb_error *error);

/*
 * Write the effective configuration in `key = value` form, in the same order
 * as the supported keys above. Unset optional values are printed as
 * "(unset)". Returns LB_ERR_IO if writing fails.
 */
lb_status lb_config_print(FILE *stream, const lb_config *config, lb_error *error);

#endif /* LINUXBOOK_CONFIG_H */
