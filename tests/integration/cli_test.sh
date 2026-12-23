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
expect_stdout_contains "command help shows status" "not available yet"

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

# --- Commands that are intentionally unavailable in Milestone 1 -----------
expect_status 3 "build reports missing HTML backend" -- "$BIN" --config "$WORK/custom.conf" build
expect_stdout_empty "unavailable build writes no stdout"
expect_stderr_contains "build diagnostic mentions HTML5" "no HTML5 parser backend is linked"
expect_stderr_contains "build diagnostic names command" "'build' is not available"

for command in validate toc index; do
    expect_status 3 "$command reports unavailability" -- "$BIN" --config "$WORK/custom.conf" "$command"
    expect_stdout_empty "unavailable $command writes no stdout"
    expect_stderr_contains "$command diagnostic context" "not implemented"
done

expect_status 3 "search reports unavailability" -- "$BIN" --config "$WORK/custom.conf" search "memory management"
expect_stderr_contains "search diagnostic names index" "generated index"

expect_status 2 "unavailable command still checks arity" -- "$BIN" --config "$WORK/custom.conf" chapter
expect_stderr_contains "chapter arity diagnostic" "wrong number of arguments for 'chapter'"

expect_status 3 "chapter reports unavailability" -- "$BIN" --config "$WORK/custom.conf" chapter process-management
expect_status 3 "inspect-symbol reports unavailability" -- "$BIN" --config "$WORK/custom.conf" inspect-symbol task_struct
expect_status 3 "inspect-file reports unavailability" -- "$BIN" --config "$WORK/custom.conf" inspect-file include/linux/sched.h

expect_status 1 "unavailable command loads config first" -- "$BIN" --config "$WORK/missing.conf" build
expect_stderr_contains "missing config reported before unavailability" "cannot open configuration"

# An unavailable command must not claim success or write a partial artifact.
if [ -e "$WORK/out" ]; then
    fail "unavailable build created an output directory"
fi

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
