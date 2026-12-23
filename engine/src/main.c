#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "error.h"
#include "html_parser.h"

#ifndef LINUXBOOK_VERSION
#define LINUXBOOK_VERSION "0.1.0"
#endif

enum exit_code {
    EXIT_CODE_OK = 0,
    EXIT_CODE_FAILURE = 1,
    EXIT_CODE_USAGE = 2,
    EXIT_CODE_UNAVAILABLE = 3
};

typedef struct cli_options {
    const char *config_path;
} cli_options;

typedef struct command_spec {
    const char *name;
    const char *arguments; /* synopsis fragment, shown in usage */
    int min_args;
    int max_args;
    const char *unavailable_reason; /* NULL when implemented in this milestone */
} command_spec;

static const command_spec command_specs[] = {
    {"config", "", 0, 0, NULL},
    {"build", "", 0, 0,
     "document loading and publishing arrive in Milestone 2"},
    {"validate", "", 0, 0,
     "document validation arrives in Milestone 3"},
    {"toc", "", 0, 0,
     "table-of-contents generation arrives in Milestone 3"},
    {"index", "", 0, 0,
     "search-index generation arrives in Milestone 3"},
    {"search", "QUERY", 1, 1,
     "search requires the generated index from Milestone 3"},
    {"chapter", "CHAPTER_ID", 1, 1,
     "chapter rendering arrives in Milestone 3"},
    {"inspect-symbol", "SYMBOL", 1, 1,
     "kernel source analysis arrives in Milestone 4"},
    {"inspect-file", "KERNEL_PATH", 1, 1,
     "kernel source analysis arrives in Milestone 4"},
    {"version", "", 0, 0, NULL}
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
        "  build               Build the complete HTML book (Milestone 2+)\n"
        "  validate            Validate links, IDs, and metadata (Milestone 3)\n"
        "  toc                 Generate the table of contents (Milestone 3)\n"
        "  index               Generate the searchable index (Milestone 3)\n"
        "  search QUERY        Search the generated index (Milestone 3)\n"
        "  chapter CHAPTER_ID  Render one chapter (Milestone 3)\n"
        "  inspect-symbol SYM  Inspect a kernel symbol (Milestone 4)\n"
        "  inspect-file PATH   Inspect a kernel source file (Milestone 4)\n"
        "  version             Show the linuxbook version\n"
        "  help [COMMAND]      Show this help, optionally for one command\n"
        "\n"
        "Configuration file syntax:\n"
        "  key = value         One setting per line; '#' starts a comment line.\n"
        "  Relative paths in a configuration file resolve against its directory.\n"
        "\n"
        "Exit status: 0 success, 1 error, 2 usage error, 3 feature not yet available.\n");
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

static int show_command_help(const command_spec *spec)
{
    (void)fprintf(stdout, "Usage: linuxbook %s%s%s\n", spec->name,
                  spec->arguments[0] != '\0' ? " " : "", spec->arguments);
    if (spec->unavailable_reason != NULL) {
        (void)fprintf(stdout, "Status: not available yet in this build: %s\n",
                      spec->unavailable_reason);
    } else {
        (void)fprintf(stdout, "Status: available in this build\n");
    }
    return EXIT_CODE_OK;
}

static int run_unavailable(const command_spec *spec, const cli_options *options)
{
    lb_config config;
    lb_error error;
    const char *reason = spec->unavailable_reason;
    int exit_status = EXIT_CODE_OK;

    if (load_config_or_report(options, &config, &exit_status) != LB_OK) {
        return exit_status;
    }
    lb_config_free(&config);

    if (strcmp(spec->name, "build") == 0) {
        if (lb_html_parser_default_backend() == NULL) {
            reason = "no HTML5 parser backend is linked in this build; "
                     "document loading and publishing arrive in Milestone 2";
        }
    }

    lb_error_clear(&error);
    LB_ERROR_SET(&error, LB_ERR_UNSUPPORTED,
                 "'%s' is not available in this build: %s", spec->name, reason);
    lb_error_print(&error, stderr, "not implemented");
    return EXIT_CODE_UNAVAILABLE;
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
    if (spec->unavailable_reason != NULL) {
        return run_unavailable(spec, &options);
    }

    (void)fprintf(stderr, "linuxbook: error: command '%s' has no handler\n", spec->name);
    return EXIT_CODE_FAILURE;
}
