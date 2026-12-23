#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700

#include "kernel_analyzer.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "file.h"
#include "memory.h"
#include "path.h"

typedef struct c_token {
    char *text;
    size_t line;
    int is_macro;
} c_token;

static void token_list_free(lb_vector *tokens)
{
    size_t i;

    for (i = 0; i < tokens->length; i++) {
        c_token *token = lb_vector_at(tokens, i);
        if (token != NULL) {
            free(token->text);
        }
    }
    lb_vector_free(tokens);
}

static int ident_start(char value)
{
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z')
        || value == '_';
}

static int ident_char(char value)
{
    return ident_start(value) || (value >= '0' && value <= '9');
}

static int is_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n'
        || value == '\f' || value == '\v';
}

static void skip_line_comment(const char *input, size_t length, size_t *offset)
{
    while (*offset < length && input[*offset] != '\n') {
        (*offset)++;
    }
}

static void skip_block_comment(const char *input, size_t length, size_t *offset,
                               size_t *line)
{
    *offset += 2;
    while (*offset + 1 < length) {
        if (input[*offset] == '*' && input[*offset + 1] == '/') {
            *offset += 2;
            return;
        }
        if (input[*offset] == '\n') {
            (*line)++;
        }
        (*offset)++;
    }
    *offset = length;
}

static void skip_literal(const char *input, size_t length, size_t *offset,
                         size_t *line, char quote)
{
    *offset += 1;
    while (*offset < length) {
        char value = input[*offset];
        if (value == '\\' && *offset + 1 < length) {
            if (input[*offset + 1] == '\n') {
                (*line)++;
            }
            *offset += 2;
            continue;
        }
        if (value == quote) {
            *offset += 1;
            return;
        }
        if (value == '\n') {
            (*line)++;
        }
        (*offset)++;
    }
}

static lb_status push_token(lb_vector *tokens, const char *text, size_t length,
                            size_t line, int is_macro, lb_error *error)
{
    c_token token;
    lb_status status;

    token.text = lb_strndup(text, length, error);
    token.line = line;
    token.is_macro = is_macro;
    if (token.text == NULL) {
        return LB_ERR_ALLOC;
    }
    status = lb_vector_push(tokens, &token, error);
    if (status != LB_OK) {
        free(token.text);
    }
    return status;
}

/*
 * Tokenize the file. Preprocessor directives are skipped except for
 * #define NAME, which is stored as a macro token. Comments and literals are
 * discarded. Punctuation bytes become single-character tokens.
 */
static lb_status tokenize(const char *input, size_t length, lb_vector *tokens,
                          lb_error *error)
{
    size_t offset = 0;
    size_t line = 1;
    int at_line_start = 1;

    lb_vector_init(tokens, sizeof(c_token));
    while (offset < length) {
        char value = input[offset];

        if (value == '\n') {
            offset++;
            line++;
            at_line_start = 1;
            continue;
        }
        if (is_space(value)) {
            offset++;
            continue;
        }
        if (value == '/' && offset + 1 < length && input[offset + 1] == '/') {
            skip_line_comment(input, length, &offset);
            continue;
        }
        if (value == '/' && offset + 1 < length && input[offset + 1] == '*') {
            skip_block_comment(input, length, &offset, &line);
            at_line_start = 0;
            continue;
        }
        if (value == '"' || value == '\'') {
            skip_literal(input, length, &offset, &line, value);
            at_line_start = 0;
            continue;
        }
        if (value == '#' && at_line_start) {
            size_t directive_start;
            size_t word_start;
            size_t word_end;
            size_t position = offset + 1;
            size_t directive_line = line;

            while (position < length && (input[position] == ' ' || input[position] == '\t')) {
                position++;
            }
            directive_start = position;
            while (position < length && ident_char(input[position])) {
                position++;
            }
            word_start = directive_start;
            word_end = position;
            /* Advance to end of the directive, honoring backslash-newline. */
            while (position < length) {
                if (input[position] == '\\' && position + 1 < length
                    && input[position + 1] == '\n') {
                    position += 2;
                    line++;
                    continue;
                }
                if (input[position] == '\n') {
                    break;
                }
                position++;
            }
            if (word_end - word_start == 6
                && strncmp(input + word_start, "define", 6) == 0) {
                size_t name_start;
                size_t name_end;
                size_t scan = word_end;

                while (scan < position && (input[scan] == ' ' || input[scan] == '\t')) {
                    scan++;
                }
                name_start = scan;
                if (scan < position && ident_start(input[scan])) {
                    scan++;
                    while (scan < position && ident_char(input[scan])) {
                        scan++;
                    }
                    name_end = scan;
                    if (push_token(tokens, input + name_start, name_end - name_start,
                                   directive_line, 1, error) != LB_OK) {
                        token_list_free(tokens);
                        return LB_ERR_ALLOC;
                    }
                }
            }
            offset = position;
            continue;
        }
        at_line_start = 0;
        if (ident_start(value)) {
            size_t start = offset;
            size_t token_line = line;

            offset++;
            while (offset < length && ident_char(input[offset])) {
                offset++;
            }
            if (push_token(tokens, input + start, offset - start, token_line, 0,
                           error) != LB_OK) {
                token_list_free(tokens);
                return LB_ERR_ALLOC;
            }
            continue;
        }
        if (push_token(tokens, input + offset, 1, line, 0, error) != LB_OK) {
            token_list_free(tokens);
            return LB_ERR_ALLOC;
        }
        offset++;
    }
    return LB_OK;
}

static const c_token *token_at(const lb_vector *tokens, size_t index)
{
    return lb_vector_at_const(tokens, index);
}

static int token_is(const c_token *token, const char *text)
{
    return token != NULL && !token->is_macro && strcmp(token->text, text) == 0;
}

static int is_identifier_token(const c_token *token)
{
    if (token == NULL || token->is_macro) {
        return 0;
    }
    if (!ident_start(token->text[0])) {
        return 0;
    }
    {
        const char *cursor = token->text;
        for (; *cursor != '\0'; cursor++) {
            if (!ident_char(*cursor)) {
                return 0;
            }
        }
    }
    return 1;
}

static int is_c_keyword(const char *text)
{
    static const char *const keywords[] = {
        "if", "else", "for", "while", "do", "switch", "case", "default",
        "return", "sizeof", "typeof", "__typeof__", "__attribute__",
        "__attribute", "__asm__", "asm", "goto", "break", "continue",
        "struct", "union", "enum", "typedef", "static", "extern", "const",
        "volatile", "unsigned", "signed", "void", "char", "short", "int",
        "long", "float", "double", "inline", "__inline", "__inline__",
        "register", "auto", "restrict", "_Bool", "bool", "_Generic",
        "_Alignof", "alignof", "__extension__", "__builtin_offsetof"
    };
    size_t i;

    for (i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {
        if (strcmp(text, keywords[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int token_is_ident(const c_token *token)
{
    return is_identifier_token(token);
}

static lb_status symbol_list_add(lb_c_symbol_list *list, const char *name,
                                 const char *file, const char *kind, size_t line,
                                 int deduplicate, lb_error *error)
{
    size_t i;
    lb_c_symbol symbol;
    lb_status status;

    if (deduplicate) {
        for (i = 0; i < list->items.length; i++) {
            const lb_c_symbol *existing = lb_vector_at_const(&list->items, i);
            if (strcmp(existing->name, name) == 0
                && strcmp(existing->kind, kind) == 0) {
                return LB_OK;
            }
        }
    }
    symbol.name = lb_strdup(name, error);
    symbol.file = lb_strdup(file, error);
    symbol.kind = lb_strdup(kind, error);
    symbol.line = line;
    if (symbol.name == NULL || symbol.file == NULL || symbol.kind == NULL) {
        free(symbol.name);
        free(symbol.file);
        free(symbol.kind);
        return LB_ERR_ALLOC;
    }
    status = lb_vector_push(&list->items, &symbol, error);
    if (status != LB_OK) {
        free(symbol.name);
        free(symbol.file);
        free(symbol.kind);
    }
    return status;
}

/* Return the index of the token matching the ')' paired with tokens[open]. */
static size_t matching_paren(const lb_vector *tokens, size_t open)
{
    size_t depth = 0;
    size_t i;

    for (i = open; i < tokens->length; i++) {
        const c_token *token = token_at(tokens, i);
        if (token_is(token, "(")) {
            depth++;
        } else if (token_is(token, ")")) {
            depth--;
            if (depth == 0) {
                return i;
            }
        }
    }
    return SIZE_MAX;
}

/* Classify an identifier at index i as a function declaration/definition. */
static const char *function_kind_at(const lb_vector *tokens, size_t index,
                                    int *out_is_function)
{
    const c_token *token = token_at(tokens, index);
    const c_token *next = token_at(tokens, index + 1);
    const c_token *previous = (index > 0) ? token_at(tokens, index - 1) : NULL;
    size_t close;
    const c_token *after;

    *out_is_function = 0;
    if (!token_is_ident(token) || is_c_keyword(token->text)) {
        return NULL;
    }
    if (!token_is(next, "(")) {
        return NULL;
    }
    if (previous != NULL
        && (token_is(previous, ".") || token_is(previous, ">")
            || token_is(previous, "(") || token_is(previous, ",")
            || token_is(previous, "=") || token_is(previous, "return"))) {
        return NULL;
    }
    close = matching_paren(tokens, index + 1);
    if (close == SIZE_MAX) {
        return NULL;
    }
    /* Skip trailing attribute/asm groups: int f(void) __printf(1, 2);
     * int g(void) __attribute__((noreturn)) { ... } */
    for (;;) {
        const c_token *trailer = token_at(tokens, close + 1);
        if (token_is(trailer, "__attribute__") || token_is(trailer, "__attribute")
            || token_is(trailer, "__asm__") || token_is(trailer, "asm")
            || token_is(trailer, "__printf") || token_is(trailer, "__scanf")
            || token_is(trailer, "__must_check")
            || token_is(trailer, "__noreturn")
            || token_is(trailer, "__cold") || token_is(trailer, "__hot")
            || token_is(trailer, "__pure") || token_is(trailer, "__const")
            || token_is(trailer, "const") || token_is(trailer, "__restrict")) {
            const c_token *open = token_at(tokens, close + 2);
            if (token_is(open, "(")) {
                size_t trailer_close = matching_paren(tokens, close + 2);
                if (trailer_close == SIZE_MAX) {
                    return NULL;
                }
                close = trailer_close;
            } else {
                close = close + 1;
            }
            continue;
        }
        break;
    }
    after = token_at(tokens, close + 1);
    if (token_is(after, "{")) {
        *out_is_function = 1;
        return "function";
    }
    if (token_is(after, ";")) {
        *out_is_function = 1;
        return "declaration";
    }
    return NULL;
}

static lb_status scan_tokens(const lb_vector *tokens, const char *file,
                             lb_c_symbol_list *out, lb_error *error)
{
    size_t i;
    int brace_depth = 0;
    int typedef_active = 0;
    int typedef_depth = 0;
    size_t last_ident = SIZE_MAX;

    for (i = 0; i < tokens->length; i++) {
        const c_token *token = token_at(tokens, i);
        lb_status status;

        if (token->is_macro) {
            status = symbol_list_add(out, token->text, file, "macro",
                                     token->line, 1, error);
            if (status != LB_OK) {
                return status;
            }
            continue;
        }
        if (token_is(token, "{")) {
            brace_depth++;
            if (typedef_active && brace_depth > typedef_depth + 1) {
                /* nested braces inside a typedef body are still its body */
            }
            continue;
        }
        if (token_is(token, "}")) {
            if (brace_depth > 0) {
                brace_depth--;
            }
            continue;
        }
        if (token_is(token, "typedef")) {
            typedef_active = 1;
            typedef_depth = brace_depth;
            last_ident = SIZE_MAX;
            continue;
        }
        if (typedef_active && brace_depth == typedef_depth) {
            if (token_is(token, ";")) {
                if (last_ident != SIZE_MAX) {
                    const c_token *name = token_at(tokens, last_ident);
                    status = symbol_list_add(out, name->text, file, "typedef",
                                             name->line, 1, error);
                    if (status != LB_OK) {
                        return status;
                    }
                }
                typedef_active = 0;
                last_ident = SIZE_MAX;
            } else if (token_is_ident(token)) {
                last_ident = i;
            }
            if (typedef_active) {
                continue;
            }
        } else if (brace_depth == 0 && token_is_ident(token)) {
            last_ident = i;
        }

        if (brace_depth == 0 && token_is_ident(token)
            && (token_is(token, "struct") || token_is(token, "union")
                || token_is(token, "enum"))) {
            const c_token *name = token_at(tokens, i + 1);
            if (token_is_ident(name)) {
                status = symbol_list_add(out, name->text, file, token->text,
                                         name->line, 1, error);
                if (status != LB_OK) {
                    return status;
                }
            }
        }
        if (brace_depth == 0) {
            int is_function = 0;
            const char *kind = function_kind_at(tokens, i, &is_function);
            if (is_function && kind != NULL) {
                status = symbol_list_add(out, token->text, file, kind,
                                         token->line, 1, error);
                if (status != LB_OK) {
                    return status;
                }
            }
        }
    }
    return LB_OK;
}

void lb_c_symbol_list_init(lb_c_symbol_list *list)
{
    if (list == NULL) {
        return;
    }
    lb_vector_init(&list->items, sizeof(lb_c_symbol));
}

void lb_c_symbol_list_free(lb_c_symbol_list *list)
{
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->items.length; i++) {
        lb_c_symbol *symbol = lb_vector_at(&list->items, i);
        if (symbol != NULL) {
            free(symbol->name);
            free(symbol->file);
            free(symbol->kind);
        }
    }
    lb_vector_free(&list->items);
}

static lb_status load_tokens(const char *path, lb_vector *tokens, lb_error *error)
{
    char *data = NULL;
    size_t length = 0;
    lb_status status;

    status = lb_file_read_all(path, &data, &length, error);
    if (status != LB_OK) {
        return status;
    }
    status = tokenize(data, length, tokens, error);
    free(data);
    return status;
}

lb_status lb_kernel_scan_file(const char *path, lb_c_symbol_list *out,
                              lb_error *error)
{
    lb_vector tokens;
    lb_status status;

    if (path == NULL || out == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "kernel scan requires a path and output list");
        return LB_ERR_INVALID_ARGUMENT;
    }
    lb_c_symbol_list_free(out);
    lb_c_symbol_list_init(out);

    status = load_tokens(path, &tokens, error);
    if (status != LB_OK) {
        return status;
    }
    status = scan_tokens(&tokens, path, out, error);
    token_list_free(&tokens);
    if (status != LB_OK) {
        lb_c_symbol_list_free(out);
        lb_c_symbol_list_init(out);
    }
    return status;
}

lb_status lb_kernel_inspect_file(const char *kernel_source_dir, const char *path,
                                 lb_c_symbol_list *symbols, FILE *stream,
                                 lb_error *error)
{
    char *resolved = NULL;
    int is_regular = 0;
    size_t i;
    lb_status status;

    if (kernel_source_dir == NULL || path == NULL || symbols == NULL
        || stream == NULL) {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "inspect-file requires a kernel directory, path, list, and stream");
        return LB_ERR_INVALID_ARGUMENT;
    }
    if (path[0] == '/') {
        status = lb_path_absolute(path, &resolved, error);
    } else {
        status = lb_path_resolve(kernel_source_dir, path, &resolved, error);
    }
    if (status == LB_OK) {
        /* The inspected file must stay inside the kernel tree: relative
         * ".." escapes, absolute paths elsewhere, and symlinks pointing
         * out are all refused (realpath resolves every component). */
        char *root_real = realpath(kernel_source_dir, NULL);
        char *file_real = realpath(resolved, NULL);
        if (root_real == NULL || file_real == NULL) {
            LB_ERROR_SET(error, LB_ERR_NOT_FOUND,
                         "kernel source file '%s' not found", resolved);
            status = LB_ERR_NOT_FOUND;
        } else {
            size_t root_length = strlen(root_real);
            int inside = strncmp(file_real, root_real, root_length) == 0
                && (file_real[root_length] == '/'
                    || file_real[root_length] == '\0');
            if (!inside) {
                LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                             "'%s' is outside kernel_source_dir '%s'",
                             path, kernel_source_dir);
                status = LB_ERR_INVALID_ARGUMENT;
            } else {
                free(resolved);
                resolved = file_real;
                file_real = NULL;
            }
        }
        free(root_real);
        free(file_real);
    }
    if (status == LB_OK) {
        status = lb_file_is_regular(resolved, &is_regular, error);
    }
    if (status == LB_OK && !is_regular) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND, "kernel source file '%s' not found",
                     resolved);
        status = LB_ERR_NOT_FOUND;
    }
    if (status == LB_OK) {
        status = lb_kernel_scan_file(resolved, symbols, error);
    }
    if (status == LB_OK) {
        for (i = 0; i < symbols->items.length; i++) {
            const lb_c_symbol *symbol = lb_vector_at_const(&symbols->items, i);
            if (fprintf(stream, "%zu\t%s\t%s\n", symbol->line, symbol->kind,
                        symbol->name) < 0) {
                LB_ERROR_SET(error, LB_ERR_IO, "cannot write inspect-file output");
                status = LB_ERR_IO;
                break;
            }
        }
    }
    free(resolved);
    return status;
}

/* ---- inspect-symbol ---------------------------------------------------- */

typedef struct scan_context {
    size_t depth;
    const char *symbol;
    const char *label;
    FILE *stream;
    size_t matches;
    lb_error *error;
} scan_context;

static lb_status report_occurrence(scan_context *context, const char *kind,
                                   size_t line)
{
    if (fprintf(context->stream, "%s:%zu: %s\n", context->label, line, kind) < 0) {
        LB_ERROR_SET(context->error, LB_ERR_IO, "cannot write inspect-symbol output");
        return LB_ERR_IO;
    }
    context->matches++;
    return LB_OK;
}

static lb_status inspect_tokens(const lb_vector *tokens, scan_context *context)
{
    size_t i;
    int brace_depth = 0;

    for (i = 0; i < tokens->length; i++) {
        const c_token *token = token_at(tokens, i);
        lb_status status;

        if (token_is(token, "{")) {
            brace_depth++;
            continue;
        }
        if (token_is(token, "}")) {
            if (brace_depth > 0) {
                brace_depth--;
            }
            continue;
        }
        if (token->is_macro) {
            if (strcmp(token->text, context->symbol) == 0) {
                status = report_occurrence(context, "macro", token->line);
                if (status != LB_OK) {
                    return status;
                }
            }
            continue;
        }
        if (!token_is_ident(token) || strcmp(token->text, context->symbol) != 0) {
            continue;
        }
        {
            const c_token *previous = (i > 0) ? token_at(tokens, i - 1) : NULL;
            const char *kind = "reference";

            if (token_is(previous, "struct") || token_is(previous, "union")
                || token_is(previous, "enum")) {
                kind = "tag";
            } else if (brace_depth == 0) {
                int is_function = 0;
                const char *function_kind = function_kind_at(tokens, i, &is_function);
                if (is_function && function_kind != NULL) {
                    kind = function_kind;
                }
            }
            {
                lb_status status = report_occurrence(context, kind, token->line);
                if (status != LB_OK) {
                    return status;
                }
            }
        }
    }
    return LB_OK;
}

static int has_source_suffix(const char *name)
{
    size_t length = strlen(name);

    return (length > 2 && strcmp(name + length - 2, ".c") == 0)
        || (length > 2 && strcmp(name + length - 2, ".h") == 0);
}

static int compare_strings(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;

    return strcmp(*a, *b);
}

static void free_names(lb_vector *names)
{
    size_t i;

    for (i = 0; i < names->length; i++) {
        char **slot = lb_vector_at(names, i);
        if (slot != NULL) {
            free(*slot);
        }
    }
    lb_vector_free(names);
}

static lb_status scan_path_recursive(const char *path, scan_context *context);

static lb_status scan_directory(const char *path, scan_context *context)
{
    DIR *directory;
    struct dirent *entry;
    lb_vector names;
    size_t i;
    lb_status status = LB_OK;

    lb_vector_init(&names, sizeof(char *));
    directory = opendir(path);
    if (directory == NULL) {
        LB_ERROR_SET(context->error, LB_ERR_IO, "cannot open '%s': %s", path,
                     strerror(errno));
        return LB_ERR_IO;
    }
    while ((entry = readdir(directory)) != NULL) {
        char *copy;
        if (entry->d_name[0] == '.') {
            continue;
        }
        copy = lb_strdup(entry->d_name, context->error);
        if (copy == NULL
            || lb_vector_push(&names, &copy, context->error) != LB_OK) {
            free(copy);
            status = LB_ERR_ALLOC;
            break;
        }
    }
    (void)closedir(directory);
    if (status == LB_OK && names.length > 1) {
        qsort(names.data, names.length, names.element_size, compare_strings);
    }
    for (i = 0; status == LB_OK && i < names.length; i++) {
        char *const *name = lb_vector_at_const(&names, i);
        char *child = NULL;

        status = lb_path_resolve(path, *name, &child, context->error);
        if (status == LB_OK) {
            status = scan_path_recursive(child, context);
        }
        free(child);
    }
    free_names(&names);
    return status;
}

static lb_status scan_path_recursive(const char *path, scan_context *context)
{
    struct stat info;
    lb_status status;

    if (lstat(path, &info) != 0) {
        LB_ERROR_SET(context->error, LB_ERR_IO, "cannot inspect '%s': %s", path,
                     strerror(errno));
        return LB_ERR_IO;
    }
    if (S_ISDIR(info.st_mode)) {
        lb_status dir_status;
        if (context->depth >= 64) {
            LB_ERROR_SET(context->error, LB_ERR_IO,
                         "directory nesting under '%s' is too deep", path);
            return LB_ERR_IO;
        }
        context->depth++;
        dir_status = scan_directory(path, context);
        context->depth--;
        return dir_status;
    }
    if (!S_ISREG(info.st_mode) || !has_source_suffix(path)) {
        return LB_OK;
    }

    {
        char *data = NULL;
        size_t length = 0;
        lb_vector tokens;

        status = lb_file_read_all(path, &data, &length, context->error);
        if (status != LB_OK) {
            return status;
        }
        status = tokenize(data, length, &tokens, context->error);
        free(data);
        if (status != LB_OK) {
            return status;
        }
        context->label = path;
        status = inspect_tokens(&tokens, context);
        token_list_free(&tokens);
        return status;
    }
}

lb_status lb_kernel_inspect_symbol(const char *kernel_source_dir,
                                   const char *symbol, FILE *stream,
                                   lb_error *error)
{
    scan_context context;
    char *root = NULL;
    lb_status status;

    if (kernel_source_dir == NULL || symbol == NULL || stream == NULL
        || symbol[0] == '\0') {
        LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                     "inspect-symbol requires a kernel directory, symbol, and stream");
        return LB_ERR_INVALID_ARGUMENT;
    }
    {
        const char *cursor = symbol;
        if (!ident_start(*cursor)) {
            LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                         "'%s' is not a C identifier", symbol);
            return LB_ERR_INVALID_ARGUMENT;
        }
        for (cursor++; *cursor != '\0'; cursor++) {
            if (!ident_char(*cursor)) {
                LB_ERROR_SET(error, LB_ERR_INVALID_ARGUMENT,
                             "'%s' is not a C identifier", symbol);
                return LB_ERR_INVALID_ARGUMENT;
            }
        }
    }
    status = lb_path_absolute(kernel_source_dir, &root, error);
    if (status != LB_OK) {
        return status;
    }
    context.depth = 0;
    context.symbol = symbol;
    context.label = "";
    context.stream = stream;
    context.matches = 0;
    context.error = error;
    status = scan_path_recursive(root, &context);
    free(root);
    if (status != LB_OK) {
        return status;
    }
    if (context.matches == 0) {
        LB_ERROR_SET(error, LB_ERR_NOT_FOUND,
                     "symbol '%s' was not found under '%s'", symbol,
                     kernel_source_dir);
        return LB_ERR_NOT_FOUND;
    }
    return LB_OK;
}
