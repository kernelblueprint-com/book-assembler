#!/bin/sh
# Check staged installation: binary, man page, completions, and uninstall.
# Usage: tests/integration/release_test.sh /absolute/path/to/linuxbook
set -u

BIN=${1:?usage: release_test.sh /absolute/path/to/linuxbook}
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP_ROOT=${TMPDIR:-/tmp}
WORK=$(mktemp -d "$TMP_ROOT/linuxbook-release-test.XXXXXX") || exit 1
trap 'rm -rf "$WORK"' EXIT HUP INT TERM
STAGE="$WORK/stage"
PREFIX=/usr/local
FAILURES=0

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    FAILURES=$((FAILURES + 1))
}

make -C "$ROOT" install DESTDIR="$STAGE" PREFIX="$PREFIX" BIN="$BIN" >/dev/null 2>"$WORK/make.err"
if [ "$?" -ne 0 ]; then
    fail "make install failed"
    sed 's/^/    /' "$WORK/make.err" >&2
fi

INSTALLED_BIN="$STAGE$PREFIX/bin/linuxbook"
MAN_PAGE="$STAGE$PREFIX/share/man/man1/linuxbook.1"
BASH_COMPLETION="$STAGE$PREFIX/share/bash-completion/completions/linuxbook"
ZSH_COMPLETION="$STAGE$PREFIX/share/zsh/site-functions/_linuxbook"

if [ ! -x "$INSTALLED_BIN" ]; then
    fail "installed binary is missing or not executable"
else
    version_output=$("$INSTALLED_BIN" version 2>&1)
    case "$version_output" in
        "linuxbook "*) ;;
        *) fail "installed binary did not report its version: $version_output" ;;
    esac
fi

if [ ! -f "$MAN_PAGE" ]; then
    fail "man page was not installed"
else
    grep -Fq '.TH LINUXBOOK 1' "$MAN_PAGE" || fail "man page is missing its TH header"
    for command in config build validate toc index search chapter inspect-symbol inspect-file version help; do
        escaped=$(printf '%s' "$command" | sed 's/-/\\-/g')
        grep -Fq " $escaped" "$MAN_PAGE" || fail "man page does not document '$command'"
    done
fi

if [ ! -f "$BASH_COMPLETION" ]; then
    fail "bash completion was not installed"
else
    grep -Fq '_linuxbook_completions' "$BASH_COMPLETION" \
        || fail "bash completion is missing its entry function"
    if command -v bash >/dev/null 2>&1; then
        bash -n "$BASH_COMPLETION" 2>"$WORK/bash.err" \
            || { fail "bash completion has a syntax error"; sed 's/^/    /' "$WORK/bash.err" >&2; }
    fi
fi

if [ ! -f "$ZSH_COMPLETION" ]; then
    fail "zsh completion was not installed"
else
    grep -Fq '#compdef linuxbook' "$ZSH_COMPLETION" \
        || fail "zsh completion is missing its compdef header"
    if command -v zsh >/dev/null 2>&1; then
        zsh -n "$ZSH_COMPLETION" 2>"$WORK/zsh.err" \
            || { fail "zsh completion has a syntax error"; sed 's/^/    /' "$WORK/zsh.err" >&2; }
    fi
fi

if [ "$FAILURES" -eq 0 ]; then
    make -C "$ROOT" uninstall DESTDIR="$STAGE" PREFIX="$PREFIX" >/dev/null 2>&1
    if [ "$?" -ne 0 ]; then
        fail "make uninstall failed"
    fi
    for path in "$INSTALLED_BIN" "$MAN_PAGE" "$BASH_COMPLETION" "$ZSH_COMPLETION"; do
        if [ -e "$path" ]; then
            fail "uninstall left $path behind"
        fi
    done
fi

if [ "$FAILURES" -ne 0 ]; then
    printf 'release tests: %d failure(s)\n' "$FAILURES" >&2
    exit 1
fi
printf 'ok - release packaging\n'
exit 0
