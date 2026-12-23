# Linux Internals Book & Pure C Publishing Engine

A documentation platform for a Linux kernel internals book. The publishing
engine, HTML5 integration, validation, search, kernel source analyzer, and CLI
are written in C17. Book chapters are authored as semantic HTML5 and styled with
CSS3. Make orchestrates builds and tests.

**Current status: the engine systems are complete and tested. No book chapters
are authored yet.** Per the current scope, this repository contains the
publishing and analysis systems only: there is no book content under
`book/chapters/`, and no claims are made that a complete book exists. A
two-chapter example book under `examples/example-book/` exercises the full
pipeline (`make example`), and the tests use temporary fixture books. See
[Current limitations](#current-limitations) and [Writing book sources](#writing-book-sources).
The 2026-12-23 audit round is recorded in [`AUDIT.md`](AUDIT.md).

## Quick start

Requirements: a C17 compiler, GNU Make, GNU `ar`, a POSIX shell, and a POSIX
environment (Linux is the target). There are no external runtime dependencies.
A standards-aware HTML5 parser, Gumbo, is vendored under `third_party/gumbo/`.

```sh
make                 # build build/bin/linuxbook
make test            # 14 unit suites + CLI integration tests
./build/bin/linuxbook version
./build/bin/linuxbook config
```

The default configuration is [`book/book.conf`](book/book.conf):

```sh
./build/bin/linuxbook --config book/book.conf config
```

```text
config = /home/user/linux-internals/book/book.conf
title = Linux Internals
language = en
source_dir = /home/user/linux-internals/book
output_dir = /home/user/linux-internals/output
kernel_source_dir = (unset)
```

Because the repository intentionally ships no chapters, `validate`, `toc`,
`index`, and `build` on the default config report that no chapter files were
found. Point `source_dir` (or `--config`) at a book directory containing
`chapters/*.html` to use them.

## Commands

| Command | Behavior |
| --- | --- |
| `linuxbook config` | Load and print the effective configuration. |
| `linuxbook build` | Validate and render the complete standalone HTML book, TOC, stylesheet, and search index into `output_dir`. |
| `linuxbook validate` | Check chapter metadata, IDs, links, and prerequisites; prints diagnostics and exits 1 on errors. |
| `linuxbook toc` | Print the table of contents as text (number, title, category, id). |
| `linuxbook index` | Generate `output_dir/search-index.tsv` from the chapters. |
| `linuxbook search QUERY` | Search the generated index; every query word must match by case-insensitive prefix. |
| `linuxbook chapter CHAPTER_ID` | Render one chapter (by id, filename, or id without suffix) as a complete HTML page on stdout. |
| `linuxbook inspect-symbol SYMBOL` | Recursively scan `kernel_source_dir` for occurrences of a C identifier. |
| `linuxbook inspect-file KERNEL_PATH` | List recognized symbols in one kernel `.c`/`.h` file (must stay inside `kernel_source_dir`). |
| `linuxbook new-chapter ID TITLE [--category C] [--complexity 1-5] [--prerequisites ID,ID]` | Scaffold `chapters/NN-ID.html` with the metadata contract and section skeleton; refuses duplicate ids. |
| `linuxbook stats` | Chapter/word/prerequisite/complexity/category statistics. |
| `linuxbook version` | Print `linuxbook 0.2.0`. |
| `linuxbook help [COMMAND]` | Print general or per-command help. |

Global options: `--config PATH`, `--config=PATH`, `-h`, `--help`, `-V`,
`--version`. `linuxbook <command> --help` shows command usage.

### Exit codes

| Code | Meaning |
| --- | --- |
| `0` | Success |
| `1` | Runtime, I/O, configuration, validation, or lookup error |
| `2` | Usage error (unknown option/command, wrong argument count) |

### Example session on a fixture book

```sh
BOOK=/tmp/example-book
mkdir -p "$BOOK/chapters"
cat >"$BOOK/book.conf" <<'EOF'
title = Example Systems Book
source_dir = .
output_dir = ../example-out
EOF
cat >"$BOOK/chapters/01-intro.html" <<'EOF'
<article class="chapter" id="intro" data-chapter="1" data-category="Foundations">
  <h1>Introduction</h1>
  <p class="chapter-description">Start here.</p>
</article>
EOF
cat >"$BOOK/chapters/02-memory.html" <<'EOF'
<article class="chapter" id="memory" data-chapter="2" data-category="Memory"
         data-complexity="2" data-prerequisites="intro">
  <h1>Memory Management</h1>
  <p>Memory management and virtual memory.</p>
</article>
EOF

./build/bin/linuxbook --config "$BOOK/book.conf" validate
./build/bin/linuxbook --config "$BOOK/book.conf" toc
./build/bin/linuxbook --config "$BOOK/book.conf" build
./build/bin/linuxbook --config "$BOOK/book.conf" search "memory virtual"
./build/bin/linuxbook --config "$BOOK/book.conf" chapter memory | head
```

Generated output layout:

```text
example-out/
├── index.html              # parsed book/index.html or generated overview
├── toc.html                # standalone table-of-contents page
├── assets/css/main.css     # embedded default stylesheet (screen + print)
├── chapters/intro.html
├── chapters/memory.html
└── search-index.tsv
```

Every page is a complete standalone HTML document (`<!DOCTYPE html>`, language,
UTF-8 meta, viewport meta, title, stylesheet link). Chapter pages include
previous/next navigation; the build is deterministic (no timestamps or host
paths in generated pages).

## Build and install

```sh
make                         # build build/bin/linuxbook
make CC=clang                # choose a compiler
make CFLAGS="-O0 -g3"        # caller flags are preserved; required flags still apply
make -j4                     # parallel build
make clean                   # remove generated object files, tests, binaries
make distclean               # clean, and remove generated output/ artifacts
make install PREFIX=/usr/local DESTDIR=/tmp/stage
make uninstall PREFIX=/usr/local DESTDIR=/tmp/stage
```

Project C flags always include `-std=c17 -Wall -Wextra -Wpedantic -Werror` and
`-D_POSIX_C_SOURCE=200809L`. `CPPFLAGS`, `CFLAGS`, `LDFLAGS`, `LDLIBS`,
`BUILD_DIR`, and `CONFIG` are overridable. Header dependencies use `-MMD -MP`.
The static archive is created deterministically with `ar rcsD`. The installed
executable is `$(DESTDIR)$(PREFIX)/bin/linuxbook`.

`make install` also installs the manual page and shell completions:

| File | Default destination |
| --- | --- |
| `linuxbook` | `$(PREFIX)/bin/linuxbook` |
| `docs/linuxbook.1` | `$(PREFIX)/share/man/man1/linuxbook.1` |
| `completions/linuxbook.bash` | `$(PREFIX)/share/bash-completion/completions/linuxbook` |
| `completions/_linuxbook` | `$(PREFIX)/share/zsh/site-functions/_linuxbook` |

`BINDIR`, `MANDIR`, `BASHCOMPLETIONDIR`, and `ZSHCOMPLETIONDIR` are
overridable. `make uninstall` removes exactly those four installed files. The
man page can be previewed with `man ./docs/linuxbook.1`.

`make build-book`, `make validate`, `make toc`, and `make index` invoke the
corresponding CLI commands using `CONFIG` (default `book/book.conf`). They
require a book source directory with chapter files; the repository does not
ship any.

### Sanitizers and static analysis

```sh
make clean
make CC=clang SANITIZE=address,undefined test
```

`SANITIZE=address,undefined` adds `-fsanitize=address,undefined
-fno-omit-frame-pointer` to project compilation and linking (including the
vendored parser). On the machine used for development, GCC 14 lacked the
`libasan`/`libubsan` runtime libraries, while Clang 21 had working runtimes; the
Clang sanitizer run passed all tests including leak checking. With a complete
GCC runtime, `make SANITIZE=address,undefined test` works without changing `CC`.

```sh
make clean
make CFLAGS="-O0 -g -fanalyzer" BUILD_DIR=build/analyzer all
```

produced no GCC static-analyzer findings for the project sources.

## Testing

```sh
make test
```

Unit tests are standalone C executables under `tests/unit/`, built against
`build/liblinuxbook.a` using the header-only harness in `tests/unit/test_harness.h`.

| Suite | Checks | Focus |
| --- | ---: | --- |
| `test_error.c` | 34 | Status names, diagnostics, formatting/truncation, printing. |
| `test_memory.c` | 33 | Zero-size allocation, overflow-safe arrays, failed realloc, bounded duplication. |
| `test_string.c` | 46 | Growth, formatting, clear/reserve, overflow, defensive NULL handling. |
| `test_vector.c` | 49 | Typed growth, bounds, pop/clear/free, overflow and zero element size. |
| `test_path.c` | 57 | Normalization, `..` at root, directory extraction, base-relative resolution. |
| `test_config.c` | 84 | Defaults, comments, CRLF, literal `#`, path resolution, diagnostics, failure cleanup. |
| `test_document.c` | 42 | Gumbo backend, tree structure, entities, malformed HTML repair, serialization escaping, iterative deep free. |
| `test_html_parser.c` | 54 | Default backend selection, mock backend dispatch, backend contract violations, parser reuse. |
| `test_metadata.c` | 26 | `data-*` extraction, whitespace normalization, prerequisite list parsing, replacement. |
| `test_book.c` | 78 | Chapter discovery/sorting, index document loading, lookup, missing/empty directories, validation diagnostics. |
| `test_render.c` | 41 | Escaping, page shell, chapter navigation, TOC text/page, full build output, generated search index. |
| `test_search.c` | 35 | Index construction, script exclusion, prefix queries, multi-term coverage, ranking, persistence. |
| `test_kernel.c` | 41 | Macro/tag/typedef/function extraction, comment/string skipping, recursive symbol lookup, error paths. |
| `test_audit.c` | 65 | Audit regressions: deep nesting, traversal ids, symlink/atomic writes, strict search parsing, prerequisite cycles, unsafe markup. | `tests/integration/cli_test.sh` drives the built
binary as a black box against temporary fixture books and kernel trees: config
handling, usage errors, validation success/failure, TOC, indexing, search,
build output files, per-chapter rendering, analyzer commands, and config
precedence on failure. `tests/integration/release_test.sh` stages `make install`
into a temporary `DESTDIR`, checks the binary, man page, and completions (with
syntax checks when `bash`/`zsh` are available), verifies `make uninstall`, and
removes its temporary directory with a trap. Neither script writes into the
repository.

Run a single unit test or the integration script directly after building:

```sh
./build/tests/unit/test_book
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
- Relative directory values resolve against the directory containing the
  configuration file and are normalized lexically (`.` and `..` are folded,
  including at the root). Paths are absolute but need not exist yet.
- The configuration file path itself is made absolute relative to the current
  working directory.

| Key | Required | Default | Meaning |
| --- | --- | --- | --- |
| `title` | no | `Linux Internals` | Book title, stored verbatim. |
| `language` | no | `en` | Book language tag, stored verbatim. |
| `source_dir` | no | `book` | Directory containing `chapters/*.html` and optional `index.html`. |
| `output_dir` | no | `output` | Directory for generated HTML, CSS, TOC, and search index. |
| `kernel_source_dir` | no | unset | Optional Linux kernel source tree for `inspect-symbol`/`inspect-file`. |

A failed `lb_config_load()` releases partial state and leaves the config zeroed.
Diagnostics identify the bad configuration line, for example:

```text
linuxbook: error: configuration: /path/book.conf:2: unknown key 'titel' (engine/src/config.c:214)
```

The trailing parenthesized location is the engine source site that detected the
problem and can shift as the source changes; the configuration file and line are
at the start of the message and are the stable part for users.

## Writing book sources

A book source directory contains `chapters/` with one HTML5 file per chapter
(sorted by base filename) and an optional `index.html` landing page. Only
regular `*.html` files directly inside `chapters/` are loaded; hidden names are
ignored. Each chapter file must contain an `<article class="chapter">`:

```html
<article class="chapter" id="memory-management"
         data-chapter="2"
         data-category="Memory"
         data-complexity="2"
         data-prerequisites="intro,physical-memory"
         data-kernel-symbol="kmalloc"
         data-kernel-file="mm/slab.c"
         data-kernel-version="6.8">
  <h1>Memory Management</h1>
  <p class="chapter-description">One-sentence summary used in the TOC.</p>
  ...
</article>
```

| Attribute | Meaning | Validation |
| --- | --- | --- |
| `id` (article) | Chapter id and output page name | Required; lowercase `a-z`, `0-9`, `-`, `_`; unique across chapters. |
| `<h1>` | Chapter title | Required; whitespace collapsed. |
| `.chapter-description` | Optional TOC description | Whitespace collapsed. |
| `data-chapter` | Chapter number/label | Required. |
| `data-category` | TOC grouping and display category | Required. |
| `data-complexity` | `1`–`5` | Optional; if present must be one digit `1`–`5`. |
| `data-prerequisites` | Comma-separated chapter ids | Optional; every id must exist and must not be the chapter itself. |
| `data-kernel-symbol`, `data-kernel-file`, `data-kernel-version` | Kernel cross-reference metadata | Optional, stored trimmed. |

Non-empty attribute values are trimmed of leading/trailing ASCII whitespace;
whitespace-only values count as unset. Chapters are rendered from their
`<article class="chapter">` element, preserving its attributes and contents.
The optional `index.html` body contents are embedded in the generated landing
page; without it, a generated overview lists the chapters.

### Validation rules

`linuxbook validate` (and `build` before writing anything) reports every
problem in one pass and exits 1 if any error exists:

- every chapter file has an `<article class="chapter">`;
- chapter id is present, valid, and unique;
- chapter has an `<h1>` title, `data-chapter`, and `data-category`;
- `data-complexity` is `1`–`5` when present;
- every prerequisite names an existing chapter and not itself;
- element `id` values are unique within each document (chapters and index);
- same-document `href="#fragment"` links resolve to an existing id;
- cross-chapter links (`other.html`, `chapters/other.html`,
  `../chapters/other.html`, optionally with `#fragment`) resolve;
- the prerequisite graph has no cycles.

Warnings (they do not fail validation) cover missing chapter descriptions,
duplicate titles, inline event handlers, `javascript:`/`vbscript:`/
`data:text/html` URLs, `<script>`/embed elements published as authored,
`<img>` without alt text, and heading-level skips.

Diagnostics use `linuxbook: error: <source>: <message>` and source is the
chapter filename (or the index path).

## HTML parser backend

The publishing engine never parses HTML itself: it talks only to the replaceable
`lb_html_parser_backend` vtable declared in `engine/include/html_parser.h`.

- **Production backend:** Gumbo, a pure-C HTML5 parser implementing the WHATWG
  tree-construction algorithm, vendored unmodified from
  `https://github.com/google/gumbo-parser` at commit
  `6fd66040a8eecdb1359a6de221f3f9325cf52ba6` (Apache-2.0; see
  `third_party/gumbo/COPYING`). It is compiled as a separate, warning-relaxed
  group (`-std=gnu99 -O2 -w`); the adapter `engine/src/html_gumbo.c` and all
  project code remain under the strict C17 warning policy.
- **Backend-independent tree:** `engine/include/document.h` defines
  `lb_html_document` and `lb_node` (`DOCUMENT`, `ELEMENT`, `TEXT`, `COMMENT`).
  Gumbo nodes are converted into this engine-owned tree and the Gumbo output is
  released immediately after parsing. Callers never see Gumbo types.
- **Wrapper checks:** `lb_html_parser_parse()` validates that a successful
  backend returned a document with a `LB_NODE_DOCUMENT` root; contract
  violations become `LB_ERR_INTERNAL` and any partial document is freed. A
  failed backend call frees an unexpected returned document and leaves the
  output NULL; the parser remains reusable.
- **Hardened internals:** conversion is iterative with respect to the document
  structure it walks (tree destruction is iterative and safe for very deep
  malformed input), and all strings are copied. `lb_node_serialize()` emits
  HTML5 with proper text/attribute escaping, leaf void elements without closing
  tags, and raw text for `<script>`/`<style>`.

Tests exercise the boundary with a mock backend (lifecycle, invalid descriptors,
backend failures, missing/rootless documents) as well as the real Gumbo backend
with malformed HTML.

## Search index format

`linuxbook index` and `build` write `output_dir/search-index.tsv`, a UTF-8
tab-separated text file:

```text
# linuxbook-search-index 1
C	<chapter_id>	<title>	<url>
T	<term>	<chapter_id>	<count>
```

Terms are lower-cased ASCII alphanumeric words of length at least two, taken
from every text node of each chapter's `<article>`; comments and
`<script>`/`<style>`/`<template>` contents are excluded. Each text node is
tokenized separately so adjacent elements do not merge words. Query words
match term prefixes case-insensitively; every query word must match a term in a
chapter for that chapter to be returned. Results are ranked by total matching
occurrences (descending), then chapter order, and printed as:

```text
<chapter_id>	<title>	<score>	<url>
```

`search` prints `linuxbook: error: search: no search index at '...' (run
'linuxbook index' or 'linuxbook build' first)` and exits 1 when no index exists.

## Kernel source analyzer

The analyzer performs lexical C inspection and is explicitly **not** a compiler
or preprocessor:

- tokenizes identifiers and punctuation; skips `//` and `/* ... */` comments,
  string and character literals, and preprocessor directives except `#define`;
- captures macro names, `struct`/`union`/`enum` tags, simple `typedef` names,
  and top-level function declarations and definitions (brace depth zero);
- `inspect-file PATH` resolves `PATH` against `kernel_source_dir` (or accepts
  an absolute path) and prints `line<TAB>kind<TAB>name`;
- `inspect-symbol SYMBOL` recursively walks regular `.c` and `.h` files in sorted
  order (skipping hidden entries and symlinks) and prints `file:line: kind`
  where kind is `macro`, `tag`, `declaration`, `function`, or `reference`. Exact
  symbol-name occurrences inside comments and literals are not reported.

Both commands require `kernel_source_dir` to be set; otherwise they fail with
an explicit diagnostic. They do not preprocess includes, evaluate macros, build
a call graph, or resolve types.

## Architecture and design decisions

```text
book source (HTML5)
        |
        v
Gumbo backend (third_party/gumbo) -> lb_html_parser wrapper
        |
        v
engine-owned lb_html_document tree (document.c)
        |
        +--> metadata.c (data-* chapter metadata)
        +--> chapter.c  (discovery, index.html, lookup)
        +--> validation.c (IDs, links, metadata, prerequisites)
        +--> render.c   (serialization, pages, TOC, full build)
        +--> search.c   (inverted index, TSV persistence, ranked queries)
        |
        v
output/ (standalone offline, print-friendly HTML + CSS + search index)

kernel_source_dir --> kernel_analyzer.c (lexical C scanner)
```

1. **One core static library, one small executable.** `engine/src/*.c`
   excluding `main.c` plus the vendored parser build `build/liblinuxbook.a`;
   `main.c` is the only CLI entry point. Public headers are in
   `engine/include/`, separate from implementations.
2. **Explicit ownership everywhere.** `lb_string`, `lb_vector`, `lb_config`,
   path outputs, chapter lists/chapters, diagnostic lists, documents/nodes, and
   search indexes all document who frees what. Parse and load failures release
   partial state. Container growth invalidates returned element pointers, as
   documented in headers.
3. **Errors without hidden allocation.** `lb_status` returns `LB_OK` (zero) on
   success. `lb_error` is a caller-owned inline 512-byte message plus source
   `file:line`; optional trailing `lb_error *` arguments accept NULL. Error
   state is read only when a call fails.
4. **No mutable globals in production code.** State is passed explicitly. The
   only static mutable object is a lifecycle log in `test_html_parser.c`, since
   backend create callbacks receive no user-data pointer. The Gumbo backend
   keeps all per-parse state in its per-parse output object.
5. **No naive HTML processing.** No regex or string-search HTML parser exists.
   Gumbo handles HTML5 parsing; the engine serializes its own validated tree
   with escaping.
6. **Header-name isolation.** `-iquote engine/include` lets the project have
   `string.h` without shadowing libc's `<string.h>`; quoted project includes
   find engine headers while angle-bracket system includes find libc.
7. **Lexical paths, no filesystem surprises.** Config paths are resolved and
   normalized without requiring targets to exist. Output directories are
   created on demand by `build`/`index`; a failed validation/build does not
   create output.
8. **Deterministic, offline output.** No fetching, no timestamps, no scripts
   injected by the renderer, embedded screen/print CSS, deterministic `ar`.

## Repository layout

```text
.
├── README.md
├── LICENSE
├── Makefile
├── .gitignore
├── AUDIT.md                        # 2026-12-23 audit record
├── examples/
│   └── example-book/               # two-chapter example (make example)
├── docs/
│   └── linuxbook.1                 # manual page
├── completions/
│   ├── linuxbook.bash              # bash completion
│   └── _linuxbook                  # zsh completion
├── book/
│   ├── book.conf                  # effective configuration
│   └── chapters/.gitkeep          # intentionally no chapters yet
├── assets/
│   ├── css/.gitkeep               # reserved; build emits embedded main.css
│   ├── images/.gitkeep            # reserved for future book assets
│   └── diagrams/.gitkeep          # reserved for future book assets
├── engine/
│   ├── include/
│   │   ├── chapter.h
│   │   ├── config.h
│   │   ├── document.h
│   │   ├── error.h
│   │   ├── file.h
│   │   ├── html_gumbo.h
│   │   ├── html_parser.h
│   │   ├── kernel_analyzer.h
│   │   ├── memory.h
│   │   ├── metadata.h
│   │   ├── path.h
│   │   ├── render.h
│   │   ├── search.h
│   │   ├── string.h
│   │   ├── validation.h
│   │   └── vector.h
│   └── src/
│       ├── chapter.c
│       ├── config.c
│       ├── document.c
│       ├── error.c
│       ├── file.c
│       ├── html_gumbo.c
│       ├── html_parser.c
│       ├── kernel_analyzer.c
│       ├── main.c
│       ├── memory.c
│       ├── metadata.c
│       ├── path.c
│       ├── render.c
│       ├── search.c
│       ├── string.c
│       ├── validation.c
│       └── vector.c
├── kernel-analyzer/               # reserved directory; implementation is in engine/
├── tools/                         # reserved directory; CLI/Make drive the tools
├── third_party/
│   └── gumbo/                     # vendored Gumbo sources + COPYING + README.linuxbook
├── tests/
│   ├── unit/
│   │   ├── test_harness.h
│   │   ├── test_book.c
│   │   ├── test_config.c
│   │   ├── test_document.c
│   │   ├── test_error.c
│   │   ├── test_html_parser.c
│   │   ├── test_kernel.c
│   │   ├── test_memory.c
│   │   ├── test_metadata.c
│   │   ├── test_path.c
│   │   ├── test_render.c
│   │   ├── test_search.c
│   │   ├── test_string.c
│   │   └── test_vector.c
│   ├── integration/
│   │   ├── cli_test.sh
│   │   └── release_test.sh
│   └── fixtures/.gitkeep
├── build/                         # generated objects, library, binary, tests (ignored)
└── output/                        # generated book output (ignored)
```

## Current limitations

- **No book content.** There are no chapter HTML files, landing page, images, or
  diagrams under `book/`; the repository intentionally contains systems only.
  The full pipeline is tested with temporary fixtures, not with real chapters.
  `make build-book` on the default config fails with "no .html chapter files
  found" until chapters are added.
- **No CSS source assets are shipped in `assets/`.** The build writes a single
  embedded screen/print stylesheet to `output/assets/css/main.css`; separate
  `print.css`/`code.css`, custom themes, and copying of `assets/images` or
  `assets/diagrams` are not implemented.
- **Renderer scope.** Pages use a fixed shell (header, main, footer,
  previous/next nav, stylesheet link); there is no template override system,
  syntax highlighting, MathML/LaTeX processing, diagram rendering, or asset
  pipeline. Raw `<script>`/`<style>` elements in chapter content are serialized
  as authored.
- **Validation scope.** Metadata, ids, same-document and cross-chapter
  fragment links, prerequisites (including cycles), and publish-time
  hazards are checked. External URLs and image/asset paths are not
  validated, and assets are not copied by the build.
- **Search is lexical.** Prefix matching over lower-cased ASCII words; no
  stemming, stop-word removal, phrase queries, ranking normalization, or
  Unicode case folding. Non-ASCII words are split at non-ASCII bytes.
- **Kernel analyzer is lexical.** No preprocessing, macro expansion, type
  resolution, call graph, or full expression parsing; complex declarations may
  be missed and only simple `typedef`s are recognized. `inspect-symbol` scans the
  whole tree on each run and does not build a persistent index. C++/assembly is
  not analyzed.
- **Configuration is intentionally flat.** No includes, environment expansion,
  or quoted values.
- **Sanitizer availability depends on the host runtime libraries.** See
  [Sanitizers and static analysis](#sanitizers-and-static-analysis).
## What remains

The engine, analyzer, tests, documentation, and release packaging are
implemented. The only unstarted milestone is book content, which is
intentionally excluded from the current systems-only scope:

1. Author the actual book chapters as HTML5 with the metadata contract above,
   plus the landing page and assets; validate and build with the existing
   commands.
2. Extend any authoring-specific needs that emerge from real chapters, with
   tests and documentation updates. Release packaging (man page, bash/zsh
   completions, staged install/uninstall checks) is already in place.

## License and third-party notices

Project code is MIT; see [`LICENSE`](LICENSE). The vendored Gumbo HTML5 parser is
Apache-2.0; see `third_party/gumbo/COPYING` and `third_party/gumbo/README.linuxbook`
for provenance (upstream commit `6fd66040a8eecdb1359a6de221f3f9325cf52ba6`).
