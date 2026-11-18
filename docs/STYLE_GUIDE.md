> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Shale Style Guide

## Formatting

Use `.clang-format` as the source of truth. The house style is tabs at width
8, K&R braces, right-aligned pointers, and include order preserved by author.
`make fmt` formats the sources. `clang-format` also inserts braces around
every control statement body.

`make lint` runs clang-tidy with `.clang-tidy`, without the slow Clang static
analyzer; `make analyze` adds it. Every warning is an error, and `make check`
runs lint. Fix the code. A `NOLINTNEXTLINE(<check>)` comment is
permitted only for a confirmed false positive or a signature that the code does
not own (Wayland listener callbacks, for example). The comment must give the
reason.

## Naming

Public project symbols use `shale_`. Macros and enum constants use `SHALE_`
when they are project-scoped. File-local helpers stay unprefixed and `static`.

## Comments

Keep code comments to one or two lines. If a rationale needs more space, move it
to `docs/design-notes.md` and leave a short pointer comment in code.

Use complete sentences for standalone comments. Comments explain current
behavior or constraints, not the sequence of past fixes.

### Definition blocks

A definition block is a run of members with no blank line between them: struct
or union fields, enum variants, or a run of file-scope `static` or `const`
objects.

- In one block, every member has a comment above it, or no member does.
- A member with a comment above it gets a blank line before and after it. A
  fully documented block is spaced out, not stacked.
- A note on one member goes at the end of its line, within 100 columns (the
  80-column clang-format limit applies first). Do not wrap it to a second line.
- A longer note goes in the doc comment of the enclosing struct or enum, or
  above a const run with a blank line after it. Otherwise, delete it.
- Function bodies and initializers are not checked. Comments between
  statements are permitted there.

`scripts/check-comment-blocks.py` checks these rules, and `make check` runs it.
`NOLINT` and `clang-format on/off` comments are not doc comments.

Do not delete safety rationale. Preserve teardown ordering notes, protocol
workarounds, and unconfirmed-root-cause notes in design docs before trimming.

## Control Flow

Use guard clauses and early returns for error handling. Do not introduce
`goto cleanup` unless an existing local pattern already requires it.

Avoid ternary expressions in new code. Nested ternaries are banned; convert them
to explicit `if`/`else` before extending nearby code.

## Logging

Use `shale_log_error`, `shale_log_warn`, `shale_log_info`, or
`shale_log_debug` for Shale-owned messages. Direct `wlr_log()` calls are reserved
for wlroots itself and should not appear in `src/*.c`.

`wlr_log_init()` still belongs in `main.c` because it controls wlroots internal
logging. `shale_log_init()` controls Shale's wrapper level and styling.

## Memory

Use `shale_xcalloc`, `shale_xmalloc`, and `shale_xrealloc` in `src/`. These abort
on out-of-memory because Shale has no recoverable allocation-error propagation
model today.

Be careful with `realloc`: assign through `shale_xrealloc` only when abort-on-OOM
semantics are intended and losing the old pointer is acceptable because the
process exits on failure.

## DRY

Extract repeated boilerplate only when the shared behavior is identical. For
example, staging-list allocation can be shared, while per-entry field copying in
Lua config stays local because each entry type has different semantics.

## In-Code Tests

Prefer existing Meson tests for behavior. Use `static_assert` for compile-time
table or struct invariants, and `assert()` only for internal invariants that
cannot be caused by user input.
