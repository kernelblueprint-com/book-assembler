#include "html_gumbo.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "gumbo.h"

#include "document.h"
#include "memory.h"
#include "string.h"

static lb_status gumbo_backend_create(void **out_state, lb_error *error)
{
    (void)error;
    *out_state = NULL; /* Gumbo keeps all state in the per-parse output object. */
    return LB_OK;
}

static void gumbo_backend_destroy(void *state)
{
    (void)state;
}

static lb_status convert_children(const GumboVector *children, lb_node *parent,
                                  lb_error *error);

/* Build the element's tag name. Caller frees the returned string. */
static char *gumbo_tag_name(const GumboElement *element, lb_error *error)
{
    char *name;

    if (element->tag != GUMBO_TAG_UNKNOWN && element->tag != GUMBO_TAG_LAST) {
        return lb_strdup(gumbo_normalized_tagname(element->tag), error);
    }

    {
        GumboStringPiece piece = element->original_tag;

        gumbo_tag_from_original_text(&piece);
        name = lb_strndup((piece.data != NULL) ? piece.data : "unknown",
                          piece.length, error);
    }
    if (name != NULL) {
        char *cursor;
        for (cursor = name; *cursor != '\0'; cursor++) {
            if (*cursor >= 'A' && *cursor <= 'Z') {
                *cursor = (char)(*cursor - 'A' + 'a');
            }
        }
    }
    return name;
}

static lb_status convert_element(const GumboNode *source, lb_node *parent,
                                 lb_error *error)
{
    const GumboElement *element = &source->v.element;
    lb_node *node;
    char *name;
    size_t index;
    lb_status status;

    name = gumbo_tag_name(element, error);
    if (name == NULL) {
        return LB_ERR_ALLOC;
    }
    node = lb_node_create_element(name, error);
    free(name);
    if (node == NULL) {
        return LB_ERR_ALLOC;
    }

    for (index = 0; index < element->attributes.length; index++) {
        const GumboAttribute *attribute =
            (const GumboAttribute *)element->attributes.data[index];

        status = lb_node_set_attribute(node, attribute->name, attribute->value,
                                       error);
        if (status != LB_OK) {
            lb_node_free(node);
            return status;
        }
    }

    status = lb_node_append_child(parent, node, error);
    if (status != LB_OK) {
        lb_node_free(node);
        return status;
    }
    /* On child-conversion failure the document owns and frees this subtree. */
    return convert_children(&element->children, node, error);
}

static lb_status convert_node(const GumboNode *source, lb_node *parent,
                              lb_error *error)
{
    lb_node *node;
    lb_status status;

    switch (source->type) {
    case GUMBO_NODE_ELEMENT:
    case GUMBO_NODE_TEMPLATE:
        return convert_element(source, parent, error);

    case GUMBO_NODE_TEXT:
    case GUMBO_NODE_CDATA:
    case GUMBO_NODE_WHITESPACE: {
        const char *text = (source->v.text.text != NULL) ? source->v.text.text : "";
        node = lb_node_create_text(text, strlen(text), error);
        if (node == NULL) {
            return LB_ERR_ALLOC;
        }
        break;
    }
    case GUMBO_NODE_COMMENT: {
        const char *text = (source->v.text.text != NULL) ? source->v.text.text : "";
        node = lb_node_create_comment(text, strlen(text), error);
        if (node == NULL) {
            return LB_ERR_ALLOC;
        }
        break;
    }
    case GUMBO_NODE_DOCUMENT:
        /* Gumbo emits a single document node; nested document nodes do not occur. */
        return convert_children(&source->v.document.children, parent, error);
    default:
        LB_ERROR_SET(error, LB_ERR_INTERNAL,
                     "Gumbo produced node type %d that this adapter does not know",
                     (int)source->type);
        return LB_ERR_INTERNAL;
    }

    status = lb_node_append_child(parent, node, error);
    if (status != LB_OK) {
        lb_node_free(node);
    }
    return status;
}

static lb_status convert_children(const GumboVector *children, lb_node *parent,
                                  lb_error *error)
{
    size_t index;

    for (index = 0; index < children->length; index++) {
        lb_status status = convert_node((const GumboNode *)children->data[index],
                                        parent, error);
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

static lb_status gumbo_backend_parse(void *state, const char *input,
                                     size_t input_length, const char *source_name,
                                     lb_html_document **out_document,
                                     lb_error *error)
{
    GumboOutput *output;
    lb_html_document *document;
    lb_status status;

    (void)state;
    *out_document = NULL;

    output = gumbo_parse_with_options(&kGumboDefaultOptions, input, input_length);
    if (output == NULL || output->root == NULL) {
        LB_ERROR_SET(error, LB_ERR_ALLOC, "Gumbo could not parse the document");
        if (output != NULL) {
            gumbo_destroy_output(&kGumboDefaultOptions, output);
        }
        return LB_ERR_ALLOC;
    }

    document = lb_html_document_create(error);
    if (document == NULL) {
        gumbo_destroy_output(&kGumboDefaultOptions, output);
        return LB_ERR_ALLOC;
    }
    status = lb_html_document_set_source(document, source_name, error);
    if (status == LB_OK) {
        status = convert_children(&output->root->v.document.children,
                                  document->root, error);
    }
    gumbo_destroy_output(&kGumboDefaultOptions, output);

    if (status != LB_OK) {
        lb_html_document_free(document);
        return status;
    }
    *out_document = document;
    return LB_OK;
}

const lb_html_parser_backend *lb_html_gumbo_backend(void)
{
    static const lb_html_parser_backend backend = {
        "gumbo",
        gumbo_backend_create,
        gumbo_backend_destroy,
        gumbo_backend_parse
    };
    return &backend;
}
