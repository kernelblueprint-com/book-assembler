# Audit — 2026-12-23

Scope: engine sources, CLI, tests, build. Baseline before fixes: `make test`
failed out of the box (four unit suites hardcoded `/tmp/opencode/...` temp
paths). After the round: full unit + integration suite green, plus a new
`test_audit` regression suite.

## Must-fixes (fixed)

1. **Test temp paths** — `test_book/kernel/render/search` used
   `/tmp/opencode/lbtest-*`, so the suite only passed on the author's
   machine. Now `/tmp/lbtest-*`.
2. **Build path traversal** — `lb_book_build()` used the chapter id as an
   output file name without checking it; a caller that skipped validation
   could write `../../evil.html` outside the output tree, and duplicate ids
   silently overwrote each other. The build now refuses unsafe/duplicate
   ids and an output tree overlapping the source tree, before writing.
3. **Stack exhaustion on deep nesting** — Gumbo conversion, find-first,
   text content, serialization, validation, and search indexing were
   recursive. All are iterative with heap stacks now; a 20,000-deep document
   is covered by tests.
4. **Symlink escapes** — chapter/index/kernel files were followed through
   symlinks, `inspect-file` accepted `../` and absolute paths anywhere, and
   output writes followed symlinks. Reads are `O_NOFOLLOW` + regular-file +
   64 MiB cap; `inspect-file` requires realpath containment in
   `kernel_source_dir`; writes are atomic temp+rename (replacing a symlink,
   never following it) and skip unchanged files (incremental builds keep
   mtimes); `mkdir -p` refuses symlink components.
5. **HTML breakout** — comment text containing `-->` and script/style text
   containing `</script>` terminated their element early when serialized;
   element/attribute names from the construction API were emitted verbatim.
   Comments/raw text are neutralized and markup names are validated.
6. **Tree corruption** — appending an ancestor created a cycle (infinite
   free); freeing a still-linked subtree left dangling parent pointers.
   Cycles are refused and free unlinks first.
7. **Search index parsing** — header prefix match accepted trailing junk,
   `Cjunk` records passed, negative/huge counts wrapped, duplicate chapters
   and extra fields were accepted, lines were unbounded. Parsing is strict
   with line numbers; query scoring saturates instead of overflowing and
   duplicate query terms are deduplicated.
8. **Validation gaps** — prerequisite cycles, cross-chapter links
   (`other.html#fragment`), and publish-time hazards (inline event
   handlers, `javascript:` URLs, embeds, `<img>` without alt, heading
   skips, duplicate titles, missing descriptions) were unchecked. Cycles
   and broken cross-links are errors; hazards are warnings.

## Features added

- `linuxbook new-chapter ID TITLE [--category C] [--complexity 1-5]
  [--prerequisites ID,ID]` — scaffolds `chapters/NN-ID.html`, refuses
  duplicates, escapes title/category.
- `linuxbook stats` — chapters/words/edges/complexity/category counts.
- `examples/example-book/` — a two-chapter book that validates, builds, and
  searches out of the box (`make example`); the real `book/` still ships no
  chapters.
- Kernel analyzer: trailing `__attribute__`/`__printf`-style groups after a
  prototype no longer hide declarations/definitions; directory recursion is
  depth-capped.
- Config: language tag and control-character validation, 1 MiB line cap.

## Breaking changes

- `inspect-file` paths must resolve inside `kernel_source_dir` (absolute
  paths outside it, `..` escapes, and outward symlinks are refused).
- Symlinked chapter/index/kernel files are no longer read; symlinked output
  directories are refused.
- Files over 64 MiB are refused by the reader.
- Validation now emits warnings (missing description, hazards above);
  warnings do not fail validation or builds.

## Still open / unverified

- No real book chapters yet (by design); the example book is the pipeline
  proof.
- Search remains lexical ASCII prefix matching; kernel analyzer remains
  lexical (no preprocessing/type resolution).
- Assets (images/diagrams/custom CSS) are still not copied by the build.
