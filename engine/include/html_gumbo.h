#ifndef LINUXBOOK_HTML_GUMBO_H
#define LINUXBOOK_HTML_GUMBO_H

#include "html_parser.h"

/*
 * Gumbo HTML5 backend (vendored third_party/gumbo, Apache-2.0).
 * Returns a statically owned backend descriptor; never free the result.
 */
const lb_html_parser_backend *lb_html_gumbo_backend(void);

#endif /* LINUXBOOK_HTML_GUMBO_H */
