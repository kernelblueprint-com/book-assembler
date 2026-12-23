# Linux Internals Book & Pure C Publishing Engine

A documentation platform for a Linux kernel internals book. The publishing engine,
HTML parser boundary, validation, indexing, kernel source analyzer, and CLI are
written in C17. The book is authored in semantic HTML5 and styled with CSS3. Make
orchestrates builds and tests.

**Current status: Milestone 1 (project foundation) is complete.** The CLI,
configuration loader, error model, dynamic string/vector utilities, path handling,
HTML parser boundary, and test infrastructure are implemented and tested. The
publishing pipeline and kernel analyzer are planned for later milestones and are
not stubbed as working features. See [Current limitations](#current-limitations)
and [Milestones](#milestones).

## Quick start

Requirements: a C17 compiler, GNU Make, GNU `ar`, a POSIX shell, and a POSIX
environment (Linux is the target). There are no third-party dependencies yet.

```sh
make                 # build build/bin/linuxbook
make test            # unit tests + CLI integration tests
./build/bin/linuxbook version
./build/bin/linuxbook config
```

The default configuration is [`book/book.conf`](book/book.conf):

```sh
./build/bin/linuxbook --config book/book.conf config
```

Example output (paths are absolute because they are resolved against the
configuration file's directory):

```text
config = /home/user/linux-internals/book/book.conf
title = Linux Internals
language = en
source_dir = /home/user/linux-internals/book
output_dir = /home/user/linux-internals/output
kernel_source_dir = (unset)
```

## What works in Milestone 1

- **CLI** (`engine/src/main.c`): global `--config` / `--config=PATH` options,
  `help`, `version`, and `config` commands; deterministic exit codes; per-command
  arity checks; explicit "not available" diagnostics for later commands.
- **Configuration** (`engine/src/config.c`, `engine/src/path.c`): strict line-based
  `key = value` parser, comments, duplicate/unknown-key detection with file and
  line diagnostics, defaults, optional kernel source directory, and lexical
  resolution/normalization of paths relative to the config file.
- **Error model** (`engine/src/error.c`): status codes, caller-owned diagnostics
  with message plus source `file:line`, and consistent `linuxbook: error:` output.
- **Memory, strings, vectors** (`memory.c`, `string.c`, `vector.c`): checked
  allocation wrappers with overflow detection, a growable NUL-terminated string,
  and a generic contiguous vector. All allocation-owning APIs document ownership.
- **HTML parser boundary** (`engine/include/html_parser.h`,
  `engine/src/html_parser.c`): a backend vtable, wrapper-enforced lifetime and
  output rules, and an honest "no parser linked" result until the backend is
  integrated in Milestone 2. No regex or naive string scanning is used for HTML.
- **Tests**: 348 unit assertions across seven suites plus CLI integration tests.
  The suite runs cleanly under AddressSanitizer and UndefinedBehaviorSanitizer
  when the compiler's sanitizer runtime is installed.

### Commands currently available

| Command | Milestone 1 behavior |
| --- | --- |
| `linuxbook config` | Loads and prints the effective configuration. |
| `linuxbook version` | Prints `linuxbook 0.1.0`. |
| `linuxbook help [COMMAND]` | Prints general or per-command help. |
| `linuxbook build` | Exit 3: no HTML parser backend is linked yet (Milestone 2). |
| `linuxbook validate`, `toc`, `index` | Exit 3: Milestone 3. |
| `linuxbook search QUERY`, `chapter ID` | Exit 3: Milestone 3. |
| `linuxbook inspect-symbol SYMBOL`, `inspect-file PATH` | Exit 3: Milestone 4. |

Commands listed as Milestone 2+ still validate their argument count and load the
configuration before reporting that they are unavailable. In particular, `build`
checks `lb_html_parser_default_backend()` at runtime and reports the missing
backend; it never claims to have parsed or generated anything.

```sh
./build/bin/linuxbook help
./build/bin/linuxbook help search
./build/bin/linuxbook search "memory management"; echo "exit=$?"
# exit=3 in Milestone 1, with a diagnostic explaining that the index is missing
```

Exit codes are stable: `0` success, `1` runtime/configuration error, `2` usage
error, `3` feature not yet available in this build.

## Building

```sh
make                         # default build with CC=cc, -O2 -g
make CC=clang                # choose a compiler
make CFLAGS="-O0 -g3"        # caller flags are preserved; required flags still apply
make -j4                     # parallel build
make clean                   # remove generated object files, libraries, binaries
make distclean               # clean, and remove generated output/ artifacts
make install PREFIX=/usr/local DESTDIR=/tmp/stage
```

The project always appends the strict baseline flags:
`-std=c17 -Wall -Wextra -Wpedantic -Werror`, plus `-D_POSIX_C_SOURCE=200809L`.
`CPPFLAGS`, `CFLAGS`, `LDFLAGS`, `LDLIBS`, `BUILD_DIR`, and `CONFIG` are
overridable. Header dependency files are generated with `-MMD -MP` and included
automatically. The installed executable is `$(DESTDIR)$(PREFIX)/bin/linuxbook`.

### Make targets for book work

`make build-book`, `make validate`, `make toc`, and `make index` invoke the
corresponding CLI commands using `CONFIG` (default `book/book.conf`). They are
wired end-to-end but exit with status 3 in Milestone 1 because the parser and
publishing stages are not implemented yet. They are not no-op targets.

### Sanitizers

```sh
make clean
make CC=clang SANITIZE=address,undefined test
```

`SANITIZE=address,undefined` adds `-fsanitize=address,undefined` to compilation
and linking. On the development machine used for Milestone 1, GCC 14 did not have
`libasan`/`libubsan` installed, while Clang 21 did; the Clang sanitizer run passed
all tests. With a complete GCC runtime, `make SANITIZE=address,undefined test`
works without changing `CC`.

`make CFLAGS="-O0 -g -fanalyzer" BUILD_DIR=build-analyzer all` is also supported
and produced no GCC static-analyzer findings for the Milestone 1 sources.

## Testing

```sh
make test
```

Unit tests are standalone C executables under `tests/unit/`, one per module, built
against `build/liblinuxbook.a`. They use the header-only harness in
`tests/unit/test_harness.h` and report per-suite check counts.

| Suite | Focus |
| --- | --- |
| `test_error.c` | Status names, diagnostic formatting/truncation, file/line output, clearing, NULL tolerance. |
| `test_memory.c` | Zero-sized allocations, zeroed calloc, multiplication overflow, failed realloc preserving the old block, bounded duplication. |
| `test_string.c` | Growth, formatting, clear/reserve semantics, overflow, embedded state invariants, defensive NULL handling. |
| `test_vector.c` | Typed growth, bounds checks, pop/clear/free, large reserve failure, zero element size rejection. |
| `test_path.c` | Absolute normalization, `..` clamping at `/`, directory extraction, base-relative resolution, invalid arguments. |
| `test_config.c` | Defaults, comments, CRLF, whitespace, literal `#`, path resolution, unknown/duplicate/malformed keys with line numbers, missing files, state cleanup after failure, print order. |
| `test_html_parser.c` | Missing production backend, invalid backend descriptors, backend callback dispatch, document lifetime, backend error propagation, contract violation detection, parser reuse after failure. |

`tests/integration/cli_test.sh` drives the built binary as a black box: help and
version, usage errors, `config` with relative/absolute/dotted paths, missing,
unknown, and malformed config files, arity checks, and the exit-3 diagnostics for
unavailable commands. The script never writes into the repository; it uses a
temporary directory removed by a trap.

To run a single unit test after building:

```sh
./build/tests/unit/test_config
sh tests/integration/cli_test.sh "$PWD/build/bin/linuxbook"
```

## Configuration reference

The parser accepts UTF-8/ASCII text with one `key = value` setting per line.

- Leading and trailing ASCII whitespace around keys and values is ignored.
- A line whose first non-whitespace byte is `#` is a comment. Blank lines are
  ignored. Inline comments are **not** stripped: `title = C# Internals` means
  exactly that.
- Keys are case-sensitive and may appear at most once. Unknown, duplicate, empty,
  or malformed entries are errors.
- Values are non-empty. Quoting is not processed; quotes are literal characters.
- Relative directory values are resolved against the directory containing the
  configuration file and normalized lexically (`.` and `..` components are folded,
  including at the root). The paths are absolute but need not exist yet.
- The configuration file path itself is also made absolute relative to the current
  working directory.

| Key | Required | Default | Meaning |
| --- | --- | --- | --- |
| `title` | no | `Linux Internals` | Book title, stored verbatim. |
| `language` | no | `en` | Book language tag, stored verbatim. |
| `source_dir` | no | `book` | Directory containing book source documents. |
| `output_dir` | no | `output` | Directory for generated HTML output. |
| `kernel_source_dir` | no | unset | Optional Linux kernel source tree. |

A failed `lb_config_load()` releases all partial state and leaves the `lb_config`
zeroed. Diagnostics identify the bad configuration line, for example:

```text
linuxbook: error: configuration: /path/book.conf:2: unknown key 'titel' (engine/src/config.c:213)
```

The trailing parenthesized location is the linuxbook source site that detected the
problem; the configuration file and line are at the start of the message. The exact
source line number can differ by compiler when a diagnostic macro invocation spans
several source lines.

## Architecture and design decisions

```text
book source (HTML5, later milestones)
        |
        v
HTML parser boundary (html_parser.h)  <-- replaceable backend; Lexbor planned
        |
        v
document model / validation / index / renderer (Milestones 2-3)
        |
        v
output/ (complete, standalone offline, print-friendly HTML + assets)
```

Milestone 1 implements the foundation beneath that pipeline:

1. **One core static library, one small executable.** `engine/src/*.c` excluding
   `main.c` builds `build/liblinuxbook.a`; `main.c` is the only CLI entry point.
   Later tools and tests link the same library. Public headers live in
   `engine/include/`, separate from implementations.
2. **Parser boundary, not a parser stub.** `lb_html_parser_backend` is a vtable
   with `create`, `destroy`, `parse`, and `document_destroy` callbacks. The wrapper
   validates backend descriptors, owns parser state, clears output pointers on
   failure, and turns a contract violation (success with no document) into
   `LB_ERR_INTERNAL`. `lb_html_document` is opaque so callers do not depend on the
   backend's tree type. The default backend function currently returns `NULL`;
   Milestone 2 plugs Lexbor in there and fills the engine-owned document model.
   The tests exercise the boundary with a mock backend.
3. **Explicit ownership.** `lb_string`, `lb_vector`, `lb_config`, path outputs, and
   parser/documents all document who frees what. Error objects and `lb_error`
   diagnostics own no heap memory, so error paths cannot leak. Allocation wrappers
   centralize overflow checks and always leave the old block intact when a resize
   fails.
4. **No mutable global state in the library or CLI.** State is passed explicitly.
   The only static mutable object is a lifecycle log in `test_html_parser.c`, which
   exists solely because the backend `create` callback has no user-data parameter.
5. **Header names and libc.** The public header `engine/include/string.h` would
   shadow libc's `<string.h>` if the directory were passed with `-I`. The Makefile
   uses `-iquote engine/include` instead: quoted project includes (`"string.h"`,
   `"error.h"`) find engine headers, while angle-bracket system includes
   (`<string.h>`, `<stdlib.h>`) still find libc. No renaming hacks are needed.
6. **No naive HTML processing.** Nothing in the project tokenizes or "parses" HTML
   with string searches or regular expressions. Milestone 1 does no HTML
   processing at all; Milestone 2 must integrate a standards-aware HTML5 parser
   behind the boundary.
7. **Lexical paths, no filesystem surprises.** Configuration paths are resolved and
   normalized without requiring targets to exist; `output_dir` is allowed to be
   absent before a build. Files are only opened for the configuration file itself.
8. **Reproducible, strict build.** Required warning/standard flags are appended to
   caller-provided flags rather than replaced. `-MMD -MP` dependency tracking
   avoids stale objects. The library is archived deterministically (`ar rcsD`).
   Builds do not fetch code or require Python.

### Error and allocation conventions

- Functions that can fail return `lb_status`; `LB_OK` is zero.
- An optional trailing `lb_error *` receives a diagnostic. Passing `NULL` discards
  it safely. A function does not clear the error object on success, so inspect the
  error only when the returned status is not `LB_OK`; call `lb_error_clear()` first
  if the object is reused for several calls.
- `LB_ERROR_SET(error, code, fmt, ...)` records the caller's `__FILE__` and
  `__LINE__`. Messages longer than 511 bytes are truncated and NUL-terminated.
- Allocation helpers in `memory.h` return `NULL` on failure and never abort the
  process. An allocation of zero bytes still returns a unique pointer when
  successful.
- `lb_vector_at()` returns `NULL` for out-of-range access; pointers into a vector
  are invalidated by growth.

## Repository layout

```text
linux-internals/
├── README.md
├── LICENSE
├── Makefile
├── .gitignore
├── book/
│   ├── book.conf                  # effective configuration for the book
│   └── chapters/                  # chapter HTML files arrive in later milestones
├── assets/
│   ├── css/                       # main.css, print.css, code.css (later)
│   ├── images/                    # (later)
│   └── diagrams/                  # (later)
├── engine/
│   ├── include/
│   │   ├── config.h
│   │   ├── error.h
│   │   ├── html_parser.h
│   │   ├── memory.h
│   │   ├── path.h
│   │   ├── string.h
│   │   └── vector.h
│   └── src/
│       ├── config.c
│       ├── error.c
│       ├── html_parser.c
│       ├── main.c
│       ├── memory.c
│       ├── path.c
│       ├── string.c
│       └── vector.c
├── kernel-analyzer/               # scanner, symbol/source index, dependencies (M4)
│   ├── include/
│   └── src/
├── tools/                         # build-book, validate-book, generate-toc, ... (M3-M4)
├── tests/
│   ├── unit/
│   │   ├── test_harness.h
│   │   ├── test_config.c
│   │   ├── test_error.c
│   │   ├── test_html_parser.c
│   │   ├── test_memory.c
│   │   ├── test_path.c
│   │   ├── test_string.c
│   │   └── test_vector.c
│   ├── integration/
│   │   └── cli_test.sh
│   └── fixtures/
├── build/                         # generated objects, library, binary (ignored)
└── output/                        # generated book output (ignored)
```

The planned future headers (`document.h`, `tokenizer.h`, `ast.h`, `chapter.h`, etc.)
are **not** present as empty placeholders; each is added with real implementation
and tests in its milestone.

## Current limitations

These are intentionally outside Milestone 1:

- **No HTML5 parser backend is linked.** `lb_html_parser_default_backend()` returns
  `NULL`; `lb_html_parser_create(NULL, ...)` returns `LB_ERR_UNSUPPORTED`.
  Consequently `build`, `validate`, `toc`, `index`, `search`, and `chapter` exit
  with status 3.
- **No book chapters, index page, CSS, or diagrams are authored yet.** Only the
  book configuration file exists under `book/`; `assets/` and `book/chapters/` are
  reserved by empty directories.
- **No document model, metadata extraction, chapter discovery, TOC generation,
  link/image validation, indexing, or rendering.** These belong to Milestones 2-3.
- **No kernel analyzer or kernel source tree scanner.** `kernel-analyzer/` and
  `tools/` contain only placeholders for their future files.
- **No install-time man page or shell completions.** `make install` installs the
  `linuxbook` binary only.
- Configuration parsing is deliberately small (flat `key = value`, no includes, no
  environment expansion, no quoted values). It can be extended later without
  changing callers.
- Sanitizer availability depends on the compiler runtime installed on the host;
  see [Sanitizers](#sanitizers).

## Milestones

- **Milestone 1 — Project foundation (complete):** directory structure, Makefile,
  CLI, config, errors, memory/string/vector/path utilities, HTML parser interface,
  unit and integration tests.
- **Milestone 2 — HTML integration (next):** integrate Lexbor (or another
  standards-aware C HTML5 parser) as the default backend; load HTML documents;
  build a backend-independent document representation; discover chapters; extract
  `<article>` metadata (`data-chapter`, `data-category`, `data-kernel-symbol`,
  `data-kernel-file`, `data-kernel-version`, `data-complexity`,
  `data-prerequisites`); make `linuxbook build` load and report parsed documents.
- **Milestone 3 — Publishing engine:** document model, TOC, link/image validation,
  duplicate-ID and metadata validation, search index, `validate`/`toc`/`index`/
  `search`/`chapter` commands, complete/offline/print HTML output and CSS.
- **Milestone 4 — Kernel analyzer:** staged C lexical scanning, comment/string
  handling, token extraction, symbol/reference/source indexes, `inspect-symbol`
  and `inspect-file`.
- **Milestone 5 — Book content:** the full Linux internals chapter sequence, kernel
  source references verified against a stated kernel version, diagrams, examples,
  exercises, and review.
- **Milestone 6 — Quality and release:** complete test coverage, sanitizer runs,
  offline/print verification, documentation, and release packaging.

### Exact next milestone

**Milestone 2 — HTML integration.** Start by adding the HTML5 backend behind
`lb_html_parser_backend` (Lexbor preferred; record the exact upstream version) and
testing it against well-formed and malformed inputs. Then add the engine's
document model, source-loading API, chapter discovery over `book/index.html` and
`book/chapters/*.html`, and metadata extraction. Wire `linuxbook build` to load,
discover, and report chapters (still without claiming to generate the final
publishing outputs, which begin in Milestone 3). Add fixture documents under
`tests/fixtures/`, parser/discovery/metadata unit tests, and a new integration
case. Update this README and keep all existing Milestone 1 tests passing.

## License

MIT; see [`LICENSE`](LICENSE).
