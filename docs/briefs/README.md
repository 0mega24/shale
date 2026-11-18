# Briefs

One brief per worker job: `NNNN-slug.md`. The result goes in the worker's final message and bd notes.

## Template
```
# NNNN <role>-<id>: <title>
bd: shale-xxx (TD-NN / F-NN)
Goal: one or two sentences.
Files to read: exact paths; the MASTER.md section by heading.
Constraints: scope limits; do not edit .wiki/MASTER.md; no dependency or build-system change without approval.
Done when: exact commands that must pass, e.g.
  meson compile -C build && meson test -C build --suite shale:unit --print-errorlogs
  plus the focused regression test by name.
```

## Result (final message)
- Each command run, exactly, and its output (trimmed to the result lines).
- Files changed. Open questions. The MASTER.md update the orchestrator must make in the vault.

A bd script from a brief (`NNNN-bd.sh`) is history after the orchestrator runs it.
Move it to shale-wiki `archive/briefs/`. Old `NNNN.report.md` files are history.
