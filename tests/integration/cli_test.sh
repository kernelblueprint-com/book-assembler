#!/bin/sh
# Integration tests for the linuxbook command-line interface.
# Usage: tests/integration/cli_test.sh /absolute/path/to/linuxbook
set -u

BIN=${1:?usage: cli_test.sh /path/to/linuxbook}
TMP_ROOT=${TMPDIR:-/tmp}
WORK=$(mktemp -d "$TMP_ROOT/linuxbook-cli-test.XXXXXX") || exit 1
trap 'rm -rf "$WORK"' EXIT HUP INT TERM
FAILURES=0

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    FAILURES=$((FAILURES + 1))
}

# expect_status EXPECTED_STATUS DESCRIPTION -- command [args...]
expect_status() {
    expected=$1
    description=$2
    shift 3
    "$@" >"$WORK/stdout" 2>"$WORK/stderr"
    actual=$?
    if [ "$actual" -ne "$expected" ]; then
        fail "$description (expected exit $expected, got $actual)"
        sed 's/^/    stderr: /' "$WORK/stderr" >&2
    fi
}

expect_stdout_contains() {
    if ! grep -Fq -- "$2" "$WORK/stdout"; then
        fail "$1 (missing stdout text: $2)"
    fi
}

expect_stderr_contains() {
    if ! grep -Fq -- "$2" "$WORK/stderr"; then
        fail "$1 (missing stderr text: $2)"
    fi
}

expect_stdout_empty() {
    if [ -s "$WORK/stdout" ]; then
        fail "$1 (stdout should be empty)"
    fi
}

# --- Version, help, and usage errors -------------------------------------
expect_status 0 "version command succeeds" -- "$BIN" version
expect_stdout_contains "version command output" "linuxbook "

expect_status 0 "--version option succeeds" -- "$BIN" --version
expect_stdout_contains "--version option output" "linuxbook "

expect_status 0 "help command succeeds" -- "$BIN" help
expect_stdout_contains "help output has usage" "Usage: linuxbook"

expect_status 0 "--help option succeeds" -- "$BIN" --help
expect_stdout_contains "--help output lists config" "config              Load and print"

expect_status 0 "command help succeeds" -- "$BIN" help build
expect_stdout_contains "command help shows usage" "Usage: linuxbook build"
expect_stdout_contains "command help shows status" "available in this build"

expect_status 2 "missing command is a usage error" -- "$BIN"
expect_stdout_empty "usage error writes no stdout"
expect_stderr_contains "missing command diagnostic" "missing command"
expect_stderr_contains "missing command prints usage" "Usage: linuxbook"

expect_status 2 "unknown command is a usage error" -- "$BIN" frobnicate
expect_stderr_contains "unknown command diagnostic" "unknown command 'frobnicate'"

expect_status 2 "unknown option is a usage error" -- "$BIN" --no-such-option
expect_stderr_contains "unknown option diagnostic" "unknown option '--no-such-option'"

expect_status 2 "--config without value is a usage error" -- "$BIN" --config
expect_stderr_contains "missing option value diagnostic" "option '--config' requires a path"

expect_status 2 "config rejects extra arguments" -- "$BIN" config extra
expect_stderr_contains "extra argument diagnostic" "wrong number of arguments for 'config'"

expect_status 2 "search requires a query" -- "$BIN" search
expect_stderr_contains "search arity diagnostic" "wrong number of arguments for 'search'"
expect_stderr_contains "search arity shows usage" "Usage: linuxbook search QUERY"

expect_status 2 "search rejects two queries" -- "$BIN" search one two

# --- Configuration loading through the CLI --------------------------------
cat >"$WORK/custom.conf" <<EOF
# Integration test configuration
title = Integration Book
language = en
source_dir = src
output_dir = out
EOF

expect_status 0 "config command loads custom config" -- "$BIN" --config "$WORK/custom.conf" config
expect_stdout_contains "config path shown" "config = $WORK/custom.conf"
expect_stdout_contains "custom title shown" "title = Integration Book"
expect_stdout_contains "relative source_dir resolved" "source_dir = $WORK/src"
expect_stdout_contains "relative output_dir resolved" "output_dir = $WORK/out"
expect_stdout_contains "unset kernel_source_dir shown" "kernel_source_dir = (unset)"

expect_status 0 "--config=PATH form works" -- "$BIN" "--config=$WORK/custom.conf" config
expect_stdout_contains "inline config option loads title" "title = Integration Book"

cat >"$WORK/dotted.conf" <<EOF
source_dir = docs/./manual/../chapters
output_dir = ../published
kernel_source_dir = ../linux
EOF

expect_status 0 "config normalizes paths" -- "$BIN" --config "$WORK/dotted.conf" config
expect_stdout_contains "dot segments folded" "source_dir = $WORK/docs/chapters"
expect_stdout_contains "parent output directory" "output_dir = $(dirname "$WORK")/published"
expect_stdout_contains "parent kernel directory" "kernel_source_dir = $(dirname "$WORK")/linux"

cat >"$WORK/bad.conf" <<EOF
title = Broken
unknown_key = value
EOF

expect_status 1 "unknown config key fails" -- "$BIN" --config "$WORK/bad.conf" config
expect_stdout_empty "failed config writes no stdout"
expect_stderr_contains "unknown key names file and line" "bad.conf:2: unknown key 'unknown_key'"
expect_stderr_contains "error includes diagnostic context" "linuxbook: error: configuration:"

expect_status 1 "missing config file fails" -- "$BIN" --config "$WORK/missing.conf" config
expect_stdout_empty "missing config writes no stdout"
expect_stderr_contains "missing file diagnostic" "cannot open configuration"

# Relative config paths are resolved against the current directory for the
# config file itself, and against the config file for declared paths.
(
    cd "$WORK" || exit 1
    printf 'title = Relative Config\n' >relative.conf
    "$BIN" --config relative.conf config >stdout 2>stderr
    status=$?
    if [ "$status" -ne 0 ]; then
        printf 'FAIL: relative config path did not load (exit %s)\n' "$status" >&2
        exit 1
    fi
    if ! grep -Fq "source_dir = $WORK/book" stdout; then
        printf 'FAIL: default source_dir not resolved against config directory\n' >&2
        exit 1
    fi
    if ! grep -Fq "config = $WORK/relative.conf" stdout; then
        printf 'FAIL: config path was not made absolute\n' >&2
        exit 1
    fi
)
if [ "$?" -ne 0 ]; then
    FAILURES=$((FAILURES + 1))
fi

# --- Publishing pipeline on a temporary fixture book ----------------------
BOOK="$WORK/book"
KERNEL="$WORK/kernel"
mkdir -p "$BOOK/chapters" "$KERNEL/include"
cat >"$BOOK/book.conf" <<EOF
# Integration fixture book; the repository itself ships no chapters.
title = Systems Test Book
language = en
source_dir = .
output_dir = ../published
kernel_source_dir = ../kernel
EOF
cat >"$BOOK/index.html" <<'EOF'
<!doctype html><html><body><main><h1>Welcome</h1><p>Welcome to the systems test.</p></main></body></html>
EOF
cat >"$BOOK/chapters/01-intro.html" <<'EOF'
<article class="chapter" id="intro" data-chapter="1" data-category="Foundations" data-complexity="1">
<h1>Introduction</h1>
<p class="chapter-description">Start here.</p>
<p id="first">See <a href="#first">this paragraph</a>.</p>
</article>
EOF
cat >"$BOOK/chapters/02-memory.html" <<'EOF'
<article class="chapter" id="memory" data-chapter="2" data-category="Memory" data-complexity="2" data-prerequisites="intro" data-kernel-symbol="kmalloc">
<h1>Memory Management</h1>
<p>Memory management and virtual memory.</p>
</article>
EOF

expect_status 0 "validate accepts a valid fixture book" -- "$BIN" --config "$BOOK/book.conf" validate
expect_stdout_contains "validate reports the chapter count" "ok - 2 chapter(s) validated"

expect_status 0 "toc lists chapters" -- "$BIN" --config "$BOOK/book.conf" toc
expect_stdout_contains "toc includes the first chapter" "1  Introduction  [Foundations]  intro"
expect_stdout_contains "toc includes the second chapter" "2  Memory Management  [Memory]  memory"

expect_status 0 "index builds the search index" -- "$BIN" --config "$BOOK/book.conf" index
expect_stdout_contains "index names its output" "search-index.tsv"

expect_status 0 "search finds indexed chapters" -- "$BIN" --config "$BOOK/book.conf" search "memory"
expect_stdout_contains "search result links the chapter" "chapters/memory.html"
if grep -Fq "chapters/intro.html" "$WORK/stdout"; then
    fail "search returned a chapter without the query term"
fi

expect_status 0 "search requires every query term" -- "$BIN" --config "$BOOK/book.conf" search "memory virtual"
if grep -Fq "chapters/intro.html" "$WORK/stdout"; then
    fail "multi-term search returned a chapter missing a term"
fi

expect_status 1 "search without matches fails" -- "$BIN" --config "$BOOK/book.conf" search "zzzznomatch"
expect_stderr_contains "search miss diagnostic" "no chapter matches"

cat >"$WORK/noindex.conf" <<EOF
output_dir = noindex-out
EOF
expect_status 1 "search without an index fails" -- "$BIN" --config "$WORK/noindex.conf" search memory
expect_stderr_contains "missing index diagnostic" "no search index at"

expect_status 0 "build renders the fixture book" -- "$BIN" --config "$BOOK/book.conf" build
expect_stdout_contains "build reports chapters" "built 2 chapter(s) into $WORK/published"
if [ ! -f "$WORK/published/index.html" ]; then
    fail "build did not write index.html"
fi
if [ ! -f "$WORK/published/toc.html" ]; then
    fail "build did not write toc.html"
fi
if [ ! -f "$WORK/published/chapters/memory.html" ]; then
    fail "build did not write chapters/memory.html"
fi
if [ ! -f "$WORK/published/assets/css/main.css" ]; then
    fail "build did not write the stylesheet"
fi
if [ ! -f "$WORK/published/search-index.tsv" ]; then
    fail "build did not write the search index"
fi
if ! grep -Fq "Welcome to the systems test." "$WORK/published/index.html"; then
    fail "rendered index page is missing index.html content"
fi
if ! grep -Fq 'href="../chapters/intro.html"' "$WORK/published/chapters/memory.html"; then
    fail "rendered chapter is missing its previous-chapter link"
fi
if ! grep -Fq 'data-prerequisites="intro"' "$WORK/published/chapters/memory.html"; then
    fail "rendered chapter dropped the article attributes"
fi

expect_status 0 "chapter renders a single chapter" -- "$BIN" --config "$BOOK/book.conf" chapter memory
expect_stdout_contains "chapter output is a complete HTML document" "<!DOCTYPE html>"
expect_stdout_contains "chapter output contains its heading" "Memory Management"
expect_stdout_contains "chapter output links the stylesheet" "../assets/css/main.css"

expect_status 1 "chapter reports an unknown id" -- "$BIN" --config "$BOOK/book.conf" chapter nope
expect_stderr_contains "unknown chapter diagnostic" "chapter 'nope' not found"

# Invalid metadata, links and prerequisites are collected, and build refuses.
BN="$WORK/badbook"
mkdir -p "$BN/chapters"
cat >"$BN/book.conf" <<EOF
title = Broken Book
source_dir = .
output_dir = ../bad-output
EOF
cat >"$BN/chapters/01-bad.html" <<'EOF'
<article class="chapter" id="Bad ID" data-complexity="9" data-prerequisites="missing">
<h1>Broken</h1><a href="#missing">nowhere</a><p id="x">a</p><p id="x">b</p>
</article>
EOF
expect_status 1 "validate rejects a broken book" -- "$BIN" --config "$BN/book.conf" validate
expect_stdout_empty "failed validation writes no stdout"
expect_stderr_contains "missing chapter number reported" "missing data-chapter"
expect_stderr_contains "bad complexity reported" "data-complexity must be"
expect_stderr_contains "missing prerequisite reported" "prerequisite 'missing'"
expect_stderr_contains "duplicate element id reported" "duplicate element id 'x'"
expect_stderr_contains "missing fragment reported" "missing fragment '#missing'"
expect_stderr_contains "validation failure summary" "validation failed"

expect_status 1 "build refuses an invalid book" -- "$BIN" --config "$BN/book.conf" build
expect_stderr_contains "build reports validation failure" "validation failed"
if [ -e "$WORK/bad-output" ]; then
    fail "failed build created an output directory"
fi

# --- Kernel analyzer on a temporary kernel tree ---------------------------
cat >"$KERNEL/sample.c" <<'EOF'
#include <linux/example.h>
#define MAX_ITEMS 16
struct task_info { int pid; };
typedef unsigned long flags_t;
static int helper(int value);
static int helper(int value) { return value + MAX_ITEMS; }
void caller(void) { const char *s = "helper MAX_ITEMS"; /* helper */ helper(1); }
EOF
cat >"$KERNEL/include/example.h" <<'EOF'
struct extra_info { int field; };
EOF

expect_status 0 "inspect-file scans a kernel source file" -- "$BIN" --config "$BOOK/book.conf" inspect-file sample.c
expect_stdout_contains "inspect-file reports a macro" "2	macro	MAX_ITEMS"
expect_stdout_contains "inspect-file reports a struct" "3	struct	task_info"
expect_stdout_contains "inspect-file reports a typedef" "4	typedef	flags_t"
expect_stdout_contains "inspect-file reports a function definition" "6	function	helper"

expect_status 0 "inspect-symbol finds occurrences" -- "$BIN" --config "$BOOK/book.conf" inspect-symbol helper
expect_stdout_contains "inspect-symbol reports the declaration" "sample.c:5: declaration"
expect_stdout_contains "inspect-symbol reports the definition" "sample.c:6: function"
expect_stdout_contains "inspect-symbol reports the call" "sample.c:7: reference"
if grep -Fq "MAX_ITEMS" "$WORK/stdout"; then
    fail "inspect-symbol mixed in an unrelated symbol"
fi

expect_status 0 "inspect-symbol scans subdirectories" -- "$BIN" --config "$BOOK/book.conf" inspect-symbol extra_info
expect_stdout_contains "inspect-symbol reaches headers" "include/example.h:1: tag"

expect_status 1 "inspect-symbol reports unknown symbols" -- "$BIN" --config "$BOOK/book.conf" inspect-symbol no_such_symbol
expect_stderr_contains "unknown symbol diagnostic" "was not found under"

expect_status 1 "inspect-symbol rejects invalid identifiers" -- "$BIN" --config "$BOOK/book.conf" inspect-symbol 9bad
expect_stderr_contains "invalid identifier diagnostic" "is not a C identifier"

expect_status 1 "inspect-file reports missing files" -- "$BIN" --config "$BOOK/book.conf" inspect-file nope.c
expect_stderr_contains "missing kernel file diagnostic" "not found"

expect_status 1 "kernel commands require kernel_source_dir" -- "$BIN" --config "$WORK/custom.conf" inspect-symbol task_struct
expect_stderr_contains "unset kernel directory diagnostic" "kernel_source_dir is not set"

expect_status 2 "inspect-symbol still validates arity" -- "$BIN" --config "$BOOK/book.conf" inspect-symbol
expect_stderr_contains "inspect-symbol arity diagnostic" "wrong number of arguments for 'inspect-symbol'"

expect_status 1 "failed command loads config first" -- "$BIN" --config "$WORK/missing.conf" build
expect_stderr_contains "missing config reported before the command runs" "cannot open configuration"


# --- new-chapter scaffolding and stats ------------------------------------
NEWBOOK="$WORK/newbook"
mkdir -p "$NEWBOOK"
cat >"$NEWBOOK/book.conf" <<'EOF'
title = Scaffold Book
source_dir = .
output_dir = ../newbook-out
EOF

expect_status 0 "new-chapter creates the first chapter" -- "$BIN" --config "$NEWBOOK/book.conf" new-chapter intro "Introduction" --category Foundations --complexity 1
expect_stdout_contains "new-chapter reports the created file" "01-intro.html"
if [ ! -f "$NEWBOOK/chapters/01-intro.html" ]; then
    fail "new-chapter did not create chapters/01-intro.html"
fi
expect_status 0 "new-chapter numbers the next chapter" -- "$BIN" --config "$NEWBOOK/book.conf" new-chapter memory "Memory & Pages" --category Memory --complexity 3 --prerequisites intro
expect_stdout_contains "second chapter is numbered 02" "02-memory.html"
if ! grep -Fq 'Memory &amp; Pages' "$NEWBOOK/chapters/02-memory.html"; then
    fail "new-chapter did not escape the title"
fi
expect_status 1 "new-chapter refuses a duplicate id" -- "$BIN" --config "$NEWBOOK/book.conf" new-chapter intro "Again"
expect_stderr_contains "duplicate id diagnostic" "already exists"
expect_status 2 "new-chapter rejects a bad slug" -- "$BIN" --config "$NEWBOOK/book.conf" new-chapter "../evil" "Evil"
expect_status 0 "scaffolded book validates" -- "$BIN" --config "$NEWBOOK/book.conf" validate
expect_status 0 "scaffolded book builds" -- "$BIN" --config "$NEWBOOK/book.conf" build
expect_status 0 "stats reports the book" -- "$BIN" --config "$NEWBOOK/book.conf" stats
expect_stdout_contains "stats chapter count" "chapters = 2"
expect_stdout_contains "stats category count" "category[Memory] = 1"

# inspect-file must stay inside the kernel tree
expect_status 1 "inspect-file refuses parent escape" -- "$BIN" --config "$BOOK/book.conf" inspect-file ../custom.conf
expect_stderr_contains "escape diagnostic" "outside kernel_source_dir"
expect_status 1 "inspect-file refuses absolute path outside tree" -- "$BIN" --config "$BOOK/book.conf" inspect-file /etc/hostname
expect_stderr_contains "absolute escape diagnostic" "outside kernel_source_dir"

# --- Default configuration shipped with the repository --------------------
if [ -f book/book.conf ]; then
    expect_status 0 "default book config loads" -- "$BIN" config
    expect_stdout_contains "default title" "title = Linux Internals"
    expect_stdout_contains "default language" "language = en"
else
    fail "book/book.conf is missing"
fi

if [ "$FAILURES" -ne 0 ]; then
    printf 'integration tests: %d failure(s)\n' "$FAILURES" >&2
    exit 1
fi
printf 'ok - cli integration (%s)\n' "$BIN"
exit 0
