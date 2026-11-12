# 0014 audit-bf9.16: why the cursor is hidden in Minecraft
bd: shale-bf9.16
Goal: Find the root cause of "no cursor at all in Minecraft" (user report 2026-11-11). Java Minecraft uses LWJGL3/GLFW; it runs under Xwayland unless GLFW is built for native Wayland. Find the cause for both paths if they differ. Read-only: do not edit source files.
Files to read: src/seat.c seat_request_cursor (about :1266) and seat_request_set_shape (about :1289); src/constraints.c (pointer lock/unlock, cursor restore); the Xwayland surface focus code (grep src/ for xwayland and pointer focus); the cursor image owner (grep for wlr_cursor_set_surface, wlr_cursor_set_xcursor, wlr_cursor_unset_image). Wayland headers in /usr/include/wlroots-0.20 if needed.
Questions to answer:
1. Which path sets the cursor image for an Xwayland client, and which check can drop it (focus client mismatch, serial, cursor_mode, constraint state)?
2. GLFW hides the cursor with an empty or NULL cursor surface during mouse grab, then shows it on release (and on menu screens). Which shale path fails to restore a visible image after unlock or after a focus change?
3. Can a stale hidden state survive a focus change between windows (for example, the game locks, then the user alt-tabs)?
Constraints: read-only; no builds needed; no network; do not start other agents; do not change bd.
Done when: docs/briefs/0014.report.md exists with: ranked causes (each with file:line evidence and a confidence), the smallest fix for the top cause, and a test plan: which existing test fixture (test/headless_client.c, test/x11_client.c, test/wayland_input_driver.c, test/test_pointer_constraints.c) can reproduce it headless, and the assertion (for example, `shalec query` cursor state, or a unit test of the decision function).
