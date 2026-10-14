> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/manual-qa.md`. Claims below are preserved history.

# Manual QA evidence

Manual phase exit criteria live here. Automated tests can prove the headless
IPC and pure logic paths, but Phase 1 and later still require real compositor
sessions on the hardware matrix from `docs/testing.md`.

## Canonical smoke client

Use `alacritty` as the default real-client smoke test for Phase 1/2 manual
checks. In the current development environment, `alacritty` is available at
`/usr/sbin/alacritty`; `foot` is not installed. The headless test client in
`test/headless_client.c` remains the automated Layer 2 client, not a
replacement for a real terminal in manual QA.

## Global overview and workspace-carousel smoke

1. Build and launch Shale on a real/nested output, then open windows on at
   least two desktops, including one floating and one fullscreen window.
2. Press `Super+Tab` (or run `shalec overview open`). Confirm a dimmed mosaic
   spans every connected monitor and shows every eligible window from every
   desktop ring on its owning monitor, grouped by desktop,
   including the non-visible desktop's last committed previews. Confirm visible
   cards travel continuously from their source boxes, hidden-desktop cards fade
   in, and the backdrop fades without a one-frame flash.
3. Move selection with arrows and `h/j/k/l`; use `Tab` to advance. Press
   `Escape` and confirm focus, desktop, geometry, and fullscreen state did not
   change.
4. Open again and press `Enter` or left-click a preview. Confirm the overlay
   closes and the selected window's desktop and window become focused.
5. While open, run `shalec overview close`; repeat open/close/toggle and confirm
   the operations are idempotent, reverse smoothly when interrupted, and leave
   no overlay behind.
6. Run `shalec overview open --layout grid` and confirm rows use a consistent
   scale and are centered. Run with `--layout natural` and confirm left/right and
   above/below relationships remain recognizable.
7. Run `shalec overview open --mode switch`, invoke it repeatedly in both
   directions, and confirm the filmstrip cycles and commits on Super release.
8. Animate a visible client and open/close a popup. Confirm its retained card
   refreshes no more than once per output frame without flashing stale geometry.
9. Give a window a non-zero `corner.radius`. Confirm its preview, shadow, and
   selection highlight share the same scaled radius throughout animation.
10. Run `shalec overview open --mode workspaces`. Confirm every desktop,
    including empty ones, appears on its owning monitor. Navigate with arrows
    or Tab, then use Enter or click a miniature to jump to that desktop.
11. Begin a tiled pointer move and press Escape. Confirm the preview and grab
    cursor disappear. Repeat while closing the grabbed client and confirm the
    invalid grab self-cancels on the next pointer motion.

The controller/parser/layout paths are automated by the unit and contract
tests. Multi-buffer visual fidelity and GPU timing still require this manual
renderer-backed pass.

## 2026-07-06 audit run

Automated evidence:
- `meson compile -C build`: pass.
- `meson test -C build --suite shale-hkd`: pass. (Historical: `shale-hkd`
  and its test suite were removed in Phase 4 Stage 4a, superseded by the
  Lua config core's `bind()`/`test_lua_config`.)
- `meson test -C build shale:parser shale:selector shale:tree shale:bindings`:
  pass.
- `meson test -C build shale:contract`: pass when run outside the sandbox;
  the managed sandbox blocks wlroots' runtime socket bind.

Environment check:
- `XDG_SESSION_TYPE=x11`.
- `WAYLAND_DISPLAY` is unset.
- `DISPLAY=:0`.

Phase 1 manual smoke:
- TTY DRM launch helper: use `test/tty_smoke.sh` from a real TTY. It sets
  `WLR_BACKENDS=drm`, defaults to `WLR_RENDERER=gles2`, forces the startup
  client to Wayland (`env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty`),
  installs emergency quit bindings (`Ctrl+Alt+BackSpace` and
  `Ctrl+Alt+Escape`), auto-exits after 120 seconds by default, writes the
  compositor log to `$XDG_RUNTIME_DIR/shale-tty-smoke.log`, and prints
  companion `shalec` commands for another TTY or SSH session. Use
  `test/tty_smoke.sh --pixman` if GLES renderer startup fails, or
  `test/tty_smoke.sh --timeout 300` for a longer run after input is known
  good.
- Nested inside X11 via Xephyr: **pass**. `xorg-server-xephyr` was installed
  and a disposable X server was started with:
  `env DISPLAY=:0 Xephyr :100 -screen 1280x800 -resizeable -noreset -ac`.
  Shale was then run inside that nested display with:
  `timeout 12s env DISPLAY=:100 WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 ./build/src/shale -s 'env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty'`.
  Evidence from the compositor log: X11 backend started, Shale announced
  `WAYLAND_DISPLAY=wayland-0`, and `alacritty` created a new xdg toplevel
  and server-side decoration. The final broken pipe was caused by the
  timeout intentionally killing the compositor.
- Nested under sway/gnome via the Wayland backend: **not run** in this
  session because there is no parent Wayland compositor (`WAYLAND_DISPLAY`
  unset). Run from a Wayland session with
  `WLR_BACKENDS=wayland ./build/src/shale -s alacritty`.
- Bare DRM Mesa: **pass**. Run from a real TTY (tty3) via
  `LIBSEAT_BACKEND=logind ./test/tty_smoke.sh`, `WLR_BACKENDS=drm,libinput`,
  `WLR_RENDERER=gles2`, on Intel integrated graphics (Mesa iris driver,
  `Mesa Intel(R) Iris(R) Xe Graphics (RPL-U)`). Backend/DRM/EGL/GLES2 init
  succeeded, `eDP-1` modeset to 2240x1400 @ 60.021 Hz, libinput opened the
  real keyboard and touchpad devices, and `alacritty` mapped as an xdg
  toplevel. Keyboard input reached the client. Exited cleanly via the
  script's timeout.
  - `LIBSEAT_BACKEND=logind` was required: this host runs `elogind` for
    session/seat management with no separate `seatd` service installed;
    libseat's default backend probe tries `seatd` first and fails
    (`Could not connect to socket /run/seatd.sock`) before falling through,
    so pin the working backend explicitly rather than installing/enabling
    `seatd` redundantly alongside elogind.
  - `test/tty_smoke.sh` previously defaulted to `WLR_BACKENDS=drm` only;
    `WLR_BACKENDS` is an explicit override list, and setting it to `drm`
    alone suppressed autocreate's usual pairing with the `libinput`
    backend, so no input devices were ever opened (confirmed by the total
    absence of `[backend/libinput]` log lines on that run). Fixed to
    default to `WLR_BACKENDS=drm,libinput`.
- Bare DRM NVIDIA proprietary: **skipped** by project decision. Revisit if
  NVIDIA hardware becomes a supported target.

Phase 2 manual smoke:
- Multi-window tiled layout with real clients: **pass**. Nested Shale on
  Xephyr (`:103`) via
  `env DISPLAY=:103 WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman XDG_RUNTIME_DIR=... ./build/src/shale`,
  with three `alacritty` clients launched in sequence against the matching
  `WAYLAND_DISPLAY`. `shalec query -T` returned a correctly nested 3-leaf
  BSP tree, and a screenshot of the nested Xephyr window (via `import
  -window`) confirmed the expected left-half/right-top/right-bottom split.
  This run caught and closed out a real bug: `insert_node_into_tree` in
  `src/tree.c` checked `shale_is_first_child(f)` *after* already
  reassigning `f->parent` to the new split container, so the check always
  read "first child" against the new parent. Once a leaf's grandparent was
  itself non-root (i.e. starting with the third mapped window),  this
  clobbered the grandparent's child pointer and produced a tree with a
  cycle in `next_leaf`, hanging the compositor and every IPC command
  (reproduced deterministically with the headless backend and
  `test/headless_client`, 3+ mapped windows). Fixed by capturing the
  child's position before mutating its parent pointer; regression test
  `test_third_insert_keeps_grandparent_intact` added to `test/test_tree.c`
  (fails/hangs without the fix, passes with it).
- Border rendering with real clients: **pass**, confirmed in the same
  screenshot above — focused/unfocused border colors render correctly
  across all three tiled windows.
- Visual preselection feedback: **pass**. `shalec node -i <dir>` and
  `shalec node --presel-ratio <r>` render an opaque `presel_feedback_color`
  outline plus a translucent fill of the same color (alpha from
  `presel_feedback_fill_alpha`, default 0.12) over the correct fraction of
  the focused node's rectangle, matching bspwm's outline+fill presel style.
  Verified for `south`/0.3 and `west`/0.4 in 2- and 3-window nested
  sessions; a cropped screenshot confirmed the opaque border strip and the
  translucent fill (terminal text visible faintly through it). The default
  `presel_feedback_mode=retile` inserts an ephemeral receptacle so the tree
  retiles live while preselection is active; `presel_feedback_mode=overlay`
  keeps the old overlay-only behavior for comparison. The feedback is
  destroyed when preselection is cancelled or consumed by a new window.
  Implemented in `shale_presel_update`/`shale_presel_free` in `src/tree.c`.
- Scratchpad smoke note: `test/tty_smoke.sh --demo` now exercises spawn,
  hide, and reshow after opening three tiled windows and setting a presel.
  This demo exposed that scratchpad windows lacked borders because
  scratchpad toplevels have no BSP node and the original border updater
  assumed one. The code now draws scratchpad borders from the scratchpad's
  centered geometry while keeping scratchpad outside the BSP tree.
- Nested demo smoke after scratchpad border fix: **pass**. First attempt on
  Xephyr `:104` was blocked by an existing `/tmp/.X104-lock`, so the smoke
  was rerun on disposable display `:115`:
  `env DISPLAY=:115 WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 ./build/src/shale -s 'sh ./test/tty_smoke_demo.sh'`.
  The demo opened three tiled `alacritty` clients, set a live `south`
  preselection, spawned/hid/reshowed the scratchpad, and left the scratchpad
  visible. `shalec query -T` showed the expected three client leaves plus
  the live-retile receptacle leaf, and screenshot
  `/tmp/shale-phase2-smoke.H29evc/phase2-demo.png` showed the scratchpad
  window centered over the tiled layout with a visible cyan border.
- Longer stability session: **not run**. Start with a 30-minute tiled session
  once nested smoke passes, then replace with the multi-hour Phase 2 exit
  evidence before marking Phase 2 complete.

Phase 3 nested IPC smoke:
- **pass**. Nested Shale on Xephyr (`:120`) via
  `env DISPLAY=:120 WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 XDG_RUNTIME_DIR=... ./build/src/shale`,
  with two real `alacritty` clients (`--title term1`, `--title term2`)
  mapped against the matching `WAYLAND_DISPLAY`, driven purely with the
  real `shalec` binary (no headless test harness) to confirm the newly
  added Phase 3 contract coverage actually moves the visible layout, not
  just the headless contract socket.
  - Tiled baseline: `shalec query -T` showed the expected 2-leaf vertical
    split; screenshot (`import -window`) confirmed the real side-by-side
    layout with visible borders.
  - Floating geometry: `node -t floating`, `node -v 150 100`, `node -z
    right 100 50` on term2 changed `query -T -n focused`'s `rectangle`
    from `512,0,512,768` to `662,100,612,768`; a screenshot confirmed
    term2 visibly moved/grew and now overlaps term1.
  - 2026-07-13 follow-up: user reported that floating borders cut into
    window content. Fixed by treating floating `node->rectangle` as the
    outer decorated box and insetting the client surface by the visible
    border width across floating IPC, pointer, rule, Xwayland, fullscreen,
    and monitor-migration paths. Needs visual TTY/nested confirmation.
  - Urgent border color: set `urgent_border_color=#ff0000ff`, focused
    term1, set `node -g urgent=on`, then focused term2 away. Cropped
    pixel sampling of the screenshot (via `convert ... txt:-`) confirmed
    term1's left/right border pixels are exactly `#FF0000` while term2's
    border (focused) is the distinct focused color — proves border color
    priority (focused > urgent > normal) is real, not just a flag in
    JSON.
  - `monitor -f focused`, `monitor -n qa-mon` (confirmed via `query -M`
    returning `qa-mon`), `monitor --scale 1.0`, `monitor --pos 0,0` all
    succeeded against the real single monitor.
  - Monitor-surface follow-up still required on a real DRM multi-output
    session: exercise `monitor ID --transform` for all rotations, disable
    and re-enable a non-final output by identity, confirm the final-output
    safeguard, reload an equivalent Lua `monitor()` profile, and repeat the
    mode/position/scale/transform/enable cycle with both `wlr-randr` and
    kanshi. Confirm workspace migration follows the configured role policy
    and `query -M --json` reports the resulting live state.
  - `rule -a Firefox state=floating desktop=focused opacity=0.9` round-
    tripped through `rule -l` and `rule -r all` correctly against the
    real rule store.
  - `subscribe node_focus --json` in a second real connection correctly
    emitted `node_focus` events as `node -f 0x2`/`node -f 0x1` were
    driven from a separate `shalec` invocation.
  - `wm -g` returned a real report-shaped string (`M0:O0:LT:TT:G`)
    against actual monitor/desktop state.
  - Found and fixed a real bug while investigating why a focused floating
    node was missing from `query -H`: `shale_tree_detach_toplevel` in
    `src/tree.c` (the transition to floating) unconditionally called
    `shale_history_remove(n)`, copy-pasted from the real node-destruction
    path (`shale_tree_remove_toplevel`) where purging history is correct
    because the node is freed. A node going floating survives and stays
    focusable, so purging its history entry was wrong — it meant a
    floating node could never be resolved by the `last` selector or
    appear in `query -H` again until its *next* real focus change, even
    while it was the actual current focus. Fixed by dropping the
    erroneous `shale_history_remove(n)` call; regression test
    `test_detach_toplevel_keeps_history_entry` added to
    `test/test_tree.c` (asserts `shale_history_last_node` still finds the
    detached node after `shale_tree_detach_toplevel`).
  - Separately confirmed (not a bug, a real design point worth recording):
    `query -T` with no selector dumps only the tiled BSP tree
    (`server->desktop.root`), by design — floating nodes are deliberately
    detached from that tree (see `shale_tree_detach_toplevel`) and live in
    a separate `server->floating.entries` list, so they're legitimately
    absent from the whole-tree dump but still resolvable via
    `query -T -n <id>`/`-n focused` and still listed by `query -S`. This
    is a real divergence from bspwm, where floating nodes remain part of
    the same tree structure; it's an intentional shale architecture choice
    (see `docs/ipc.md`'s scratchpad section for the same
    detach-from-tree pattern used elsewhere), not a defect, but it does
    mean a `bspc`-authored script that walks `query -T`'s JSON expecting
    to find floating windows there will not.

Phase 4 nested binding smoke:
- `test/phase4_xephyr_smoke.sh`: **pass**. It starts Xephyr on `:101`,
  starts Shale inside that disposable X server, registers a `Return` binding
  through `shalec wm --bind`, injects the key through the nested X display
  with `xdotool`, and asserts that the bound command creates a marker file.
  The script targets the nested display (`DISPLAY=:101`) for key injection;
  this avoids sending synthetic key events to the live root X session.

Phase 4 real TTY daily-drive findings:
- `test/phase4_tty_daily_drive.sh`: **partial, user-reported**. The PATH
  wrapper and `shale-hkd` startup now load enough of the user's real
  `~/.config/sxhkd/sxhkdrc` for `Super+Return` to spawn `alacritty`.
- 2026-07-12 Phase 6 follow-up: **blocked, user-reported**. Real TTY launch
  still fails after reverting the `animation.window_open` opacity-fade slice.
  Captured logs show logind seat setup, DRM modeset, libinput startup, and
  `WAYLAND_DISPLAY` export all succeed, then the process exits during the
  first DRM/GLES scene commit with wlroots render timers enabled. Render
  timers are now opt-in through `SHALE_RENDER_TIMER`; retry the same TTY
  helper before reclassifying the blocker.
- 2026-07-13 Phase 6 GLES SDF corner smoke: **blocked in contained
  headless/Xephyr environments**. `WLR_BACKENDS=headless WLR_RENDERER=gles2`
  failed before socket creation because wlroots could not create a GLES2
  renderer without a DRM FD (`drmGetDevices2 failed`, `no DRM FD available`).
  Retrying inside contained Xephyr with `WLR_BACKENDS=x11 WLR_RENDERER=gles2`
  also failed because Xephyr's X11 server did not advertise DRI3, leaving
  wlroots with no DRM FD for GLES2. Verify the SDF pass in a real DRM TTY
  session or a parent compositor/server that provides a DRM-backed GLES path.
- 2026-07-13 Phase 6 real-session GLES SDF corner smoke:
  **implementation bug, user-reported**. With the initial direct GLES SDF
  overlay path active, client windows no longer rendered in a real session.
  The pass is now disabled by default behind `corner.sdf.enabled=false` so
  `corner.radius` uses the normal wlroots scene commit path unless the
  experimental shader path is explicitly enabled for isolated testing.
- 2026-07-13 Phase 6 nested Pixman screenshot smoke: **pass**. A contained
  Xephyr session on `:219` ran nested Shale with `WLR_BACKENDS=x11`,
  `WLR_RENDERER=pixman`, mapped a real `alacritty` Wayland client with
  `app_id=VisualProbe`, captured `/tmp/shale-visual.OkRIXJ/visual.png` via
  ImageMagick `import`, and confirmed a nonblank 551x674 image. `grim` is
  installed, but against the nested Shale socket it failed with
  `compositor doesn't support the screen capture protocol`; this is expected
  until Shale implements `wlr-screencopy-v1`.
- 2026-07-13 Phase 6 real-session TTY corner smoke:
  **implementation bug, user-reported**. The daily TTY startup configured
  `corner.radius=32`, so straight border strips stopped before the corner
  area, but it did not enable the gated GLES SDF pass. Real-session windows
  therefore had missing square corner regions instead of rounded corners.
  `test/phase4_daily_startup.sh` now sets `corner.sdf.enabled=true` for this
  manual smoke so the DRM/GLES path actually exercises the shader.
- 2026-07-13 Phase 6 real-session focus color smoke:
  **implementation bug, user-reported**. Focused border color could disagree
  with the window that actually had keyboard focus. Relayout repainted tiled
  borders from desktop BSP focus, while the SDF corner pass used
  `server->focused_toplevel`; both now use the seat's focused surface first,
  falling back to `server->focused_toplevel` only when no focused surface is
  available.
- 2026-07-13 Phase 6 SDF overlay stacking smoke:
  **implementation bug, user-reported; contained fallback passed**. The GLES
  SDF overlay drew after the wlroots scene, so a background window's rounded
  border/mask could appear on top of a floating window. The SDF draw list now
  follows scene stacking order and clips each lower draw against higher window
  boxes before drawing. `meson test -C build` and the contained headless
  Pixman compositor smoke both pass, but visual GLES confirmation remains
  blocked here by the no-DRM-FD GLES limitation documented above.
- 2026-07-13 Phase 6 floating border screenshot smoke:
  **implementation bug, contained reproduction**. A nested Xephyr/Pixman
  session mapped a tiled `TileProbe`, mapped `FloatProbe` as floating, moved
  it, and captured `/tmp/shale-float-visual.yvfyHu/floating.png`; the
  floating node inherited a full-height tiled rectangle so its bottom border
  moved offscreen. Floating windows now use config-driven default ratios and
  clamp their outer box to the monitor; the follow-up screenshot
  `/tmp/shale-float-visual.DBVG0P/floating.png` shows the moved floating
  border fully visible and focused.
- 2026-07-13 Phase 6 border-click focus smoke:
  **implementation bug, contained reproduction**. Clicking on server-side
  border rectangles did not participate in scene hit-testing, so the previous
  focused window could remain highlighted even when the click visually landed
  on another window's border. Border scene nodes now point back to their
  owning toplevel; contained Xephyr clicks on the top-right and bottom-right
  border slivers focused `BProbe` and `CProbe` respectively.
- 2026-07-13 Phase 6 floating border redraw smoke:
  **implementation bug, user-reported**. During floating moves, the horizontal
  and vertical border/corner geometry could trail behind the window and redraw
  only after unrelated damage. Toplevel geometry and border updates now
  explicitly schedule output frames after moving, resizing, hiding, or showing
  scene nodes so the compositor presents the changed visual geometry promptly.
- 2026-07-13 Phase 6 floating frame alignment follow-up:
  **implementation bug, user-reported; contained reproduction passed**. The
  previous frame scheduling fix did not correct real-session vertical border
  alignment or tearing while moving. Border scene rects now live under the
  toplevel's client scene tree and use content-relative coordinates,
  so the frame moves as one scene subtree with the window content. A contained
  Xephyr/Pixman capture of a focused floating Alacritty after `node -t
  floating` and `node -v 160 120` was kept at
  `/tmp/shale-float-check.xUAjvS/floating.png` and showed the visible border
  aligned with the moved content.
- Held hotkey actions did not repeat. Classified as an implementation bug:
  binding replay now has config-driven repeat delay/interval and unit
  coverage in `test/test_bindings.c`.
- Tiled splits could collapse windows below usable size. Classified as an
  implementation bug: BSP layout now clamps split fences using the larger of
  `layout.min_window_width`/`layout.min_window_height` and the default 10%
  `layout.min_window_width_ratio`/`layout.min_window_height_ratio`, with tree
  tests.
- Ctrl+Alt+F1-F6 virtual-terminal switching: **pass, user-reported**.
  The earlier failure was classified as an implementation bug; Shale now
  asks the active wlroots session to switch VTs when
  `session.vt_switching=true`, accepting both plain `F1`-`F12` and XKB's
  `Switch_VT_1`-`Switch_VT_12` keysyms.

Phase 5 real multi-monitor findings:
- Physical monitor unplug: **implementation bug, user-reported**. Unplugging
  a monitor left its windows/desktops on an output-less logical monitor,
  making them unreachable in normal use. Fixed in code by merging the
  disconnected monitor's active desktop tree into the surviving monitor's
  active desktop during `output_destroy`; automated unit coverage verifies
  focused and background unplug graph behavior. A follow-up user test found
  a focused-monitor unplug crash during merge relayout; fixed by switching
  global monitor focus to the survivor before relayout. Another follow-up
  found floating windows could remain offscreen after unplug because they
  are geometry-based global entries; fixed by migrating floating toplevels
  into the survivor monitor rectangle, covered by
  `test_unplug_monitor_migrates_floating_toplevel`. Real physical unplug/
  replug smoke after the crash fixes: **pass, user-reported 2026-07-12**.
- VT switch with multiple DRM outputs: Shale now distinguishes wlroots'
  session-inactive destruction of every `wlr_output` from a physical unplug.
  Logical monitors cache identity/geometry and retain their desktop rings;
  recreated outputs rebind by identity even when enumeration order changes,
  and only outputs absent after resume enter the unplug policy. Unit coverage
  exercises reverse-order rebind and the genuinely-missing-output case; real
  multi-monitor TTY verification remains required.

Phase 5 floating lifecycle findings:
- Mixed tiled/floating close crash: **implementation bug, user-reported**.
  Opening three windows, setting one floating, then closing all windows could
  crash because floating node destruction left a stale focus-history entry.
  Fixed in code by purging focus history before freeing a floating node;
  automated tree coverage and `test/contract_floating_close.sh` passed after
  the fix. The contract maps three real xdg-shell clients, floats one, and
  closes all three cooperatively through `node -c`. The exact manual desktop
  three-window close sequence after the fix: **pass, user-reported
  2026-07-12**.

Phase 5 output-management findings:
- `wlr-output-management`: **pass, user-reported 2026-07-12**. Shale now advertises
  the protocol, publishes output heads, and handles client test/apply requests
  through the wlroots backend state path. Position updates are applied to the
  Shale output layout; enable/disable shares the same monitor bind/unbind
  migration policy as physical hot-plug. External client smoke was reported
  passing by the user; exact client command transcript was not captured.
  Automated verification for this slice remains compile plus the existing
  monitor and multi-monitor contracts.

Phase 5 Xwayland findings:
- Xwayland surface management: **pass, contained automated smoke**. Shale
  wraps Xwayland surfaces in the same managed toplevel abstraction as
  xdg-shell clients, with tiling/floating/focus/close/rule/query paths
  using generic helpers. `test/contract_xwayland.sh` builds and launches a
  tiny XCB client through Shale's `-s` startup path, verifies the mapped X11
  window appears in `query -T`, and exercises `node -k`. This found and
  fixed a real SIGCHLD bug where Shale reaped wlroots' Xwayland process.
  Override-redirect X11 surfaces remain outside the BSP tree.

Phase 5 three-monitor findings:
- Contained three-output smoke: **pass**. `test/contract_three_monitor.sh`
  starts the headless backend with two extra outputs, verifies three
  monitors with independent desktop rings via scoped `query -m ... -D`,
  then sends `wm -q` and waits for Shale to exit. This is automated
  headless evidence only. Real three-monitor NVIDIA exit check: **pass,
  user-reported 2026-07-12**.

Phase 5 scratchpad parity findings:
- Scratchpad rule capture, toggle behavior, and promotion parity with the
  user's bspwm fork: **pass, user-reported 2026-07-12**. Exact command
  transcript was not captured.
