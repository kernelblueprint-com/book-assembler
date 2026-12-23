#include "document.h"

#include <stdlib.h>
#include <string.h>

#include "memory.h"

static int ascii_lower(int value)
{
    if (value >= 'A' && value <= 'Z') {
        return value - 'A' + 'a';
    }
    return value;
}

static int ascii_equal_ignore_case(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return left == right;
    }
    while (*left != '\0' && *right != '\0') {
        if (ascii_lower((unsigned char)*left) != ascii_lower((unsigned char)*right)) {
            return 0;
        }
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

static int is_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n'
        || value == '\f';
}

static lb_node *node_allocate(lb_node_type type, lb_error *error)
{
    lb_node *node = lb_calloc(1, sizeof(*node), error);

    if (node != NULL) {
        node->type = type;
    }
    return node;
}

lb_node *lb_node_create_document(lb_error *error)
{
    return node_allocate(LB_NODE_DOCUMENT, error);
}

lb_node *lb_node_create_element(const char *name, lb_error *error)
{
    lb_node *node;

    if (name == NULL || name[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "element name must not be empty");
        return NULL;
    }
    node = node_allocate(LB_NODE_ELEMENT, error);
    if (node == NULL) {
        return NULL;
    }
    node->name = lb_strdup(name, error);
    if (node->name == NULL) {
        free(node);
        return NULL;
    }
    return node;
}

static lb_node *create_leaf(lb_node_type type, const char *text, size_t length,
                            lb_error *error)
{
    lb_node *node;

    if (text == NULL && length != 0) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "cannot create a %zu-byte node from NULL",
                     length);
        return NULL;
    }
    node = node_allocate(type, error);
    if (node == NULL) {
        return NULL;
    }
    node->text = lb_strndup((text != NULL) ? text : "", length, error);
    if (node->text == NULL) {
        free(node);
        return NULL;
    }
    return node;
}

lb_node *lb_node_create_text(const char *text, size_t length, lb_error *error)
{
    return create_leaf(LB_NODE_TEXT, text, length, error);
}

lb_node *lb_node_create_comment(const char *text, size_t length, lb_error *error)
{
    return create_leaf(LB_NODE_COMMENT, text, length, error);
}

/* Free a detached subtree without recursion (deep malformed input is safe). */
void lb_node_free(lb_node *node)
{
    lb_node *root = node;
    lb_node *current = node;

    while (current != NULL) {
        lb_node *next;
        lb_node *parent;
        int at_root;

        if (current->first_child != NULL) {
            current = current->first_child;
            continue;
        }

        at_root = (current == root);
        parent = current->parent;
        next = at_root ? NULL : current->next_sibling;

        free(current->name);
        free(current->text);
        if (current->attributes != NULL) {
            size_t index;
            for (index = 0; index < current->attribute_count; index++) {
                free(current->attributes[index].name);
                free(current->attributes[index].value);
            }
            free(current->attributes);
        }
        free(current);

        if (at_root) {
            break;
        }
        if (next != NULL) {
            current = next;
            continue;
        }
        if (parent != NULL) {
            /* Children were released; hide the dangling chain from the parent. */
            parent->first_child = NULL;
        }
        current = parent;
    }
}

lb_status lb_node_append_child(lb_node *parent, lb_node *child, lb_error *error)
{
    if (parent == NULL || child == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "parent and child nodes must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (parent->type != LB_NODE_DOCUMENT && parent->type != LB_NODE_ELEMENT) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "only document and element nodes can have children");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (child->parent != NULL || child->next_sibling != NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "child node must be detached before appending");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (child == parent) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "a node cannot be its own child");
        return LB_ERR_INVALID_ARGUMENT;
    }

    child->parent = parent;
    if (parent->last_child != NULL) {
        parent->last_child->next_sibling = child;
    } else {
        parent->first_child = child;
    }
    parent->last_child = child;
    return LB_OK;
}

lb_status lb_node_set_attribute(lb_node *node, const char *name, const char *value,
                                lb_error *error)
{
    size_t index;
    char *value_copy;

    if (node == NULL || node->type != LB_NODE_ELEMENT || name == NULL
        || name[0] == '\0' || value == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "attributes require an element, a name, and a value");
        return LB_ERR_INVALID_ARGUMENT;
    }

    for (index = 0; index < node->attribute_count; index++) {
        if (ascii_equal_ignore_case(node->attributes[index].name, name)) {
            value_copy = lb_strdup(value, error);
            if (value_copy == NULL) {
                return LB_ERR_ALLOC;
            }
            free(node->attributes[index].value);
            node->attributes[index].value = value_copy;
            return LB_OK;
        }
    }

    {
        lb_attribute *attributes;
        char *name_copy = lb_strdup(name, error);

        if (name_copy == NULL) {
            return LB_ERR_ALLOC;
        }
        value_copy = lb_strdup(value, error);
        if (value_copy == NULL) {
            free(name_copy);
            return LB_ERR_ALLOC;
        }
        attributes = lb_reallocarray(node->attributes, node->attribute_count + 1,
                                     sizeof(*attributes), error);
        if (attributes == NULL) {
            free(name_copy);
            free(value_copy);
            return LB_ERR_ALLOC;
        }
        node->attributes = attributes;
        node->attributes[node->attribute_count].name = name_copy;
        node->attributes[node->attribute_count].value = value_copy;
        node->attribute_count++;
    }
    return LB_OK;
}

const char *lb_node_get_attribute(const lb_node *node, const char *name)
{
    size_t index;

    if (node == NULL || name == NULL) {
        return NULL;
    }
    for (index = 0; index < node->attribute_count; index++) {
        if (ascii_equal_ignore_case(node->attributes[index].name, name)) {
            return node->attributes[index].value;
        }
    }
    return NULL;
}

int lb_node_has_class(const lb_node *node, const char *class_name)
{
    const char *classes = lb_node_get_attribute(node, "class");
    size_t wanted_length;

    if (classes == NULL || class_name == NULL || class_name[0] == '\0') {
        return 0;
    }
    wanted_length = strlen(class_name);

    while (*classes != '\0') {
        const char *start;
        size_t length;

        while (*classes != '\0' && is_space(*classes)) {
            classes++;
        }
        start = classes;
        while (*classes != '\0' && !is_space(*classes)) {
            classes++;
        }
        length = (size_t)(classes - start);
        if (length == wanted_length && memcmp(start, class_name, length) == 0) {
            return 1;
        }
    }
    return 0;
}

static int node_matches(const lb_node *node, const char *tag, const char *class_name)
{
    if (node->type != LB_NODE_ELEMENT) {
        return 0;
    }
    if (tag != NULL && !ascii_equal_ignore_case(node->name, tag)) {
        return 0;
    }
    if (class_name != NULL && !lb_node_has_class(node, class_name)) {
        return 0;
    }
    return 1;
}

static lb_node *find_first_recursive(lb_node *node, const char *tag,
                                     const char *class_name)
{
    lb_node *child;

    if (node == NULL) {
        return NULL;
    }
    if (node_matches(node, tag, class_name)) {
        return node;
    }
    for (child = node->first_child; child != NULL; child = child->next_sibling) {
        lb_node *found = find_first_recursive(child, tag, class_name);
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

lb_node *lb_node_find_first(lb_node *root, const char *tag, const char *class_name)
{
    return find_first_recursive(root, tag, class_name);
}

const lb_node *lb_node_find_first_const(const lb_node *root, const char *tag,
                                        const char *class_name)
{
    return find_first_recursive((lb_node *)root, tag, class_name);
}

static int is_skipped_text_element(const lb_node *node)
{
    return ascii_equal_ignore_case(node->name, "script")
        || ascii_equal_ignore_case(node->name, "style")
        || ascii_equal_ignore_case(node->name, "template");
}

static lb_status append_text_recursive(const lb_node *node, lb_string *out,
                                       lb_error *error)
{
    const lb_node *child;
    lb_status status;

    if (node == NULL) {
        return LB_OK;
    }
    if (node->type == LB_NODE_TEXT) {
        return lb_string_append_n(out, (node->text != NULL) ? node->text : "",
                                  (node->text != NULL) ? strlen(node->text) : 0,
                                  error);
    }
    if (node->type == LB_NODE_COMMENT) {
        return LB_OK;
    }
    if (node->type == LB_NODE_ELEMENT && is_skipped_text_element(node)) {
        return LB_OK;
    }
    for (child = node->first_child; child != NULL; child = child->next_sibling) {
        status = append_text_recursive(child, out, error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

lb_status lb_node_text_content(const lb_node *root, lb_string *out, lb_error *error)
{
    if (root == NULL || out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "text content requires a root node and output string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    return append_text_recursive(root, out, error);
}

lb_html_document *lb_html_document_create(lb_error *error)
{
    lb_html_document *document = lb_calloc(1, sizeof(*document), error);

    if (document == NULL) {
        return NULL;
    }
    document->root = lb_node_create_document(error);
    if (document->root == NULL) {
        free(document);
        return NULL;
    }
    return document;
}

void lb_html_document_free(lb_html_document *document)
{
    if (document == NULL) {
        return;
    }
    lb_node_free(document->root);
    free(document->source_name);
    free(document);
}

lb_status lb_html_document_set_source(lb_html_document *document, const char *source_name,
                                      lb_error *error)
{
    char *copy;

    if (document == NULL || source_name == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "document and source name must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    copy = lb_strdup(source_name, error);
    if (copy == NULL) {
        return LB_ERR_ALLOC;
    }
    free(document->source_name);
    document->source_name = copy;
    return LB_OK;
}
