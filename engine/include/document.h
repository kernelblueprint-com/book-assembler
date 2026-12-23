#ifndef LINUXBOOK_DOCUMENT_H
#define LINUXBOOK_DOCUMENT_H

#include <stddef.h>

#include "error.h"
#include "string.h"

/*
 * Backend-independent HTML document tree.
 *
 * The tree is a simplified DOM produced by an HTML parser backend:
 *   - LB_NODE_DOCUMENT is the single root; it has children but no name/text.
 *   - LB_NODE_ELEMENT has a tag name, attributes, and children.
 *   - LB_NODE_TEXT and LB_NODE_COMMENT are leaves.
 *
 * Ownership:
 *   - An lb_html_document owns its root and every node below it.
 *   - A node owns its name, text, attribute names/values, and its child
 *     subtrees. Parent/next_sibling pointers are borrowed links.
 *   - lb_node_append_child() transfers ownership of `child` only on success.
 *     `child` must be detached (no parent, no siblings).
 *   - lb_node_free() destroys a detached subtree; lb_html_document_free()
 *     destroys the whole document.
 */

typedef enum lb_node_type {
    LB_NODE_DOCUMENT = 0,
    LB_NODE_ELEMENT,
    LB_NODE_TEXT,
    LB_NODE_COMMENT
} lb_node_type;

typedef struct lb_attribute {
    char *name;
    char *value;
} lb_attribute;

typedef struct lb_node {
    lb_node_type type;
    char *name;                    /* element tag; NULL otherwise */
    char *text;                    /* text/comment payload; NULL otherwise */
    lb_attribute *attributes;      /* elements only */
    size_t attribute_count;
    struct lb_node *parent;        /* borrowed */
    struct lb_node *first_child;   /* owned */
    struct lb_node *last_child;    /* borrowed convenience pointer */
    struct lb_node *next_sibling;  /* borrowed */
} lb_node;

typedef struct lb_html_document {
    lb_node *root;        /* LB_NODE_DOCUMENT, owned */
    char *source_name;    /* diagnostic label, owned, may be NULL */
} lb_html_document;

/* Node construction. Return NULL and set error on failure. */
lb_node *lb_node_create_document(lb_error *error);
lb_node *lb_node_create_element(const char *name, lb_error *error);
lb_node *lb_node_create_text(const char *text, size_t length, lb_error *error);
lb_node *lb_node_create_comment(const char *text, size_t length, lb_error *error);

/* Destroy a detached subtree. Passing NULL is a no-op. */
void lb_node_free(lb_node *node);

/*
 * Append `child` as the last child of `parent`. `parent` must be a document or
 * element node; `child` must be non-NULL and detached. On success the parent
 * owns the child; on failure ownership remains with the caller.
 */
lb_status lb_node_append_child(lb_node *parent, lb_node *child, lb_error *error);

/*
 * Set or replace an attribute. Attribute names are compared ASCII
 * case-insensitively; the stored name is the one supplied. Both strings are
 * copied. On failure existing attributes are unchanged.
 */
lb_status lb_node_set_attribute(lb_node *node, const char *name, const char *value,
                                lb_error *error);

/* Look up an attribute by name (ASCII case-insensitive). Borrowed result. */
const char *lb_node_get_attribute(const lb_node *node, const char *name);

/* True when the element's class token list contains `class_name`. */
int lb_node_has_class(const lb_node *node, const char *class_name);

/*
 * First element at or below `root` matching `tag` (NULL matches any tag) and
 * `class_name` (NULL matches any class), in document order. The result is
 * borrowed from the document.
 */
lb_node *lb_node_find_first(lb_node *root, const char *tag, const char *class_name);
const lb_node *lb_node_find_first_const(const lb_node *root, const char *tag,
                                        const char *class_name);

/*
 * Append the textual content of `root` to `out`. Text and element descendants
 * are visited in document order; comments and the contents of <script>,
 * <style>, and <template> are skipped. No whitespace is synthesized.
 */
lb_status lb_node_text_content(const lb_node *root, lb_string *out, lb_error *error);

/* Document lifetime. */
lb_html_document *lb_html_document_create(lb_error *error);
void lb_html_document_free(lb_html_document *document);
lb_status lb_html_document_set_source(lb_html_document *document, const char *source_name,
                                      lb_error *error);

#endif /* LINUXBOOK_DOCUMENT_H */
