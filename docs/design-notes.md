# Design Notes

This file holds rationale that is too long for inline comments under
`docs/STYLE_GUIDE.md`.

## Logging Split

Shale keeps `wlr_log_init(WLR_DEBUG, NULL)` in `main.c` to configure wlroots'
internal logging. Project-owned messages go through `shale_log_*`, which adds a
stable prefix and terminal color handling without coupling non-wlroots code to
wlroots headers.

## Allocation Policy

The current codebase does not propagate allocation errors through public APIs or
IPC response paths consistently. The checked allocation helpers therefore log
and abort on out-of-memory. This keeps failures explicit and prevents unchecked
`NULL` dereferences after partial setup.
