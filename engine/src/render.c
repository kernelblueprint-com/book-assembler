#include "render.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "document.h"
#include "file.h"
#include "memory.h"
#include "metadata.h"
#include "path.h"
#include "search.h"
#include "vector.h"

static int name_is(const char *name, const char *expected)
{
    if (name == NULL || expected == NULL) {
        return 0;
    }
    while (*name != '\0' && *expected != '\0') {
        char left = *name;
        char right = *expected;
        if (left >= 'A' && left <= 'Z') {
            left = (char)(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z') {
            right = (char)(right - 'A' + 'a');
        }
        if (left != right) {
            return 0;
        }
        name++;
        expected++;
    }
    return *name == '\0' && *expected == '\0';
}

static lb_status append_escaped(lb_string *out, const char *text, int attribute,
                                lb_error *error)
{
    const char *cursor;
    lb_status status;

    if (text == NULL) {
        return LB_OK;
    }
    for (cursor = text; *cursor != '\0'; cursor++) {
        switch (*cursor) {
        case '&':
            status = lb_string_append(out, "&amp;", error);
            break;
        case '<':
            status = lb_string_append(out, "&lt;", error);
            break;
        case '>':
            status = lb_string_append(out, "&gt;", error);
            break;
        case '"':
            status = attribute ? lb_string_append(out, "&quot;", error)
                               : lb_string_append_char(out, *cursor, error);
            break;
        case '\'':
            status = attribute ? lb_string_append(out, "&#39;", error)
                               : lb_string_append_char(out, *cursor, error);
            break;
        default:
            status = lb_string_append_char(out, *cursor, error);
            break;
        }
        if (status != LB_OK) {
            return status;
        }
    }
    return LB_OK;
}

lb_status lb_html_escape_text(lb_string *out, const char *text, lb_error *error)
{
    if (out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "escape output string must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    return append_escaped(out, text, 0, error);
}

lb_status lb_html_escape_attribute(lb_string *out, const char *text,
                                   lb_error *error)
{
    if (out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "escape output string must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    return append_escaped(out, text, 1, error);
}

static int is_void_element(const char *name)
{
    static const char *const void_names[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input", "link",
        "meta", "param", "source", "track", "wbr"
    };
    size_t index;

    for (index = 0; index < sizeof(void_names) / sizeof(void_names[0]); index++) {
        if (name_is(name, void_names[index])) {
            return 1;
        }
    }
    return 0;
}

static int is_raw_text_element(const char *name)
{
    return name_is(name, "script") || name_is(name, "style");
}

/* Comment text must not be able to terminate the comment early. */
static lb_status append_comment_text(lb_string *out, const char *text,
                                     lb_error *error)
{
    const char *cursor = (text != NULL) ? text : "";

    while (*cursor != '\0') {
        if (cursor[0] == '-' && cursor[1] == '-') {
            lb_status status = lb_string_append(out, "- -", error);
            if (status != LB_OK) {
                return status;
            }
            cursor += 2;
        } else {
            lb_status status = lb_string_append_char(out, *cursor, error);
            if (status != LB_OK) {
                return status;
            }
            cursor++;
        }
    }
    return LB_OK;
}

/* Raw-text (script/style) content must not close its own element early. */
static lb_status append_raw_text(lb_string *out, const char *element,
                                const char *text, lb_error *error)
{
    const char *cursor = (text != NULL) ? text : "";
    size_t name_length = strlen(element);

    while (*cursor != '\0') {
        if (cursor[0] == '<' && cursor[1] == '/'
            && strncasecmp(cursor + 2, element, name_length) == 0) {
            lb_status status = lb_string_append(out, "<\\/", error);
            if (status != LB_OK) {
                return status;
            }
            cursor += 2;
        } else {
            lb_status status = lb_string_append_char(out, *cursor, error);
            if (status != LB_OK) {
                return status;
            }
            cursor++;
        }
    }
    return LB_OK;
}

typedef struct serialize_frame {
    const lb_node *node;
    const lb_node *next_child;
    int opened;
} serialize_frame;

/* Iterative serializer: deeply nested input cannot exhaust the C stack. */
static lb_status serialize_node(const lb_node *node, lb_string *out,
                                lb_error *error)
{
    lb_vector stack;
    lb_status status = LB_OK;
    serialize_frame first;

    if (node == NULL) {
        return LB_OK;
    }
    lb_vector_init(&stack, sizeof(serialize_frame));
    first.node = node;
    first.next_child = NULL;
    first.opened = 0;
    status = lb_vector_push(&stack, &first, error);

    while (status == LB_OK && stack.length > 0) {
        serialize_frame *frame = lb_vector_at(&stack, stack.length - 1);
        const lb_node *current = frame->node;

        if (!frame->opened) {
            frame->opened = 1;
            frame->next_child = current->first_child;
            switch (current->type) {
            case LB_NODE_DOCUMENT:
                break;
            case LB_NODE_TEXT:
                status = append_escaped(
                    out, (current->text != NULL) ? current->text : "", 0, error);
                (void)lb_vector_pop(&stack, NULL, NULL);
                continue;
            case LB_NODE_COMMENT:
                status = lb_string_append(out, "<!--", error);
                if (status == LB_OK) {
                    status = append_comment_text(out, current->text, error);
                }
                if (status == LB_OK) {
                    status = lb_string_append(out, "-->", error);
                }
                (void)lb_vector_pop(&stack, NULL, NULL);
                continue;
            case LB_NODE_ELEMENT: {
                size_t index;
                const char *name =
                    (current->name != NULL) ? current->name : "div";

                status = lb_string_append_char(out, '<', error);
                if (status == LB_OK) {
                    status = lb_string_append(out, name, error);
                }
                for (index = 0;
                     status == LB_OK && index < current->attribute_count;
                     index++) {
                    status = lb_string_append_char(out, ' ', error);
                    if (status == LB_OK) {
                        status = lb_string_append(
                            out, current->attributes[index].name, error);
                    }
                    if (status == LB_OK) {
                        status = lb_string_append(out, "=\"", error);
                    }
                    if (status == LB_OK) {
                        status = append_escaped(
                            out, current->attributes[index].value, 1, error);
                    }
                    if (status == LB_OK) {
                        status = lb_string_append_char(out, '"', error);
                    }
                }
                if (status == LB_OK && is_void_element(name)) {
                    status = lb_string_append(out, ">", error);
                    (void)lb_vector_pop(&stack, NULL, NULL);
                    continue;
                }
                if (status == LB_OK) {
                    status = lb_string_append_char(out, '>', error);
                }
                if (status == LB_OK && is_raw_text_element(name)) {
                    const lb_node *child;
                    for (child = current->first_child; child != NULL;
                         child = child->next_sibling) {
                        status = append_raw_text(
                            out, name,
                            (child->text != NULL) ? child->text : "", error);
                        if (status != LB_OK) {
                            break;
                        }
                    }
                    frame->next_child = NULL;
                }
                break;
            }
            default:
                (void)lb_vector_pop(&stack, NULL, NULL);
                continue;
            }
            if (status != LB_OK) {
                break;
            }
        }

        if (frame->next_child != NULL) {
            serialize_frame child_frame;
            child_frame.node = frame->next_child;
            child_frame.next_child = NULL;
            child_frame.opened = 0;
            frame->next_child = frame->next_child->next_sibling;
            status = lb_vector_push(&stack, &child_frame, error);
            continue;
        }

        if (current->type == LB_NODE_ELEMENT) {
            status = lb_string_append(out, "</", error);
            if (status == LB_OK) {
                status = lb_string_append(
                    out, (current->name != NULL) ? current->name : "div",
                    error);
            }
            if (status == LB_OK) {
                status = lb_string_append_char(out, '>', error);
            }
        }
        (void)lb_vector_pop(&stack, NULL, NULL);
    }
    lb_vector_free(&stack);
    return status;
}

lb_status lb_node_serialize(const lb_node *node, lb_string *out, lb_error *error)
{
    if (out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "serialization output string must not be NULL");
        return LB_ERR_INVALID_ARGUMENT;
    }
    return serialize_node(node, out, error);
}

static const char *chapter_output_name(const lb_chapter *chapter)
{
    if (chapter->id != NULL && chapter->id[0] != '\0') {
        return chapter->id;
    }
    return "chapter";
}

static lb_status chapter_url(const lb_chapter *chapter, lb_string *out,
                             lb_error *error)
{
    lb_status status;

    lb_string_clear(out);
    status = lb_string_append(out, "chapters/", error);
    if (status != LB_OK) {
        return status;
    }
    if (chapter->id != NULL && chapter->id[0] != '\0') {
        status = lb_string_append(out, chapter->id, error);
    } else if (chapter->filename != NULL) {
        size_t length = strlen(chapter->filename);
        if (length > 5 && strcmp(chapter->filename + length - 5, ".html") == 0) {
            length -= 5;
        }
        status = lb_string_append_n(out, chapter->filename, length, error);
    } else {
        status = lb_string_append(out, "chapter", error);
    }
    if (status != LB_OK) {
        return status;
    }
    return lb_string_append(out, ".html", error);
}

static lb_status append_anchor(lb_string *out, const lb_chapter *chapter,
                               const char *class_name, lb_error *error)
{
    const char *label = (chapter->title != NULL) ? chapter->title
                                                 : ((chapter->id != NULL)
                                                        ? chapter->id
                                                        : "Chapter");
    lb_status status;

    status = lb_string_append_format(out, error, "<a class=\"%s\" href=\"../",
                                     class_name);
    if (status != LB_OK) {
        return status;
    }
    if (chapter->url != NULL) {
        status = lb_html_escape_attribute(out, chapter->url, error);
    } else {
        lb_string url;
        lb_string_init(&url);
        status = chapter_url(chapter, &url, error);
        if (status == LB_OK) {
            status = lb_html_escape_attribute(out, lb_string_cstr(&url), error);
        }
        lb_string_free(&url);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "\">", error);
    }
    if (status == LB_OK) {
        status = lb_html_escape_text(out, label, error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "</a>", error);
    }
    return status;
}

static lb_status append_page_head(lb_string *out, const lb_config *config,
                                  const char *title, const char *asset_prefix,
                                  lb_error *error)
{
    const char *language = (config != NULL && config->language != NULL)
                               ? config->language
                               : "en";
    lb_status status;

    status = lb_string_append_format(
        out, error,
        "<!DOCTYPE html>\n<html lang=\"");
    if (status == LB_OK) {
        status = lb_html_escape_attribute(out, language, error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "\">\n<head>\n<meta charset=\"utf-8\">\n"
                                       "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>",
                                  error);
    }
    if (status == LB_OK) {
        status = lb_html_escape_text(out, title, error);
    }
    if (status == LB_OK) {
        status = lb_string_append_format(
            out, error,
            "</title>\n<link rel=\"stylesheet\" href=\"%sassets/css/main.css\">\n"
            "</head>\n<body>\n",
            asset_prefix);
    }
    return status;
}

static lb_status append_site_header(lb_string *out, const lb_config *config,
                                    const char *home_href, lb_error *error)
{
    const char *title = (config != NULL && config->title != NULL)
                            ? config->title
                            : "Book";
    lb_status status;

    status = lb_string_append(out, "<header class=\"site-header\"><a class=\"site-title\" href=\"", error);
    if (status == LB_OK) {
        status = lb_html_escape_attribute(out, home_href, error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "\">", error);
    }
    if (status == LB_OK) {
        status = lb_html_escape_text(out, title, error);
    }
    if (status == LB_OK) {
        status = lb_string_append(
            out, "</a><nav class=\"site-nav\"><a href=\"", error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, home_href, error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "\">Contents</a></nav></header>\n", error);
    }
    return status;
}

static lb_status append_footer(lb_string *out, lb_error *error)
{
    return lb_string_append(out, "<footer class=\"site-footer\"><p>Generated by linuxbook.</p></footer>\n</body>\n</html>\n", error);
}

const char *lb_default_stylesheet(void)
{
    return
        ":root { color-scheme: light dark; --fg: #1b1f23; --bg: #ffffff; "
        "--muted: #57606a; --accent: #0b5cad; --rule: #d0d7de; --code-bg: #f6f8fa; }\n"
        "@media (prefers-color-scheme: dark) { :root { --fg: #e6edf3; "
        "--bg: #0d1117; --muted: #8b949e; --accent: #58a6ff; --rule: #30363d; "
        "--code-bg: #161b22; } }\n"
        "* { box-sizing: border-box; }\n"
        "html { background: var(--bg); color: var(--fg); }\n"
        "body { margin: 0; font-family: system-ui, -apple-system, 'Segoe UI', sans-serif; "
        "line-height: 1.6; }\n"
        "a { color: var(--accent); }\n"
        ".site-header { display: flex; justify-content: space-between; align-items: center; "
        "gap: 1rem; padding: 0.75rem 1.5rem; border-bottom: 1px solid var(--rule); }\n"
        ".site-title { font-weight: 700; text-decoration: none; color: var(--fg); }\n"
        ".site-nav a { margin-left: 0.75rem; }\n"
        "main { max-width: 52rem; margin: 0 auto; padding: 2rem 1.5rem 3rem; }\n"
        "h1, h2, h3 { line-height: 1.25; }\n"
        "h1 { font-size: 2rem; margin-top: 0; }\n"
        "code, pre { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; }\n"
        "code { background: var(--code-bg); padding: 0.1em 0.3em; border-radius: 4px; }\n"
        "pre { background: var(--code-bg); padding: 1rem; overflow-x: auto; border-radius: 6px; }\n"
        "pre code { padding: 0; background: none; }\n"
        "table { border-collapse: collapse; width: 100%; }\n"
        "th, td { border: 1px solid var(--rule); padding: 0.4rem 0.6rem; text-align: left; }\n"
        "blockquote { margin: 1rem 0; padding: 0.25rem 1rem; border-left: 4px solid var(--rule); color: var(--muted); }\n"
        "img, svg { max-width: 100%; height: auto; }\n"
        ".chapter-description { color: var(--muted); font-size: 1.05rem; }\n"
        ".chapter-navigation { display: flex; justify-content: space-between; gap: 1rem; "
        "margin-top: 3rem; padding-top: 1rem; border-top: 1px solid var(--rule); }\n"
        ".toc-list { list-style: none; padding-left: 0; }\n"
        ".toc-category { margin-top: 1.5rem; }\n"
        ".toc-item { margin: 0.35rem 0; }\n"
        ".site-footer { border-top: 1px solid var(--rule); padding: 1rem 1.5rem; color: var(--muted); }\n"
        "@media print { .site-header, .site-footer, .chapter-navigation { display: none; } "
        "main { max-width: none; padding: 0; } a { color: inherit; text-decoration: none; } "
        "pre { white-space: pre-wrap; } }\n";
}

lb_status lb_render_toc_text(const lb_chapter_list *list, FILE *stream,
                             lb_error *error)
{
    size_t index;

    if (list == NULL || stream == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "TOC rendering requires a chapter list and stream");
        return LB_ERR_INVALID_ARGUMENT;
    }
    for (index = 0; index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(list, index);
        const char *number = (chapter->metadata.chapter_number != NULL)
                                 ? chapter->metadata.chapter_number
                                 : "?";
        const char *category = (chapter->metadata.category != NULL)
                                   ? chapter->metadata.category
                                   : "Uncategorized";
        const char *title = (chapter->title != NULL) ? chapter->title
                                                     : "(untitled)";
        if (fprintf(stream, "%s  %s  [%s]  %s\n", number, title, category,
                    (chapter->id != NULL) ? chapter->id : "?") < 0) {
            LB_ERROR_SET(error, LB_ERR_IO, "cannot write table of contents");
            return LB_ERR_IO;
        }
    }
    return LB_OK;
}

static lb_status append_toc_entries(lb_string *out, const lb_chapter_list *list,
                                    lb_error *error)
{
    size_t index;
    lb_status status = LB_OK;

    for (index = 0; index < list->chapters.length && status == LB_OK; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(list, index);
        const char *number = (chapter->metadata.chapter_number != NULL)
                                 ? chapter->metadata.chapter_number
                                 : "?";
        const char *category = (chapter->metadata.category != NULL)
                                   ? chapter->metadata.category
                                   : "Uncategorized";
        const char *title = (chapter->title != NULL) ? chapter->title
                                                     : "(untitled)";
        lb_string url;

        if (index == 0
            || (list->chapters.length > 0)) {
            /* category heading is emitted whenever it changes */
        }
        if (index == 0) {
            status = lb_string_append(out, "<h2 class=\"toc-category\">", error);
            if (status == LB_OK) {
                status = lb_html_escape_text(out, category, error);
            }
            if (status == LB_OK) {
                status = lb_string_append(out, "</h2>\n<ul class=\"toc-list\">\n", error);
            }
        } else {
            const lb_chapter *previous = lb_chapter_list_at(list, index - 1);
            const char *previous_category =
                (previous->metadata.category != NULL)
                    ? previous->metadata.category
                    : "Uncategorized";
            if (strcmp(previous_category, category) != 0) {
                status = lb_string_append(out, "</ul>\n<h2 class=\"toc-category\">", error);
                if (status == LB_OK) {
                    status = lb_html_escape_text(out, category, error);
                }
                if (status == LB_OK) {
                    status = lb_string_append(out, "</h2>\n<ul class=\"toc-list\">\n", error);
                }
            }
        }
        if (status != LB_OK) {
            break;
        }
        lb_string_init(&url);
        status = chapter_url(chapter, &url, error);
        if (status == LB_OK) {
            status = lb_string_append(out, "<li class=\"toc-item\">", error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "<a href=\"", error);
        }
        if (status == LB_OK) {
            status = lb_html_escape_attribute(out, lb_string_cstr(&url), error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "\">", error);
        }
        if (status == LB_OK) {
            status = lb_html_escape_text(out, number, error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, ". ", error);
        }
        if (status == LB_OK) {
            status = lb_html_escape_text(out, title, error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "</a>", error);
        }
        if (status == LB_OK && chapter->description != NULL) {
            status = lb_string_append(out, "<p>", error);
            if (status == LB_OK) {
                status = lb_html_escape_text(out, chapter->description, error);
            }
            if (status == LB_OK) {
                status = lb_string_append(out, "</p>", error);
            }
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "</li>\n", error);
        }
        lb_string_free(&url);
    }
    if (status == LB_OK && list->chapters.length > 0) {
        status = lb_string_append(out, "</ul>\n", error);
    }
    return status;
}

lb_status lb_render_toc_page(const lb_chapter_list *list, const lb_config *config,
                             lb_string *out, lb_error *error)
{
    const char *title = (config != NULL && config->title != NULL)
                            ? config->title
                            : "Linux Internals";
    lb_status status;

    if (list == NULL || out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "TOC page rendering requires a chapter list and output string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_string_clear(out);
    status = append_page_head(out, config, title, "", error);
    if (status == LB_OK) {
        status = append_site_header(out, config, "index.html", error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "<main>\n<h1>Contents</h1>\n", error);
    }
    if (status == LB_OK) {
        status = append_toc_entries(out, list, error);
    }
    if (status == LB_OK) {
        status = append_footer(out, error);
    }
    return status;
}

lb_status lb_render_chapter_page(const lb_chapter_list *list,
                                 const lb_chapter *chapter,
                                 const lb_config *config, lb_string *out,
                                 lb_error *error)
{
    size_t index = 0;
    int found = 0;
    const char *book_title = (config != NULL && config->title != NULL)
                                 ? config->title
                                 : "Linux Internals";
    const char *title = (chapter != NULL && chapter->title != NULL)
                            ? chapter->title
                            : "Chapter";
    lb_status status;

    if (list == NULL || chapter == NULL || out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "chapter rendering requires a list, chapter, and output string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_string_clear(out);

    while (index < list->chapters.length) {
        if (lb_chapter_list_at(list, index) == chapter) {
            found = 1;
            break;
        }
        index++;
    }

    {
        lb_string page_title;
        lb_string_init(&page_title);
        status = lb_string_append(&page_title, title, error);
        if (status == LB_OK) {
            status = lb_string_append(&page_title, " — ", error);
        }
        if (status == LB_OK) {
            status = lb_string_append(&page_title, book_title, error);
        }
        if (status == LB_OK) {
            status = append_page_head(out, config, lb_string_cstr(&page_title),
                                      "../", error);
        }
        lb_string_free(&page_title);
    }
    if (status == LB_OK) {
        status = append_site_header(out, config, "../index.html", error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "<main>\n", error);
    }
    if (status == LB_OK && chapter->article != NULL) {
        status = lb_node_serialize(chapter->article, out, error);
    } else if (status == LB_OK) {
        status = lb_string_append(out, "<article class=\"chapter\"><h1>", error);
        if (status == LB_OK) {
            status = lb_html_escape_text(out, title, error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "</h1></article>", error);
        }
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "\n<nav class=\"chapter-navigation\">", error);
    }
    if (status == LB_OK && found && index > 0) {
        status = append_anchor(out, lb_chapter_list_at(list, index - 1),
                               "previous-chapter", error);
    } else if (status == LB_OK) {
        status = lb_string_append(out, "<span></span>", error);
    }
    if (status == LB_OK && found && index + 1 < list->chapters.length) {
        status = append_anchor(out, lb_chapter_list_at(list, index + 1),
                               "next-chapter", error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "</nav>\n</main>\n", error);
    }
    if (status == LB_OK) {
        status = append_footer(out, error);
    }
    return status;
}

lb_status lb_render_index_page(const lb_chapter_list *list,
                               const lb_config *config, lb_string *out,
                               lb_error *error)
{
    const char *title = (config != NULL && config->title != NULL)
                            ? config->title
                            : "Linux Internals";
    lb_status status;

    if (list == NULL || out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "index rendering requires a chapter list and output string");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_string_clear(out);
    status = append_page_head(out, config, title, "", error);
    if (status == LB_OK) {
        status = append_site_header(out, config, "index.html", error);
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "<main>\n", error);
    }
    if (status == LB_OK && list->index_document != NULL) {
        const lb_node *body =
            lb_node_find_first_const(list->index_document->root, "body", NULL);
        const lb_node *source = (body != NULL) ? body
                                               : list->index_document->root;
        const lb_node *child;
        for (child = source->first_child; status == LB_OK && child != NULL;
             child = child->next_sibling) {
            status = lb_node_serialize(child, out, error);
        }
    } else if (status == LB_OK) {
        status = lb_string_append(out, "<h1>", error);
        if (status == LB_OK) {
            status = lb_html_escape_text(out, title, error);
        }
        if (status == LB_OK) {
            status = lb_string_append(out, "</h1>\n", error);
        }
        if (status == LB_OK) {
            status = append_toc_entries(out, list, error);
        }
    }
    if (status == LB_OK) {
        status = lb_string_append(out, "</main>\n", error);
    }
    if (status == LB_OK) {
        status = append_footer(out, error);
    }
    return status;
}

static lb_status write_page(const char *path, const lb_string *content,
                            lb_error *error)
{
    return lb_file_write_all(path, lb_string_cstr(content),
                             lb_string_length(content), error);
}


static int valid_output_slug(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;

    if (text == NULL || text[0] == '\0') {
        return 0;
    }
    for (; *cursor != '\0'; cursor++) {
        if (!((*cursor >= 'a' && *cursor <= 'z')
              || (*cursor >= '0' && *cursor <= '9') || *cursor == '-'
              || *cursor == '_')) {
            return 0;
        }
    }
    return 1;
}

static int path_is_within(const char *path, const char *directory)
{
    size_t length = strlen(directory);

    if (strcmp(path, directory) == 0) {
        return 1;
    }
    if (length == 1 && directory[0] == '/') {
        return path[0] == '/';
    }
    return strncmp(path, directory, length) == 0 && path[length] == '/';
}

/*
 * The build must be safe even when a caller skipped validation: chapter ids
 * become file names (a "../" id would write outside the output tree),
 * duplicate ids would silently overwrite each other, and an output tree
 * inside the source tree would clobber the authored index/chapters.
 */
static lb_status check_build_inputs(const lb_config *config,
                                    const lb_chapter_list *list,
                                    lb_error *error)
{
    size_t index;

    if (config->output_dir == NULL || config->output_dir[0] != '/') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "output_dir must be an absolute path");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (list->source_dir != NULL
        && (path_is_within(config->output_dir, list->source_dir)
            || path_is_within(list->source_dir, config->output_dir))) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "output_dir '%s' must not overlap source_dir '%s'",
                     config->output_dir, list->source_dir);
        return LB_ERR_INVALID_ARGUMENT;
    }
    for (index = 0; index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(list, index);
        size_t other;

        if (!valid_output_slug(chapter->id)) {
            LB_ERROR_SET(error, LB_ERR_PARSE,
                         "chapter id '%s' is not safe to use as an output "
                         "file name; run validate first",
                         (chapter->id != NULL) ? chapter->id : "(missing)");
            return LB_ERR_PARSE;
        }
        for (other = 0; other < index; other++) {
            const lb_chapter *previous = lb_chapter_list_at(list, other);
            if (previous->id != NULL && strcmp(previous->id, chapter->id) == 0) {
                LB_ERROR_SET(error, LB_ERR_PARSE,
                             "duplicate chapter id '%s' would overwrite "
                             "another chapter page; run validate first",
                             chapter->id);
                return LB_ERR_PARSE;
            }
        }
    }
    return LB_OK;
}

lb_status lb_book_build(const lb_config *config, const lb_chapter_list *list,
                        size_t *out_chapters, lb_error *error)
{
    char *chapters_dir = NULL;
    char *assets_dir = NULL;
    char *css_dir = NULL;
    char *css_path = NULL;
    char *index_path = NULL;
    char *toc_path = NULL;
    char *search_path = NULL;
    lb_string page;
    lb_search_index search;
    size_t index;
    lb_status status;

    if (out_chapters != NULL) {
        *out_chapters = 0;
    }
    if (config == NULL || list == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "build requires configuration and chapter list");
        return LB_ERR_INVALID_ARGUMENT;
    }

    lb_string_init(&page);
    lb_search_index_init(&search);

    status = check_build_inputs(config, list, error);
    if (status == LB_OK) {
        status = lb_mkdir_p(config->output_dir, error);
    }
    if (status == LB_OK) {
        status = lb_path_resolve(config->output_dir, "chapters", &chapters_dir,
                                 error);
    }
    if (status == LB_OK) {
        status = lb_mkdir_p(chapters_dir, error);
    }
    if (status == LB_OK) {
        status = lb_path_resolve(config->output_dir, "assets/css", &css_dir,
                                 error);
    }
    if (status == LB_OK) {
        status = lb_mkdir_p(css_dir, error);
    }
    if (status == LB_OK) {
        status = lb_path_resolve(css_dir, "main.css", &css_path, error);
    }
    if (status == LB_OK) {
        status = lb_file_write_all(css_path, lb_default_stylesheet(),
                                   strlen(lb_default_stylesheet()), error);
    }
    (void)assets_dir;

    for (index = 0; status == LB_OK && index < list->chapters.length; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(list, index);
        char *file_name = NULL;
        char *path = NULL;

        status = lb_render_chapter_page(list, chapter, config, &page, error);
        if (status != LB_OK) {
            break;
        }
        {
            lb_string name;
            lb_string_init(&name);
            status = lb_string_append(&name, chapter_output_name(chapter), error);
            if (status == LB_OK) {
                status = lb_string_append(&name, ".html", error);
            }
            if (status == LB_OK) {
                file_name = lb_strdup(lb_string_cstr(&name), error);
                if (file_name == NULL) {
                    status = LB_ERR_ALLOC;
                }
            }
            lb_string_free(&name);
        }
        if (status == LB_OK) {
            status = lb_path_resolve(chapters_dir, file_name, &path, error);
        }
        if (status == LB_OK) {
            status = write_page(path, &page, error);
        }
        free(path);
        free(file_name);
    }

    if (status == LB_OK) {
        status = lb_path_resolve(config->output_dir, "index.html", &index_path,
                                 error);
    }
    if (status == LB_OK) {
        status = lb_render_index_page(list, config, &page, error);
    }
    if (status == LB_OK) {
        status = write_page(index_path, &page, error);
    }
    if (status == LB_OK) {
        status = lb_path_resolve(config->output_dir, "toc.html", &toc_path,
                                 error);
    }
    if (status == LB_OK) {
        status = lb_render_toc_page(list, config, &page, error);
    }
    if (status == LB_OK) {
        status = write_page(toc_path, &page, error);
    }

    if (status == LB_OK) {
        status = lb_path_resolve(config->output_dir, "search-index.tsv",
                                 &search_path, error);
    }
    if (status == LB_OK) {
        status = lb_search_index_build(list, &search, error);
    }
    if (status == LB_OK) {
        status = lb_search_index_write(&search, search_path, error);
    }
    if (status == LB_OK && out_chapters != NULL) {
        *out_chapters = list->chapters.length;
    }

    lb_search_index_free(&search);
    lb_string_free(&page);
    free(chapters_dir);
    free(assets_dir);
    free(css_dir);
    free(css_path);
    free(index_path);
    free(toc_path);
    free(search_path);
    return status;
}
