#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chapter.h"
#include "config.h"
#include "document.h"
#include "error.h"
#include "file.h"
#include "html_parser.h"
#include "kernel_analyzer.h"
#include "memory.h"
#include "path.h"
#include "render.h"
#include "search.h"
#include "validation.h"

#ifndef LINUXBOOK_VERSION
#define LINUXBOOK_VERSION "0.2.0"
#endif

enum exit_code {
    EXIT_CODE_OK = 0,
    EXIT_CODE_FAILURE = 1,
    EXIT_CODE_USAGE = 2
};

typedef struct cli_options {
    const char *config_path;
} cli_options;

typedef struct command_spec {
    const char *name;
    const char *arguments; /* synopsis fragment, shown in usage */
    int min_args;
    int max_args;
} command_spec;

static const command_spec command_specs[] = {
    {"config", "", 0, 0},
    {"build", "", 0, 0},
    {"validate", "", 0, 0},
    {"toc", "", 0, 0},
    {"index", "", 0, 0},
    {"search", "QUERY", 1, 1},
    {"chapter", "CHAPTER_ID", 1, 1},
    {"inspect-symbol", "SYMBOL", 1, 1},
    {"inspect-file", "KERNEL_PATH", 1, 1},
    {"new-chapter", "CHAPTER_ID TITLE [--category CATEGORY] "
                    "[--complexity 1-5] [--prerequisites ID,ID]", 2, 10},
    {"stats", "", 0, 0},
    {"version", "", 0, 0}
};

static void print_usage(FILE *stream)
{
    (void)fprintf(stream,
        "Usage: linuxbook [GLOBAL OPTIONS] <command> [arguments]\n"
        "\n"
        "Global options:\n"
        "  --config PATH       Use PATH instead of book/book.conf\n"
        "  -h, --help          Show this help and exit\n"
        "  -V, --version       Show version and exit\n"
        "\n"
        "Commands:\n"
        "  config              Load and print the effective configuration\n"
        "  build               Render the complete standalone HTML book\n"
        "  validate            Validate metadata, IDs, links, and prerequisites\n"
        "  toc                 Print the table of contents\n"
        "  index               Generate the offline search index\n"
        "  search QUERY        Search the generated index\n"
        "  chapter CHAPTER_ID  Render one chapter as a standalone page\n"
        "  inspect-symbol SYM  Find a kernel symbol in kernel_source_dir\n"
        "  inspect-file PATH   List symbols in one kernel source/header file\n"
        "  new-chapter ID TITLE  Scaffold chapters/NN-ID.html (options:\n"
        "                      --category C, --complexity 1-5,\n"
        "                      --prerequisites ID,ID)\n"
        "  stats               Chapter/category/word statistics\n"
        "  version             Show the linuxbook version\n"
        "  help [COMMAND]      Show this help, optionally for one command\n"
        "\n"
        "Configuration file syntax:\n"
        "  key = value         One setting per line; '#' starts a comment line.\n"
        "  Relative paths in a configuration file resolve against its directory.\n"
        "\n"
        "Exit status: 0 success, 1 error, 2 usage error.\n");
}

static int print_usage_error(const char *format, const char *detail)
{
    (void)fprintf(stderr, "linuxbook: error: ");
    (void)fprintf(stderr, format, detail);
    (void)fprintf(stderr, "\n\n");
    print_usage(stderr);
    return EXIT_CODE_USAGE;
}

static int report_error(const lb_error *error, const char *context)
{
    lb_error_print(error, stderr, context);
    return EXIT_CODE_FAILURE;
}

static const command_spec *find_command(const char *name)
{
    size_t index;

    for (index = 0; index < sizeof(command_specs) / sizeof(command_specs[0]); index++) {
        if (strcmp(command_specs[index].name, name) == 0) {
            return &command_specs[index];
        }
    }
    return NULL;
}

static lb_status load_config_or_report(const cli_options *options,
                                       lb_config *config, int *exit_status)
{
    lb_error error;
    lb_status status;

    lb_config_init(config);
    lb_error_clear(&error);
    status = lb_config_load(config, options->config_path, &error);
    if (status != LB_OK) {
        *exit_status = report_error(&error, "configuration");
        return status;
    }
    return LB_OK;
}

static int run_config(const cli_options *options)
{
    lb_config config;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }

    lb_error_clear(&error);
    status = lb_config_print(stdout, &config, &error);
    lb_config_free(&config);
    if (status != LB_OK) {
        return report_error(&error, "configuration");
    }
    return EXIT_CODE_OK;
}

static lb_status load_book_or_report(const cli_options *options,
                                     lb_config *config, lb_chapter_list *list,
                                     int *exit_status)
{
    lb_error error;
    lb_status status;

    if (load_config_or_report(options, config, exit_status) != LB_OK) {
        return LB_ERR_CONFIG;
    }
    lb_chapter_list_init(list);
    lb_error_clear(&error);
    status = lb_chapter_list_load(list, config->source_dir, &error);
    if (status != LB_OK) {
        *exit_status = report_error(&error, "book");
        return status;
    }
    return LB_OK;
}

static void print_diagnostics(const lb_diagnostic_list *diagnostics)
{
    size_t index;

    for (index = 0; index < diagnostics->items.length; index++) {
        const lb_diagnostic *diagnostic =
            lb_vector_at_const(&diagnostics->items, index);
        (void)fprintf(stderr, "linuxbook: %s: %s: %s\n",
                      (diagnostic->severity == LB_DIAGNOSTIC_ERROR) ? "error"
                                                                    : "warning",
                      (diagnostic->source != NULL) ? diagnostic->source : "<book>",
                      (diagnostic->message != NULL) ? diagnostic->message
                                                    : "invalid");
    }
}

static lb_status validate_or_report(const lb_chapter_list *list, int *exit_status)
{
    lb_diagnostic_list diagnostics;
    lb_error error;
    lb_status status;

    lb_diagnostic_list_init(&diagnostics);
    lb_error_clear(&error);
    status = lb_book_validate(list, &diagnostics, &error);
    if (status != LB_OK) {
        lb_diagnostic_list_free(&diagnostics);
        *exit_status = report_error(&error, "validation");
        return status;
    }
    print_diagnostics(&diagnostics);
    if (diagnostics.error_count > 0) {
        (void)fprintf(stderr, "linuxbook: validation failed with %zu error(s)\n",
                      diagnostics.error_count);
        *exit_status = EXIT_CODE_FAILURE;
        status = LB_ERR_PARSE;
    } else {
        (void)printf("ok - %zu chapter(s) validated%s\n", list->chapters.length,
                     diagnostics.warning_count > 0 ? " with warnings" : "");
    }
    lb_diagnostic_list_free(&diagnostics);
    return status;
}

static int run_build(const cli_options *options)
{
    lb_config config;
    lb_chapter_list list;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;
    size_t chapters = 0;

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    if (validate_or_report(&list, &exit_status) == LB_OK) {
        lb_error_clear(&error);
        status = lb_book_build(&config, &list, &chapters, &error);
        if (status != LB_OK) {
            exit_status = report_error(&error, "build");
        } else {
            (void)printf("built %zu chapter(s) into %s\n", chapters,
                         config.output_dir);
            exit_status = EXIT_CODE_OK;
        }
    }
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    return exit_status;
}

static int run_validate(const cli_options *options)
{
    lb_config config;
    lb_chapter_list list;
    int exit_status = EXIT_CODE_OK;

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    (void)validate_or_report(&list, &exit_status);
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    return exit_status;
}

static int run_toc(const cli_options *options)
{
    lb_config config;
    lb_chapter_list list;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    lb_error_clear(&error);
    status = lb_render_toc_text(&list, stdout, &error);
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    if (status != LB_OK) {
        return report_error(&error, "toc");
    }
    return EXIT_CODE_OK;
}

static int run_index(const cli_options *options)
{
    lb_config config;
    lb_chapter_list list;
    lb_search_index index;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;
    char *output_dir = NULL;
    char *index_path = NULL;

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    lb_search_index_init(&index);
    lb_error_clear(&error);
    status = lb_path_resolve(config.output_dir, "search-index.tsv", &index_path,
                             &error);
    if (status == LB_OK) {
        output_dir = lb_strdup(config.output_dir, &error);
        if (output_dir == NULL) {
            status = LB_ERR_ALLOC;
        }
    }
    if (status == LB_OK) {
        status = lb_mkdir_p(output_dir, &error);
    }
    if (status == LB_OK) {
        status = lb_search_index_build(&list, &index, &error);
    }
    if (status == LB_OK) {
        status = lb_search_index_write(&index, index_path, &error);
    }
    if (status != LB_OK) {
        exit_status = report_error(&error, "index");
    } else {
        (void)printf("indexed %zu chapter(s), %zu term posting(s) into %s\n",
                     index.chapters.length, index.postings.length, index_path);
    }
    free(output_dir);
    free(index_path);
    lb_search_index_free(&index);
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    return exit_status;
}

static int run_search(const cli_options *options, const char *query)
{
    lb_config config;
    lb_search_index index;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;
    char *index_path = NULL;

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }
    lb_search_index_init(&index);
    lb_error_clear(&error);
    status = lb_path_resolve(config.output_dir, "search-index.tsv", &index_path,
                             &error);
    if (status == LB_OK) {
        status = lb_search_index_read(index_path, &index, &error);
    }
    if (status == LB_OK) {
        status = lb_search_query(&index, query, stdout, &error);
    }
    free(index_path);
    lb_search_index_free(&index);
    lb_config_free(&config);
    if (status != LB_OK) {
        exit_status = report_error(&error, "search");
        return exit_status;
    }
    return EXIT_CODE_OK;
}

static int run_chapter(const cli_options *options, const char *id)
{
    lb_config config;
    lb_chapter_list list;
    const lb_chapter *chapter;
    lb_string page;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    chapter = lb_chapter_list_find(&list, id);
    if (chapter == NULL) {
        chapter = lb_chapter_list_find_file(&list, id);
    }
    if (chapter == NULL) {
        (void)fprintf(stderr, "linuxbook: error: chapter '%s' not found\n", id);
        lb_chapter_list_free(&list);
        lb_config_free(&config);
        return EXIT_CODE_FAILURE;
    }
    lb_string_init(&page);
    lb_error_clear(&error);
    status = lb_render_chapter_page(&list, chapter, &config, &page, &error);
    if (status == LB_OK) {
        if (fwrite(lb_string_cstr(&page), 1, lb_string_length(&page), stdout)
            != lb_string_length(&page)) {
            LB_ERROR_SET(&error, LB_ERR_IO, "cannot write rendered chapter");
            status = LB_ERR_IO;
        }
    }
    lb_string_free(&page);
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    if (status != LB_OK) {
        exit_status = report_error(&error, "chapter");
    }
    return exit_status;
}

static int run_inspect_symbol(const cli_options *options, const char *symbol)
{
    lb_config config;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }
    if (config.kernel_source_dir == NULL) {
        (void)fprintf(stderr,
                      "linuxbook: error: kernel_source_dir is not set in the configuration\n");
        lb_config_free(&config);
        return EXIT_CODE_FAILURE;
    }
    lb_error_clear(&error);
    status = lb_kernel_inspect_symbol(config.kernel_source_dir, symbol, stdout,
                                      &error);
    lb_config_free(&config);
    if (status != LB_OK) {
        return report_error(&error, "inspect-symbol");
    }
    return EXIT_CODE_OK;
}

static int run_inspect_file(const cli_options *options, const char *path)
{
    lb_config config;
    lb_c_symbol_list symbols;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }
    if (config.kernel_source_dir == NULL) {
        (void)fprintf(stderr,
                      "linuxbook: error: kernel_source_dir is not set in the configuration\n");
        lb_config_free(&config);
        return EXIT_CODE_FAILURE;
    }
    lb_c_symbol_list_init(&symbols);
    lb_error_clear(&error);
    status = lb_kernel_inspect_file(config.kernel_source_dir, path, &symbols,
                                    stdout, &error);
    lb_c_symbol_list_free(&symbols);
    lb_config_free(&config);
    if (status != LB_OK) {
        return report_error(&error, "inspect-file");
    }
    return EXIT_CODE_OK;
}


static int valid_chapter_slug(const char *text)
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

static int has_control_characters(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;
    for (; *cursor != '\0'; cursor++) {
        if (*cursor < 0x20 || *cursor == 0x7f) {
            return 1;
        }
    }
    return 0;
}

/*
 * Scaffold a new chapter file. The number is one past the highest numeric
 * filename prefix (or chapter count) already present; an existing id or
 * file is refused, never overwritten.
 */
static int run_new_chapter(const cli_options *options, int argc, char **argv)
{
    lb_config config;
    lb_error error;
    lb_status status;
    int exit_status = EXIT_CODE_OK;
    const char *id = argv[0];
    const char *title = argv[1];
    const char *category = "General";
    const char *complexity = NULL;
    const char *prerequisites = NULL;
    char *chapters_dir = NULL;
    char *path = NULL;
    lb_string content;
    size_t number = 1;
    int index;

    for (index = 2; index < argc; index++) {
        if (strcmp(argv[index], "--category") == 0 && index + 1 < argc) {
            category = argv[++index];
        } else if (strcmp(argv[index], "--complexity") == 0
                   && index + 1 < argc) {
            complexity = argv[++index];
        } else if (strcmp(argv[index], "--prerequisites") == 0
                   && index + 1 < argc) {
            prerequisites = argv[++index];
        } else {
            return print_usage_error("unknown new-chapter option '%s'",
                                     argv[index]);
        }
    }
    if (!valid_chapter_slug(id)) {
        (void)fprintf(stderr,
                      "linuxbook: error: chapter id '%s' must use lowercase "
                      "letters, digits, '-' or '_'\n", id);
        return EXIT_CODE_USAGE;
    }
    if (title[0] == '\0' || has_control_characters(title)
        || has_control_characters(category)
        || (prerequisites != NULL && has_control_characters(prerequisites))) {
        (void)fprintf(stderr,
                      "linuxbook: error: title/category must be non-empty "
                      "plain text\n");
        return EXIT_CODE_USAGE;
    }
    if (complexity != NULL
        && !(complexity[0] >= '1' && complexity[0] <= '5'
             && complexity[1] == '\0')) {
        (void)fprintf(stderr,
                      "linuxbook: error: --complexity must be 1 through 5\n");
        return EXIT_CODE_USAGE;
    }

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }
    lb_error_clear(&error);
    status = lb_path_resolve(config.source_dir, "chapters", &chapters_dir,
                             &error);
    if (status == LB_OK) {
        status = lb_mkdir_p(chapters_dir, &error);
    }

    /* Inspect existing chapters when there are any. */
    if (status == LB_OK) {
        lb_chapter_list list;
        lb_chapter_list_init(&list);
        lb_error_clear(&error);
        if (lb_chapter_list_load(&list, config.source_dir, &error) == LB_OK) {
            size_t chapter_index;
            if (lb_chapter_list_find(&list, id) != NULL) {
                (void)fprintf(stderr,
                              "linuxbook: error: chapter id '%s' already "
                              "exists\n", id);
                lb_chapter_list_free(&list);
                free(chapters_dir);
                lb_config_free(&config);
                return EXIT_CODE_FAILURE;
            }
            number = list.chapters.length + 1;
            for (chapter_index = 0; chapter_index < list.chapters.length;
                 chapter_index++) {
                const lb_chapter *chapter =
                    lb_chapter_list_at(&list, chapter_index);
                if (chapter->filename != NULL) {
                    char *end = NULL;
                    unsigned long prefix =
                        strtoul(chapter->filename, &end, 10);
                    if (end != chapter->filename && *end == '-'
                        && prefix >= number) {
                        number = (size_t)prefix + 1;
                    }
                }
            }
        }
        lb_chapter_list_free(&list);
    }

    lb_string_init(&content);
    if (status == LB_OK) {
        lb_string file_name;
        lb_string_init(&file_name);
        status = lb_string_append_format(&file_name, &error, "%02zu-%s.html",
                                         number, id);
        if (status == LB_OK) {
            status = lb_path_resolve(chapters_dir,
                                     lb_string_cstr(&file_name), &path,
                                     &error);
        }
        lb_string_free(&file_name);
    }
    if (status == LB_OK) {
        int exists = 0;
        status = lb_file_is_regular(path, &exists, &error);
        if (status == LB_OK && exists) {
            LB_ERROR_SET(&error, LB_ERR_IO,
                         "chapter file '%s' already exists", path);
            status = LB_ERR_IO;
        }
    }
    if (status == LB_OK) {
        status = lb_string_append_format(
            &content, &error,
            "<article class=\"chapter\" id=\"%s\" data-chapter=\"%zu\" "
            "data-category=\"", id, number);
    }
    if (status == LB_OK) {
        status = lb_html_escape_attribute(&content, category, &error);
    }
    if (status == LB_OK) {
        status = lb_string_append_char(&content, '"', &error);
    }
    if (status == LB_OK && complexity != NULL) {
        status = lb_string_append_format(&content, &error,
                                         " data-complexity=\"%s\"",
                                         complexity);
    }
    if (status == LB_OK && prerequisites != NULL) {
        status = lb_string_append(&content, " data-prerequisites=\"", &error);
        if (status == LB_OK) {
            status = lb_html_escape_attribute(&content, prerequisites,
                                              &error);
        }
        if (status == LB_OK) {
            status = lb_string_append_char(&content, '"', &error);
        }
    }
    if (status == LB_OK) {
        status = lb_string_append(&content, ">\n  <h1>", &error);
    }
    if (status == LB_OK) {
        status = lb_html_escape_text(&content, title, &error);
    }
    if (status == LB_OK) {
        status = lb_string_append(
            &content,
            "</h1>\n"
            "  <p class=\"chapter-description\">One-sentence summary used "
            "in the table of contents.</p>\n"
            "\n"
            "  <h2 id=\"overview\">Overview</h2>\n"
            "  <p>What this chapter covers and why it matters.</p>\n"
            "\n"
            "  <h2 id=\"how-it-works\">How it works</h2>\n"
            "  <p>Mechanisms, data structures, and invariants.</p>\n"
            "\n"
            "  <h2 id=\"kernel-source-tour\">Kernel source tour</h2>\n"
            "  <p>Files and symbols to read, e.g. "
            "<code>mm/slab.c</code> (<code>kmalloc</code>). "
            "Use <code>linuxbook inspect-symbol</code> and "
            "<code>inspect-file</code> to explore them.</p>\n"
            "\n"
            "  <h2 id=\"exercises\">Exercises</h2>\n"
            "  <ol>\n"
            "    <li>First exercise.</li>\n"
            "  </ol>\n"
            "\n"
            "  <h2 id=\"further-reading\">Further reading</h2>\n"
            "  <ul>\n"
            "    <li>Reference.</li>\n"
            "  </ul>\n"
            "</article>\n",
            &error);
    }
    if (status == LB_OK) {
        status = lb_file_write_all(path, lb_string_cstr(&content),
                                   lb_string_length(&content), &error);
    }
    if (status != LB_OK) {
        exit_status = report_error(&error, "new-chapter");
    } else {
        (void)printf("created %s\n", path);
    }
    lb_string_free(&content);
    free(path);
    free(chapters_dir);
    lb_config_free(&config);
    return exit_status;
}

static size_t count_words(const char *text)
{
    size_t words = 0;
    int in_word = 0;
    const unsigned char *cursor = (const unsigned char *)text;

    for (; *cursor != '\0'; cursor++) {
        int word_char = (*cursor >= 'a' && *cursor <= 'z')
            || (*cursor >= 'A' && *cursor <= 'Z')
            || (*cursor >= '0' && *cursor <= '9');
        if (word_char && !in_word) {
            words++;
        }
        in_word = word_char;
    }
    return words;
}

static int run_stats(const cli_options *options)
{
    lb_config config;
    lb_chapter_list list;
    lb_error error;
    int exit_status = EXIT_CODE_OK;
    size_t index;
    size_t total_words = 0;
    size_t edges = 0;
    size_t missing_descriptions = 0;
    size_t complexity_counts[6] = {0};

    if (load_book_or_report(options, &config, &list, &exit_status) != LB_OK) {
        lb_config_free(&config);
        return exit_status;
    }
    for (index = 0; index < list.chapters.length; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(&list, index);
        lb_string text;

        edges += chapter->metadata.prerequisite_count;
        if (chapter->description == NULL) {
            missing_descriptions++;
        }
        if (chapter->metadata.complexity != NULL
            && chapter->metadata.complexity[0] >= '1'
            && chapter->metadata.complexity[0] <= '5'
            && chapter->metadata.complexity[1] == '\0') {
            complexity_counts[chapter->metadata.complexity[0] - '0']++;
        } else {
            complexity_counts[0]++;
        }
        lb_string_init(&text);
        lb_error_clear(&error);
        if (chapter->article != NULL
            && lb_node_text_content(chapter->article, &text, &error)
                   == LB_OK) {
            total_words += count_words(lb_string_cstr(&text));
        }
        lb_string_free(&text);
    }
    (void)printf("chapters = %zu\n", list.chapters.length);
    (void)printf("words = %zu\n", total_words);
    (void)printf("prerequisite_edges = %zu\n", edges);
    (void)printf("missing_descriptions = %zu\n", missing_descriptions);
    (void)printf("complexity_unset = %zu\n", complexity_counts[0]);
    for (index = 1; index <= 5; index++) {
        (void)printf("complexity_%zu = %zu\n", index, complexity_counts[index]);
    }
    /* Category counts in first-appearance order. */
    for (index = 0; index < list.chapters.length; index++) {
        const lb_chapter *chapter = lb_chapter_list_at(&list, index);
        const char *category = (chapter->metadata.category != NULL)
                                   ? chapter->metadata.category
                                   : "(unset)";
        size_t other;
        size_t count = 0;
        int seen_before = 0;

        for (other = 0; other < index; other++) {
            const lb_chapter *previous = lb_chapter_list_at(&list, other);
            const char *previous_category =
                (previous->metadata.category != NULL)
                    ? previous->metadata.category
                    : "(unset)";
            if (strcmp(previous_category, category) == 0) {
                seen_before = 1;
                break;
            }
        }
        if (seen_before) {
            continue;
        }
        for (other = 0; other < list.chapters.length; other++) {
            const lb_chapter *candidate = lb_chapter_list_at(&list, other);
            const char *candidate_category =
                (candidate->metadata.category != NULL)
                    ? candidate->metadata.category
                    : "(unset)";
            if (strcmp(candidate_category, category) == 0) {
                count++;
            }
        }
        (void)printf("category[%s] = %zu\n", category, count);
    }
    lb_chapter_list_free(&list);
    lb_config_free(&config);
    return exit_status;
}

static int show_command_help(const command_spec *spec)
{
    (void)fprintf(stdout, "Usage: linuxbook %s%s%s\n", spec->name,
                  spec->arguments[0] != '\0' ? " " : "", spec->arguments);
    (void)fprintf(stdout, "Status: available in this build\n");
    return EXIT_CODE_OK;
}

int main(int argc, char **argv)
{
    cli_options options;
    const command_spec *spec;
    const char *command;
    const char *command_arguments;
    int command_argc;
    int index = 1;

    options.config_path = LB_CONFIG_DEFAULT_PATH;

    while (index < argc) {
        const char *argument = argv[index];

        if (strcmp(argument, "--config") == 0) {
            if (index + 1 >= argc) {
                return print_usage_error("%s", "option '--config' requires a path");
            }
            options.config_path = argv[index + 1];
            if (options.config_path[0] == '\0') {
                return print_usage_error("%s", "option '--config' requires a non-empty path");
            }
            index += 2;
        } else if (strncmp(argument, "--config=", 9) == 0) {
            options.config_path = argument + 9;
            if (options.config_path[0] == '\0') {
                return print_usage_error("%s", "option '--config' requires a non-empty path");
            }
            index++;
        } else if (strcmp(argument, "-h") == 0 || strcmp(argument, "--help") == 0) {
            print_usage(stdout);
            return EXIT_CODE_OK;
        } else if (strcmp(argument, "-V") == 0 || strcmp(argument, "--version") == 0) {
            (void)printf("linuxbook %s\n", LINUXBOOK_VERSION);
            return EXIT_CODE_OK;
        } else if (argument[0] == '-') {
            return print_usage_error("unknown option '%s'", argument);
        } else {
            break;
        }
    }

    if (index >= argc) {
        return print_usage_error("%s", "missing command");
    }

    command = argv[index];
    command_argc = argc - index - 1;
    command_arguments = argv[index + 1];

    if (strcmp(command, "help") == 0) {
        if (command_argc == 0) {
            print_usage(stdout);
            return EXIT_CODE_OK;
        }
        if (command_argc == 1) {
            spec = find_command(command_arguments);
            if (spec == NULL) {
                return print_usage_error("unknown command '%s'", command_arguments);
            }
            return show_command_help(spec);
        }
        return print_usage_error("%s", "'help' accepts at most one command name");
    }

    spec = find_command(command);
    if (spec == NULL) {
        return print_usage_error("unknown command '%s'", command);
    }

    if (command_argc == 1 && (strcmp(command_arguments, "-h") == 0
                              || strcmp(command_arguments, "--help") == 0)) {
        return show_command_help(spec);
    }

    if (command_argc < spec->min_args || command_argc > spec->max_args) {
        (void)fprintf(stderr, "linuxbook: error: wrong number of arguments for '%s'\n",
                      spec->name);
        (void)fprintf(stderr, "Usage: linuxbook %s%s%s\n\n", spec->name,
                      spec->arguments[0] != '\0' ? " " : "", spec->arguments);
        return EXIT_CODE_USAGE;
    }

    if (strcmp(spec->name, "config") == 0) {
        return run_config(&options);
    }
    if (strcmp(spec->name, "version") == 0) {
        (void)printf("linuxbook %s\n", LINUXBOOK_VERSION);
        return EXIT_CODE_OK;
    }
    if (strcmp(spec->name, "build") == 0) {
        return run_build(&options);
    }
    if (strcmp(spec->name, "validate") == 0) {
        return run_validate(&options);
    }
    if (strcmp(spec->name, "toc") == 0) {
        return run_toc(&options);
    }
    if (strcmp(spec->name, "index") == 0) {
        return run_index(&options);
    }
    if (strcmp(spec->name, "search") == 0) {
        return run_search(&options, command_arguments);
    }
    if (strcmp(spec->name, "chapter") == 0) {
        return run_chapter(&options, command_arguments);
    }
    if (strcmp(spec->name, "inspect-symbol") == 0) {
        return run_inspect_symbol(&options, command_arguments);
    }
    if (strcmp(spec->name, "inspect-file") == 0) {
        return run_inspect_file(&options, command_arguments);
    }
    if (strcmp(spec->name, "new-chapter") == 0) {
        return run_new_chapter(&options, command_argc, argv + index + 1);
    }
    if (strcmp(spec->name, "stats") == 0) {
        return run_stats(&options);
    }

    (void)fprintf(stderr, "linuxbook: error: command '%s' has no handler\n", spec->name);
    return EXIT_CODE_FAILURE;
}
