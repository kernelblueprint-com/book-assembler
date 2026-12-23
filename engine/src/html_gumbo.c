#include "html_gumbo.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "gumbo.h"

#include "document.h"
#include "memory.h"
#include "string.h"
#include "vector.h"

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

typedef struct convert_frame {
    const GumboVector *children;
    lb_node *parent;
    size_t index;
} convert_frame;

/*
 * Iterative conversion with an explicit heap stack: deeply nested markup
 * must not exhaust the C stack while mirroring the Gumbo tree.
 */
static lb_status convert_children(const GumboVector *children, lb_node *parent,
                                  lb_error *error)
{
    lb_vector stack;
    lb_status status = LB_OK;
    convert_frame first;

    lb_vector_init(&stack, sizeof(convert_frame));
    first.children = children;
    first.parent = parent;
    first.index = 0;
    status = lb_vector_push(&stack, &first, error);

    while (status == LB_OK && stack.length > 0) {
        convert_frame *frame = lb_vector_at(&stack, stack.length - 1);
        const GumboNode *source;

        if (frame->index >= frame->children->length) {
            (void)lb_vector_pop(&stack, NULL, NULL);
            continue;
        }
        source = (const GumboNode *)frame->children->data[frame->index++];
        switch (source->type) {
        case GUMBO_NODE_ELEMENT:
        case GUMBO_NODE_TEMPLATE: {
            const GumboElement *element = &source->v.element;
            lb_node *node;
            char *name = gumbo_tag_name(element, error);
            size_t attribute;

            if (name == NULL) {
                status = LB_ERR_ALLOC;
                break;
            }
            node = lb_node_create_element(name, error);
            free(name);
            if (node == NULL) {
                status = LB_ERR_ALLOC;
                break;
            }
            for (attribute = 0; attribute < element->attributes.length;
                 attribute++) {
                const GumboAttribute *attr =
                    (const GumboAttribute *)element->attributes.data[attribute];
                status = lb_node_set_attribute(node, attr->name, attr->value,
                                               error);
                if (status != LB_OK) {
                    break;
                }
            }
            if (status == LB_OK) {
                status = lb_node_append_child(frame->parent, node, error);
            }
            if (status != LB_OK) {
                lb_node_free(node);
                break;
            }
            {
                convert_frame child_frame;
                child_frame.children = &element->children;
                child_frame.parent = node;
                child_frame.index = 0;
                status = lb_vector_push(&stack, &child_frame, error);
            }
            break;
        }
        case GUMBO_NODE_TEXT:
        case GUMBO_NODE_CDATA:
        case GUMBO_NODE_WHITESPACE:
        case GUMBO_NODE_COMMENT: {
            const char *text =
                (source->v.text.text != NULL) ? source->v.text.text : "";
            lb_node *node = (source->type == GUMBO_NODE_COMMENT)
                                ? lb_node_create_comment(text, strlen(text),
                                                         error)
                                : lb_node_create_text(text, strlen(text),
                                                      error);
            if (node == NULL) {
                status = LB_ERR_ALLOC;
                break;
            }
            status = lb_node_append_child(frame->parent, node, error);
            if (status != LB_OK) {
                lb_node_free(node);
            }
            break;
        }
        case GUMBO_NODE_DOCUMENT: {
            convert_frame child_frame;
            child_frame.children = &source->v.document.children;
            child_frame.parent = frame->parent;
            child_frame.index = 0;
            status = lb_vector_push(&stack, &child_frame, error);
            break;
        }
        default:
            LB_ERROR_SET(error, LB_ERR_INTERNAL,
                         "Gumbo produced node type %d that this adapter "
                         "does not know", (int)source->type);
            status = LB_ERR_INTERNAL;
            break;
        }
    }
    lb_vector_free(&stack);
    return status;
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
