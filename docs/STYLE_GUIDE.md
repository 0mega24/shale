> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Shale Style Guide

## Formatting

Use `.clang-format` as the source of truth. The house style is tabs at width
8, K&R braces, right-aligned pointers, and include order preserved by author.
`./dev fmt` formats the sources. `clang-format` also inserts braces around
every control statement body.

`./dev lint` runs clang-tidy with `.clang-tidy`. Every warning is an error, and
`./dev check` runs it. Fix the code. A `NOLINTNEXTLINE(<check>)` comment is
permitted only for a confirmed false positive or a signature that the code does
not own (Wayland listener callbacks, for example). The comment must give the
reason.

## Naming

Public project symbols use `shale_`. Macros and enum constants use `SHALE_`
when they are project-scoped. File-local helpers stay unprefixed and `static`.

## Comments

Keep code comments to one or two lines. If a rationale needs more space, move it
to `docs/design-notes.md` and leave a short pointer comment in code.

Use complete sentences for standalone comments. Struct fields may use short
trailing annotations when the type and name do not fully express the invariant;
do not interrupt a field group with implementation-history commentary. Comments
explain current behavior or constraints, not the sequence of past fixes.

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
