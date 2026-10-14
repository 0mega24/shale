> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../../MASTER.md). Original location: `docs/archive/phase-audit-v1.md`. Claims below are preserved history.

# Phase implementation audit

This document is the working audit for `docs/roadmap.md`. The roadmap says
what each phase should deliver; this file records what the repository
actually has, which assumptions are still unproven, and the remediation work
needed before a phase can be treated as complete.

Status terms:
- **Complete:** implemented and backed by the phase's required automated and
  manual evidence.
- **Implemented, unverified:** code exists, but at least one required smoke
  or manual exit criterion has not been recorded.
- **Partial:** some code exists, but important deliverables are missing or
  intentionally stubbed.
- **Planned:** only docs/placeholders exist.

## Current gate

The project is moving into **Phase 6 — Effects pipeline**. Phase 5 is
complete, with automated coverage and user-reported manual exit evidence
recorded. Phase 4's original full-day daily-drive soak remains deferred by
project decision and no longer blocks Phase 6 work. The
confirmed-impractical headless input-injection gap remains documented in the
Phase 4 section rather than silently skipped.

## Phase 0 — Foundations

Status: **complete**.

Implemented:
- Project naming, license, repo scaffold, Meson build, `docs/roadmap.md`,
  `docs/ipc.md`, and compatibility posture exist.
- wlroots version pin is recorded in `meson.build`.
- GitHub Actions is the initial CI target. `.github/workflows/ci.yml` runs
  `meson setup`, `meson compile`, `shale:parser`, `shale:selector`,
  `shale:tree`, `shale:bindings`, and the `shale-hkd` suite in an Arch
  container with the distro `wlroots0.18` package.
- `shale:contract` is wired as a manual `workflow_dispatch` job because it
  binds a real headless Wayland compositor socket; promote it to the default
  PR/push gate only after the selected hosted runner is confirmed to allow
  that socket path reliably.

Verification:
- Local equivalent commands passed on 2026-07-09: `meson compile -C build`,
  `meson test -C build shale:parser shale:selector shale:tree
  shale:bindings`, `meson test -C build --suite shale-hkd`, and
  `meson test -C build shale:contract` outside the managed sandbox.

## Phase 1 — Walking skeleton

Status: **complete**.

Implemented:
- Tinywl-shaped modules exist: `main.c`, `output.c`, `surface.c`, `input.c`,
  and `seat.c`.
- `xdg-shell` toplevels/popups, output setup, cursor, keyboard focus, and
  scene rendering exist.
- Headless compositor startup is exercised by `test/contract_test.sh`.

Manual evidence (see `docs/manual-qa.md`):
- Nested inside X11 via Xephyr: **pass**.
- Bare DRM Mesa (Intel iris): **pass**, including real keyboard/touchpad
  input via libinput.
- Bare DRM NVIDIA proprietary: **skipped** by project decision (not a
  supported target at this time).
- Nested under sway/gnome via the Wayland backend: **not run** (no parent
  Wayland compositor available in the current dev environment); not
  required to close Phase 1 since the Xephyr and bare-DRM runs already
  cover nested and native compositor-session behavior.

Notes:
- The original hardcoded quit key was replaced by IPC/hotkey work; this is
  fine for the current phase, and the emergency-quit bindings registered by
  `test/tty_smoke.sh` are the current escape path for manual DRM testing.
- `test/tty_smoke.sh` required a `test/tty_smoke.sh` fix: it previously
  defaulted to `WLR_BACKENDS=drm` only, which suppressed the usual
  autocreate pairing with the `libinput` backend and silently produced a
  compositor with no input devices. Now defaults to
  `WLR_BACKENDS=drm,libinput`.
- Real DRM runs on this host need `LIBSEAT_BACKEND=logind` (elogind-managed
  seat, no separate `seatd` service) rather than seatd/systemd-logind
  package installation.

## Phase 2 — BSP tree

Status: **partial / mostly implemented**.

Implemented:
- `shale_node` has bspwm-shaped `first_child`, `second_child`, parent,
  split type, split ratio, client pointer, preselection state, IDs, state,
  flags, and layer.
- Tree insertion, removal, rotate, flip, equalize, balance, circulate, focus
  cycling, leaf traversal, focus history, borders, tiled geometry, monocle,
  floating detach/reattach, fullscreen state, and receptacle insertion exist.
- `test_tree` covers core traversal, rotate/flip, equalize/balance, and
  circulate behavior, automatic and preselection insertion, live-retile and
  overlay presel modes, removal with sibling-first focus fallback,
  detach/reattach, and monocle layout geometry.
- `test/contract_test.sh` covers real-client IPC transitions for floating,
  fullscreen, tiled restore, flip, equalize, balance, circulate, and
  receptacle insertion over the headless backend.
- Scratchpad core is present early, outside the BSP tree as planned.

Missing or unverified:
- Multi-hour session stability is not recorded.
- Monocle stack policy is not yet verified against the desired behavior:
  entering/cycling monocle should keep the focused window on top, and Shale
  needs a documented IPC/user action for reordering which monocle window is
  on the visible surface without changing the BSP tree shape.
- Monocle full-surface policy is partial: `borderless_monocle` and
  `gapless_monocle` exist as config keys, but rounded corners are still driven
  by the normal `corner.radius` path. Monocle needs config-driven corner
  suppression as well, so clients like quickshell can occupy the whole
  allowable surface with no border, no spacing, and square corners.

Implemented and verified this session:
- Visual preselection feedback: a `presel_feedback_color`-filled
  `wlr_scene_rect` overlay tracks the focused node's presel direction/ratio,
  and the default `presel_feedback_mode=retile` temporarily inserts a
  receptacle so the live BSP layout previews the pending split. The
  `presel_feedback_mode=overlay` config value keeps the old overlay-only
  behavior for comparison. The feedback is destroyed on cancel/consume
  (`shale_presel_update`/`shale_presel_free` in `src/tree.c`). Unit coverage
  exists in `test_presel_live_retile` and
  `test_presel_overlay_mode_skips_retile`; manual nested-Xephyr evidence is
  in `docs/manual-qa.md`.
- Border rendering and tiled multi-window layout with real clients: manual
  nested-Xephyr smoke with three `alacritty` clients, screenshot evidence
  in `docs/manual-qa.md`.
- `test/tty_smoke.sh --demo` now drives a manual DRM sequence for tiled
  windows, live presel feedback, and scratchpad spawn/hide/reshow. The demo
  exposed that scratchpad windows lacked borders because scratchpad toplevels
  intentionally do not have BSP nodes and `shale_border_update` returned
  early for `node == NULL`. Fixed by sharing the border rectangle renderer
  with scratchpad's centered geometry while keeping scratchpad outside the
  BSP tree.
- Scratchpad click/autohide follow-up: clicking or refocusing the visible
  scratchpad itself no longer hides it. `shale_scratchpad_blur` now compares
  the previous focused root surface with the new focused root surface and
  only hides when focus moves to a different surface. Scratchpad toplevels
  also keep their centered outer box on the toplevel so border geometry,
  SDF corner collection, and corner damage accounting can use
  `corner.radius` even though scratchpads still live outside the BSP tree.
- Fixed a real bug found while producing that evidence:
  `insert_node_into_tree` read the leaf's tree position after already
  reparenting it, corrupting the grandparent's child pointer and hanging
  the compositor from the third mapped window onward. Regression test
  `test_third_insert_keeps_grandparent_intact` added to `test/test_tree.c`.
- Fixed a second real bug found during Phase 3's nested manual QA:
  `shale_tree_detach_toplevel` (the transition to floating) unconditionally
  purged the node's focus-history entry, copy-pasted from the real
  node-destruction path where that's correct because the node is freed. A
  floating node survives and stays focusable, so purging it meant it could
  never be resolved by the `last` selector or appear in `query -H` again
  until its next real focus change. Fixed by dropping the erroneous
  `shale_history_remove` call; regression test
  `test_detach_toplevel_keeps_history_entry` added to `test/test_tree.c`.
- **Implementation bug found during Phase 5 manual use:** opening three
  windows, floating one, then closing all windows could crash because the
  floating unmanage path freed the detached node without removing it from
  global focus history. A later tiled removal could use the stale history
  entry as focus fallback. Floating teardown now goes through
  `shale_tree_remove_floating_toplevel`, which removes the node from the
  floating list, purges focus history, frees presel state, and only then
  frees the node. Regression coverage in
  `test_remove_floating_toplevel_purges_history` closes the floating node
  before the remaining tiled nodes, and `test/contract_floating_close.sh`
  now maps three real xdg-shell clients, floats one, then closes all three
  cooperatively through `node -c`.

Implemented and verified this session:
- **Implementation bug found and fixed**: pointer clicks on empty output
  space did not change the focused monitor because the seat path only
  focused a monitor as a side effect of focusing a tiled toplevel. That
  meant a user could click into an empty monitor and the next mapped
  window still spawned on the old monitor. Added global monitor hit-testing
  (`shale_monitor_at`) and use it for empty pointer presses; tiled pointer
  drags now also treat crossing into another monitor rectangle as
  `node -m`-style movement into that monitor's active desktop before
  continuing normal same-desktop swaps. Unit coverage now checks monitor
  coordinate hit-testing in `test/test_tree.c`; manual multi-output drag
  smoke is still required for Phase 5 exit evidence.
- **Implementation bug found and fixed**: moving a node with live retile
  preselection to another desktop/monitor left its presel receptacle in the
  source tree while the moved node still pointed at that stale receptacle.
  Later relayouts or pointer moves could then mutate the wrong monitor's
  tree. `shale_tree_move_toplevel_to_desktop` now clears the node's presel
  before detach/insert, matching the existing "presel consumed/cancelled on
  structural move" behavior. Regression coverage in `test/test_tree.c`
  builds a two-monitor transfer with an active presel receptacle and asserts
  the source tree is emptied and the destination owns the moved node.
- **Implementation bug found and fixed**: floating focus still activated the
  client surface but skipped border focus updates and monitor focus updates
  because `shale_focus_toplevel` treated all floating nodes like
  scratchpads. Shale now tracks the focused toplevel separately from the
  BSP desktop focus: focusing a floating node repaints the previous focused
  window as unfocused, repaints the floating window as focused, and updates
  the active monitor from the floating window's global geometry without
  assigning that floating node to `desktop.focus`. Unit coverage checks the
  geometry-to-monitor helper used by floating focus; manual multi-output
  drag/floating-border smoke is still required for Phase 5 exit evidence.
- Floating windows now have a central stacking policy instead of relying on
  incidental focus order. `shale_scene_restack` orders visible tiled windows
  first, then visible floating windows, preserving `layer=below/normal/above`
  within each group and leaving scratchpads as the final topmost group.
  Focus, relayout, state/layer changes, and `node -A` all reassert this
  policy, so focusing a tiled window cannot accidentally place it above an
  existing floating window. Automated coverage is the existing full contract
  suite; visual overlap QA still needs a nested/DRM pass.
- `pointer_modifier` + `pointer_action1/2/3` (super+drag move/resize),
  matching bspwm's config keys and button numbering exactly (`src/seat.c`,
  `src/config.c`). Not called out in `docs/roadmap.md` under any phase, but
  is core bspwm window-management behavior, so it lands here rather than
  under hotkeys (Phase 4) or IPC (Phase 3). Floating nodes move/resize
  freely (reuses the existing client-requested-move scene-node path);
  tiled `resize_side`/`resize_corner` nudges the nearest split ratio(s) via
  a new `shale_tree_find_fence` (ported from bspwm's `find_fence`) instead
  of touching their own geometry. Tiled `move` swaps live with whatever's
  under the pointer on every motion event while dragging, not just once on
  release, matching bspwm's own `move_client`/`track_pointer` behavior
  (`process_tiled_move` in `src/seat.c`, tracking the dragged client's
  current node via `toplevel->node` since `shale_tree_swap_clients` moves
  the client between fixed node slots rather than moving node identity
  through the tree). Unit-tested directly (`test_tree_find_fence`); the
  drag interaction itself needs real pointer motion the headless contract
  harness can't inject (same "confirmed impractical" limitation as Phase
  4's key-dispatch gap), so contract coverage is config-surface only
  (`test/contract/config.sh`). Manual nested/DRM verification still needed
  before this can be called done end-to-end.
- **Two implementation bugs found and fixed in the floating move/resize
  drag path** (`process_cursor_move`/`process_cursor_resize` in
  `src/seat.c`, dead code before this session since
  `xdg_toplevel_request_move`/`request_resize` are deliberately no-ops --
  see `src/surface.c`'s comment on IPC-driven floating geometry -- so
  `pointer_modifier` drag was the first real caller): (1) neither function
  ever updated `toplevel->node->rectangle` or called
  `shale_border_update`, unlike `node -v`/`node -z`'s IPC path which does
  both immediately (`ipc_exec.c`'s `NACT_MOVE`/`NACT_RESIZE`) -- so the
  border decoration never tracked the window during a drag, and any
  subsequent border refresh (e.g. a plain click) snapped it back to the
  stale pre-drag rectangle. Fixed by updating the node's rectangle and
  calling `shale_border_update` on every motion event, mirroring the IPC
  path exactly. (2) `shale_begin_interactive`'s guard compares against
  `seat->pointer_state.focused_surface`, which is only refreshed by real
  pointer motion (`process_cursor_motion`'s `wlr_seat_pointer_notify_enter`
  calls) -- if the cursor was already sitting still over a window when
  `pointer_modifier` + button was pressed (e.g. a window opened under a
  stationary cursor), that surface was never asserted as pointer-focused
  and the grab silently no-op'd, requiring an extra click first. Fixed by
  asserting `wlr_seat_pointer_notify_enter` explicitly right before
  invoking the grab, since `shale_desktop_toplevel_at` has already
  resolved the correct surface at that exact cursor position.
- **Implementation bug found during manual floating-window use:** floating
  borders were drawn over the client content because several floating paths
  treated `node->rectangle` as both the outer decorated window rectangle and
  the client surface rectangle. Shale now keeps `node->rectangle` as the
  outer box for IPC/query semantics and applies visible border insets when
  positioning/sizing floating clients. The same helper is used by IPC
  move/resize, pointer move/resize, floating creation, rule centering,
  Xwayland floating configure, fullscreen restore, and monitor-unplug
  migration.
- **Implementation bug found and fixed**: `src/input.c`'s key handler used
  `xkb_state_key_get_syms`, which resolves the keysym *after* applying the
  currently-held modifiers -- so physical `h` with Shift held produced
  `XKB_KEY_H`, not `XKB_KEY_h`, and could never match a configured
  `super + shift + h` binding (parsed and stored as lowercase `h`, per
  sxhkd's keycode+modifier-mask model). Every shifted alpha-key hotkey
  (e.g. the real sxhkdrc's `super + shift + {h,j,k,l}` swap bindings) was
  silently unmatched. Fixed by looking up the shift-level-0 (unshifted)
  keysym for the active layout via `xkb_keymap_key_get_syms_by_level`
  instead, matching sxhkd/bspwm's real keycode-based semantics. Regression
  test `test_shift_level0_keysym_stable` in `test/test_bindings.c`
  constructs a real `xkb_keymap`/`xkb_state`, confirms
  `xkb_state_key_get_syms` really does return `H` with Shift held (proving
  the bug is real, not hypothetical), and confirms the level-0 lookup
  stays `h` regardless -- this bug lives upstream of `test_bindings.c`'s
  existing `shale_bindings_handle_key` unit coverage (which is given
  keysyms directly and never exercised the translation layer), so it went
  undetected until real hardware surfaced it.
- **Implementation bug found and fixed**: every forked command shale itself
  execs (hotkey commands in `src/bindings.c`'s `run_command`, scratchpad
  spawn in `src/scratchpad.c`, `-s STARTUP_CMD` in `src/main.c`) was never
  reaped -- no `waitpid`, no `SIGCHLD` handling anywhere in the compositor
  process, unlike `shale-hkd`'s own fork in `shale-hkd/main.c`, which
  already does a synchronous `waitpid` right after forking. Confirmed on
  the user's real daily-drive session: `ps` showed dozens of
  `[shalec] <defunct>` zombies accumulating under the running `shale`
  process, one per fired hotkey. Fixed with a `wl_event_loop_add_signal`
  `SIGCHLD` handler in `main.c` that loops `waitpid(-1, NULL, WNOHANG)`,
  reaping every child regardless of which of the three sites forked it.
  Verified live: triggered `scratchpad toggle` (the one fork site
  reachable without real input injection) five times in a row against a
  headless instance and confirmed zero children/zombies remained under the
  compositor's PID afterward, where the same test would have left five
  zombies before this fix.
- **Implementation bug found and fixed**: `wm -R` hard restart disconnected
  Wayland clients and `execv`'d the compositor but did not terminate
  process trees started by Shale, so manual-test startup shells could exit
  while leaving long-lived clients behind as orphaned background processes.
  Shale now starts the `-s STARTUP_CMD` shell in its own session like
  hotkey and scratchpad commands, tracks each spawned command's process
  group even after the direct shell child exits, and sends TERM/KILL to
  all tracked groups before the hard-restart `execv`. Automated coverage:
  `test/test_child.c` exercises the shell-exits/background-child-remains
  case directly, and `test/contract_restart_cleanup.sh` verifies a real
  headless `wm -R` removes a background `sleep` started through `-s`.

Assumptions to resolve:
- Rotate exists as pure tree logic and unit coverage, but is not a documented
  IPC row. Add an IPC command only if a specific bspwm-compatible surface is
  wanted.
- Scratchpad core and receptacles are early Phase 5 infrastructure used by
  Phase 2/3 testing; do not mark Phase 5 scratchpad promotion, rule capture,
  or void-space deliverables complete from this work.

Remediation:
- Run and record the multi-hour Phase 2 stability session.
- Manually verify `pointer_modifier` drag move/resize nested/DRM (see
  above) and record in `docs/manual-qa.md`.

## Phase 3 — IPC & shalec

Status: **complete**. Every documented `docs/ipc.md` row has either contract
coverage or a contract-tested deferred error, and manual QA evidence now
exists (`docs/manual-qa.md`'s "Phase 3 nested IPC smoke" entry: real nested
Xephyr session, two real `alacritty` clients, driven purely with the real
`shalec` binary) confirming tiled/floating geometry, border-color priority,
monitor rename, rule storage, and `subscribe` events all actually take
effect against a visible session, not only the headless contract harness.

Implemented:
- Unix socket server at `$XDG_RUNTIME_DIR/shale-socket`.
- Length-prefixed argv request framing and status-byte response framing.
- `shalec` client.
- Parser support for documented `node`, `desktop`, `monitor`, `query`,
  `config`, `rule`, `wm`, `scratchpad`, and `subscribe` subjects.
- Execution for many single-monitor/single-desktop operations.
- JSON tree/history/stack/event output and terse event output.
- Runtime config store, rule store, event bus, subscription filtering, and
  a headless IPC contract test.

Implemented and verified this session:
- Contract coverage for `monitor -f`, `monitor -d` (reset-desktops, exercised
  against the current single-desktop stand-in), `monitor -n` (rename), and
  the shale-extension `monitor --scale`/`monitor --pos` forms.
- Contract coverage for `node -g urgent=on/off/toggle`, `node -l
  below/normal/above`, presel IPC (`node -i DIR`, `node -o RATIO`, `node -i
  ~DIR` cancel, asserted via `subscribe node_presel --json`), `node -r RATIO`
  (using a second mapped window so the target has a real parent split), and
  floating geometry (`node -v` move, `node -z left/bottom` resize), asserted
  by parsing the `rectangle` field out of `query -T -n focused`.
- Fixed a real bug found while adding presel coverage:
  `node -o RATIO` (`NACT_PRESEL_RATIO` in `src/ipc_exec.c`) updated the
  preselection ratio but never emitted a `node_presel` event, unlike `node -i
  DIR`, so `subscribe`rs had no way to observe a ratio-only change. Now emits
  the same event `node -i` does. No regression test existed for this path
  before; the new presel contract check in `test/contract_test.sh` covers it.
- `monitor --mode` was left untested here over concern that headless-backend
  output mode changes might be unreliable; re-checked directly during the
  Phase 5 monitor-rectangle fix below and it retiles correctly and
  deterministically on this wlroots version, so it now has real contract
  coverage in `test/contract/monitor.sh` (shrink then grow back).

Implemented and verified this session (round two):
- `node -c`/`-k`: both are real, not stubs. `-c` sends a real
  `wlr_xdg_toplevel_send_close` (unobservable with `test/headless_client`,
  since it doesn't install a toplevel listener, so the contract test only
  asserts the command succeeds/fails correctly); `-k` sends a real
  `SIGKILL` to the client's pid, which the contract test verifies by
  polling for the client process to actually die and the windowed-leaf
  count in `query -T` to drop by exactly one.
- `node -f`/`-s`/`-n` selector variety: named-id selectors, `focused.tiled`,
  `focused.window`, `newest.local`, filter-miss failures
  (`focused.floating`, `focused.~tiled` against an all-tiled tree), plus
  `-s SEL` (swap) and `-n SEL` (swallow) against two real mapped windows.
  Found while writing this: `node -s` swaps which client's surface backs
  which node id, and `focused` resolution matches by surface first (see
  `ipc_selector_resolve_node`'s `SEL_FOCUSED` case) -- so immediately after
  a swap, "focused" now names the *other* id than the one explicitly
  focused before the swap. Not a bug, just a real consequence of
  surface-based focus tracking; documented inline in
  `test/contract/node.sh` since it's easy to misread as one.
  `next`/`prev`/directional (`west`/`east`/`north`/`south`) selectors are
  exercised too, but not asserted on success: the tree at that point in the
  script also contains a standalone receptacle from an earlier
  `--insert-receptacle` call, so ring-order selectors can legitimately land
  on it and get rejected by `NACT_FOCUS`'s "no matching node to focus"
  check on a clientless node. Real behavior, not a gap -- see
  `test/contract/lib.sh`'s new `window_ids_of` helper, which extracts only
  windowed (non-receptacle) leaf ids from a `query -T` JSON blob for the
  assertions that need a guaranteed-real target.
- `wm -d`/`--dump-state`: real, not a stub -- returns `{"tree":...}`.
  Contract-tested for the JSON shape.
- `wm -r`/`--restart`: real, not a stub -- resets the config store, rule
  store, and bind table in place (confirmed via `config border_width`,
  `wm --binds`, and `rule -l` before/after).
- `wm -R`/`--restart-hard`: real, not a stub -- disconnects every client
  and `execv`s a fresh process. Contract-tested as the literal last check
  in the whole suite (`test/contract/wm_restart_hard.sh`, sourced last by
  `test/contract_test.sh`), since it kills and re-execs the very compositor
  process every other check in the run depends on; asserts the socket
  comes back and desktop/monitor/node state resets to defaults.
- `rule -a` option combinations: most rule options still only round-trip
  through storage (see the Phase 5 section for the implemented
  `state=scratch` path), so "option combinations" coverage here means
  round-tripping the full
  documented option set (`desktop=`, `monitor=`, `state=`, `layer=`,
  `follow=`, `sticky=`, `hidden=`, `border=`, `center=`, `opacity=`,
  `corner=`, `blur=`, plus `state=scratch`) through `rule -a` and `rule -l`,
  and removal by index and by `all`.
- `query` selector-scope combinations parse and error-check here; Phase 5
  now applies `-m`/`-d` scope narrowing to `-N`/`-D`/`-M`/`-T`.

Missing or partial:
- `wm --load-state` parses but returns "not yet implemented".
- `desktop --add-void` is implemented in Phase 5; see the Phase 5 section.
- `desktop -f`, `desktop -a`, `desktop -r`, `desktop -n`, and `desktop -R`
  have contract coverage.
- Output hot-plug behavior is a placeholder until the rest of the Phase 5
  monitor policy exists. `monitor -f`, `-d`, `-a`, `-o`, `-s`, `-n`,
  `--scale`, and `--pos` now have contract coverage.
- `node -d` transfers a window's tree membership to another desktop in the
  current monitor's ring, and `node -m` transfers to another monitor's
  focused desktop; see the Phase 5 section for details.
- `query --effects` is now owned by Phase 6; see the Phase 6 section.
- `rule` storage/listing started here; Phase 5 applies the documented
  rule options at map time.
- Scoped config is implemented in Phase 5 for monitor and desktop scopes.
- `scratchpad promote` is implemented in Phase 5.
- Node selector `.local` is parsed but has no effect with the current
  single-desktop/single-monitor model.

Assumptions to resolve:
- Whether Phase 3 should ship all documented rows with "single monitor only"
  execution errors, or whether some rows should move formally to Phase 5.
- Exact JSON compatibility target for `query -T` and event payloads compared
  to `bspc`.

Remediation:
- The only remaining blocker to marking Phase 3 `complete`: record manual
  QA evidence in `docs/manual-qa.md` for Phase 3 IPC specifically. Drive
  `shalec` against a real nested Xephyr session (same shape as the Phase 2
  nested smoke already on file) and confirm IPC commands actually affect
  the visible layout -- tiling, floating, presel, urgent/layer flags,
  `subscribe` events -- not just the headless contract harness. The
  headless contract suite proves the transport/parser/exec/event-bus
  pipeline end to end, but it is not a substitute for the real-session
  check CLAUDE.md's phase-completion rule requires.
- Either implement rule option validation now or document that Phase 3 rule
  support is storage-only until Phase 5 (still true: storage-only, see
  above).

## Phase 4 — Hotkey handling & shale-hkd

Status: **implemented, unverified / soak deferred**. All parser/exec/
expansion work and its automated coverage are done, including validation
against the user's actual daily-drive `sxhkdrc`, nested binding smoke, and
targeted real-TTY evidence for the first issues found during the daily-drive
attempt. The phase cannot be `complete` under `docs/roadmap.md`'s original
exit criteria until the full-day daily-drive soak is eventually recorded,
but that soak is explicitly deferred and no longer blocks Phase 5 work. The
headless input-injection layer (item 3 below) is confirmed impractical in
this wlroots version rather than done.

Implemented:
- Compositor-side binding table built around xkb keysyms/modifiers.
- `wm --bind`, `wm --unbind`, and `wm --binds`.
- Multi-chord chains, locked chains, release bindings, and replay bindings.
- `shale-hkd` parser for a useful subset of sxhkd syntax, brace expansion,
  command replay through `shalec`, and `SIGUSR1` reload/diff behavior.
- Unit tests for binding dispatch and sxhkd-style expansion.
- Hotkey chain timeout is now config-driven
  (`bindings.chain_timeout_ms`, default `1000`) instead of a hardcoded
  literal, closing the "should chain timeout be configurable" assumption
  below per CLAUDE.md's configurability mandate. Contract-tested in
  `test/contract/config.sh` (default value, round-trip set, restore).

Fixed this session (bspwm-compatibility bugs found while validating the
real sxhkdrc against `docs/ipc.md`/`src/ipc_parse.c`, confirmed against
`/data/omega24/pkgs-git/bspwm/doc/bspwm.1.asciidoc`, not from memory):
- **Implementation bug:** selector negation only accepted shale's own `~`
  prefix; real bspwm (and the user's real sxhkdrc, e.g. `node -f
  next.local.leaf.!hidden.!scratch`) uses `!`. Fixed by accepting both `~`
  and `!` as per-segment negation prefixes in `is_filter_word`/
  `parse_selector` (`src/ipc_parse.c`). Regression coverage:
  `test_node_negated_filter_bang` (`test/test_parser.c`) and a `node -f
  focused.leaf.!hidden` / `focused.!leaf` pair in
  `test/contract/node.sh`.
- **Implementation bug, found while adding the above:** shale's selector
  filter list (`floating`, `tiled`, `hidden`, `urgent`, `leaf`, `window`)
  was missing four of real bspwm's `FLAG` modifiers that are also valid
  selector filters (`bspwm.1.asciidoc`: `FLAG :=
  hidden|sticky|private|locked|scratch|marked|urgent`) -- `sticky`,
  `private`, `locked`, and `marked` already exist as real shale node flags
  (`NODE_FLAG_STICKY` etc., settable via `node -g`) but had no selector
  filter counterpart, and `scratch` didn't exist at all. The real
  sxhkdrc's `!scratch` segment would otherwise fail to parse. Added
  `FILT_STICKY`/`FILT_PRIVATE`/`FILT_LOCKED`/`FILT_MARKED` (checked
  against the real node flag bits in `src/ipc_selector.c`) and
  `FILT_SCRATCH` (always evaluates false: shale's scratchpad windows never
  enter the BSP tree at all, per the architecture note in `docs/ipc.md`'s
  `scratchpad` section, so no tree node this filter runs against can ever
  be one -- this is a deliberate, documented divergence, not a stub).
- **Implementation bug:** `-i`/`-p` were swapped relative to real bspwm.
  `bspwm.1.asciidoc` has `-p`/`--presel-dir` and `-i`/
  `--insert-receptacle`; shale had `-i`/`--presel-dir` and no short flag
  at all for `--insert-receptacle`. The real sxhkdrc's `bspc node -p
  {east,south}` line (labeled "set split direction" by the user, but
  actually presel-dir) would otherwise fail to parse. Fixed by swapping
  the short-flag bindings in `src/ipc_parse.c` (long-form spellings
  unchanged). This is a breaking rename of already-shipped, already-tested
  IPC surface, done deliberately for bspwm fidelity -- every call site was
  grepped and updated in the same commit (`test/contract/node.sh`,
  `test/contract/lib.sh`, `test/tty_smoke_demo.sh`, `docs/ipc.md`).
- **Missing grammar:** `desktop -l` only accepted literal `tiled`/
  `monocle`; real bspwm's `CYCLE_DIR := next|prev` is also valid there
  (`bspwm.1.asciidoc`). The real sxhkdrc's `super + m` -> `bspc desktop -l
  next` binding would otherwise fail. Added `next`/`prev` as accepted
  values in `src/ipc_parse.c`; since shale only has two layout modes right
  now, both cycle values just toggle between them (`src/ipc_exec.c`).
  Contract-tested via `subscribe desktop_layout --json` in
  `test/contract/desktop.sh` (query -T has no layout field to assert
  against directly, only the container split-type field, so the event
  stream is the real assertion point).

Confirmed and deferred, not silently unhandled (per CLAUDE.md's problem
taxonomy, "later-phase dependency"):
- Real bspwm's `-t`/`--state ~|[~]STATE` (bare `~` toggles to the last
  state; `[~]STATE` reverts to the last state if the current state already
  matches `STATE`, per `bspwm.1.asciidoc`) is not implemented. Shale's
  `-t`/`--state` only accepts a literal state word today, with no concept
  of "last state" tracked anywhere on `shale_node`. This is not exercised
  by the real sxhkdrc (it only uses plain `-t {tiled,pseudo_tiled,
  floating,fullscreen}`), so it isn't a blocker for the fixture test or
  the daily-drive attempt. Adding real "last state" tracking touches every
  site that transitions `shale_node.state` (not just `NACT_STATE`'s own
  handler), which is bigger than a contained parser fix; deferred rather
  than done partially. A bare `~` or `[~]STATE` argument today produces an
  explicit parse error ("invalid state '~'"), not a silent no-op, so this
  is a real but already-visible gap, not a hidden one. Revisit alongside
  any future Phase 5 node-state-history work.

Real sxhkdrc fixture (`shale-hkd/fixtures/real_sxhkdrc`, a verbatim copy
of the user's actual `~/.config/sxhkd/sxhkdrc`) and
`shale-hkd/test_real_sxhkdrc.sh`:
- All 30 hotkey blocks / 117 lines parse and expand cleanly to exactly 90
  individual bindings, with **zero unsupported sxhkd syntax found** --
  brace expansion (single-group, multi-group cartesian products up to
  2x10, numeric ranges), chords/modifiers, XF86 keysyms (resolved by
  `xkb_keysym_from_name`, already generic in `src/bindings.c`), the `_`
  placeholder, and the real file's one `!`-escaped selector negation line
  all round-trip correctly.
- Confirmed harmless, not a bug: a few brace alternatives in the real file
  have a leading/trailing space inside the braces (e.g. `{ -5%, +5% }`,
  `{alt, control}`), which `shale-hkd`'s manual comma-splitter in
  `expand.c` doesn't trim. This produces a double space in a handful of
  expanded commands (e.g. `xinput  disable 12`). Confirmed harmless
  because the expanded string is only ever handed to `sh -c`, which
  collapses unquoted whitespace during its own argument splitting --
  verified directly by loading the real fixture and inspecting every
  logged `wm --bind` call, not assumed.
- The whole-tree `query -T` JSON has no per-desktop layout field to assert
  against (only a per-container split-type field, which is a different
  thing), so the new `desktop -l next/prev` contract coverage above
  observes the `subscribe desktop_layout --json` event stream instead.

Headless input-injection integration test (item 3): **confirmed
impractical, not attempted**. Checked
`/usr/include/wlroots-0.18/wlr/backend/headless.h` directly (not from
memory): it exposes only `wlr_headless_backend_create` and
`wlr_headless_add_output` -- there is no `wlr_headless_add_input_device`
or any virtual/synthetic input device API in this wlroots version's
headless backend at all. The only way to reach a real key-dispatch path
under `test/contract_test.sh`'s headless backend would be to hand-build a
`struct wlr_keyboard` and wire it into the backend manually, bypassing the
backend's own input device lifecycle entirely -- substantial new plumbing
disproportionate to what remains of Phase 4. `test/test_bindings.c`'s
existing unit-level coverage (real `shale_bindings_handle_key` dispatch,
forked marker commands) plus the contract-tested `wm --bind`/`--unbind`/
`--binds` surface remain the automated evidence; real key dispatch through
actual input hardware is manual-QA territory (Xephyr/DRM), same as
Phase 1/2's nested/DRM smoke checks.

`bspc`-aliasing setup for the user's own daily-drive soak: **a shell alias
does not work; a PATH-level `bspc` binary/symlink is required**, and this
was verified empirically, not assumed. `shale-hkd` shells every bound
command through a forked `sh -c COMMAND` (see `main.c`'s `bind_one`,
`expand.c`) -- it does not text-substitute `bspc` -> `shalec` anywhere, so
whatever resolves `bspc` on `$PATH` at the moment a binding *fires* is
what actually runs. Tested directly in this environment: `alias
bspc=echo; sh -c 'bspc hello'` does **not** run the alias -- it still
resolves and runs the real `/usr/local/bin/bspc` binary (visible from its
own error output), because shell aliases are session-local and are never
inherited by a child process, and a non-interactive `sh -c` subshell
doesn't source the interactive rc file that defines the alias in the
first place. Since the user's real `bspwm`/`bspc` are installed at
`/usr/local/bin/bspc` (from `/data/omega24/pkgs-git/bspwm`), the correct
setup for the daily-drive attempt is: **install (or symlink) a `bspc`
binary/symlink somewhere earlier in `$PATH` than `/usr/local/bin/bspc`
that points at (or execs) `shalec`, not a shell alias**. Checked this
account's actual `$PATH` (not assumed): `/home/omega24/.cargo/bin` :
`/usr/local/sbin` : `/usr/local/bin` : `/usr/sbin` : ... :
`/home/omega24/.local/bin` (last) -- so `~/.local/bin` is *behind*
`/usr/local/bin` here and would NOT shadow the real `bspc`; only
`~/.cargo/bin` (or `/usr/local/sbin`, which needs root) precedes it. Two
options, in order of robustness:
1. (Most robust, recommended) Don't rely on interactive-shell `$PATH`
   ordering at all: export a `PATH` in whatever session-startup script
   launches `shale`/`shale-hkd` (e.g. an `.xsession`-equivalent or the
   display-manager session script Phase 8 will eventually own) that
   prepends a dedicated directory containing a `bspc` -> `shalec`
   symlink. Every `sh -c` fork `shale-hkd` makes inherits that PATH,
   independent of what the user's interactive login shell's `$PATH`
   looks like. `test/phase4_bspc_path.sh` creates a repo-local wrapper
   directory for exactly this setup and prints the `export PATH=...`
   command to put in that launcher.
2. (Works today, more fragile) `ln -sf "$(command -v shalec)"
   ~/.cargo/bin/bspc` -- functional right now since `~/.cargo/bin` is
   first in this account's `$PATH`, but incidental (a rustup-owned
   directory, not something to depend on long-term) and would break if
   rustup's install layout or this account's `$PATH` changes.

Assumptions resolved this session:
- Which sxhkd syntax forms must be bit-for-bit compatible for the first
  daily-drive milestone: answered empirically by the real fixture test --
  every syntactic shape actually present in the user's real file is
  covered and none of it needed a compatibility shim beyond the IPC-level
  fixes above (`!` negation, `-p`/`-i`, `desktop -l next/prev`).
- Whether chain timeout duration should be configurable: yes, resolved by
  adding `bindings.chain_timeout_ms` (see above).

Missing or unverified:
- Full-day manual daily-drive soak is deferred by project decision. It is
  still required before Phase 4 can be marked `complete`, but it is no
  longer treated as a blocking prerequisite for Phase 5 work.
  See the `bspc`-aliasing setup above for what the user needs to do first.
  A first real TTY attempt found three implementation bugs now fixed with
  automated coverage where possible: held bindings did not repeat,
  tiled split ratios could collapse windows below a usable minimum size, and
  Ctrl+Alt+F1-F6 did not explicitly request wlroots VT switching. The VT fix
  is now confirmed working in a real TTY session by user report.
- Headless input-injection coverage (see above: confirmed impractical in
  this wlroots version, not a gap left open by omission).

Remediation:
- Before marking Phase 4 complete, user performs the daily-drive soak using
  the PATH-level `bspc` wrapper described above, and records the result in
  `docs/manual-qa.md`.
- Revisit headless input-injection if a future wlroots version adds a
  virtual input device API to the headless backend.
- Revisit `-t`/`--state ~|[~]STATE` alongside any future node-state-history
  work (see "Confirmed and deferred" above).

## Phase 5 — Multi-monitor, desktops, rules, Xwayland

Status: **complete**.

Implemented early:
- Multiple wlroots outputs can be added to the layout.
- Single `shale_monitor` and `shale_desktop` structs exist.
- The current singleton monitor/desktop are now wired into the Phase 5 graph
  shape (`mon`/`mon_head`/`mon_tail`, monitor desktop ring, focused desktop
  helper), while preserving single-monitor behavior.
- Tree layout, selector, stack/report, and seat-focus paths read through the
  focused monitor/desktop graph instead of directly assuming the singleton
  fields.
- IPC execution paths for node/desktop/monitor/query behavior now act
  through the focused graph objects and graph iteration; later Phase 5
  commits filled in the real multi-monitor operations described below.
- `monitor -a` adds empty desktops to the focused monitor's desktop ring;
  `monitor -d` renames/adds/removes empty desktops to match the requested
  ring. Contract coverage asserts `query -D` observes the expanded ring.
- `monitor -o` reorders the focused monitor's existing desktop ring and
  rejects missing, duplicate, or incomplete name lists. Contract coverage
  asserts the reordered ring through `query -D`.
- `desktop -f`/`desktop -a` can focus desktops in the current monitor ring;
  contract coverage focuses an empty desktop added by `monitor -a`, verifies
  `query -T` switches to that empty tree, then restores the original desktop.
- `desktop -r` removes empty dynamically-added desktops; the bootstrap
  desktop/monitor are no longer special-cased (see below), so the only
  remaining removal guard is the generic "cannot remove the only desktop"
  (and the ordinary "is not empty" check).
- `desktop -m MONITOR_SEL` moves the selected desktop to another monitor's
  ring, refusing to empty the source monitor. The implemented behavior is
  bspwm's non-`--follow` form: if the moved desktop was active on the
  focused monitor, focus remains on that source monitor and falls back to
  another desktop there. Contract coverage in `shale:contract_multimonitor`
  verifies the only-desktop guard, moving an empty desktop to the next
  monitor, focusing it there, and moving it back.
- `desktop -s DESKTOP_SEL` swaps two desktops either within one monitor's
  ring or across monitors, updating each monitor's focused desktop pointer,
  desktop ownership, visibility, and relayout. This mirrors bspwm's desktop
  list pointer swap shape without `--follow`/sticky-node semantics (not yet
  exposed in Shale's parser/model). Contract coverage verifies same-monitor
  ring order through `query -D` and cross-monitor swaps in
  `shale:contract_multimonitor`.
- `monitor -s MONITOR_SEL` swaps the entire desktop rings between two
  monitors, preserving logical monitor focus while updating each moved
  desktop's owning monitor, visibility, and layout. Contract coverage
  verifies same-monitor no-op behavior and a two-monitor swap/restore via
  `query -D`.
- Rule matching now runs at xdg-toplevel map time for `state=scratch`,
  `state=floating`, and `state=fullscreen`.
  Pattern matching supports `class`, `class:instance`, and
  `class:instance:title` shapes against Wayland `app_id` and title (the
  X11-style instance field is accepted as empty or `*` because xdg-shell
  has no separate instance). A matching `state=floating` rule inserts the
  toplevel as a managed node and then detaches it through the same floating
  path used by `node -t floating`; contract coverage maps a real
  `app_id=FloatProbe` client and verifies `query -T -n focused` reports
  `state=floating`. A matching `state=fullscreen` rule uses the existing
  fullscreen tree transition immediately after insertion; contract coverage
  maps a real `app_id=FullProbe` client and verifies the focused node
  reports `state=fullscreen`. `layer=below|normal|above` is applied at map
  time through the same node-layer helper as `node -l`; contract coverage
  maps a real `app_id=LayerProbe` client and verifies the focused node
  reports `layer=above`. Initial node flags `sticky`, `private`, `locked`,
  `marked`, `urgent`, and `hidden` are applied from `on|off` rule values
  through the same helper as `node -g`; contract coverage maps a real
  `app_id=FlagProbe` client and verifies `locked` plus `marked` in
  `query -T -n focused`. `border=off|on` is applied at map time as a
  `borderless` node flag consumed by the border renderer; contract coverage
  maps a real `app_id=BorderProbe` client and verifies the flag in
  `query -T -n focused`. `center=on` applies to matching floating windows
  after their saved floating geometry is created, moving the floating
  rectangle to the center of the destination desktop's monitor rectangle;
  contract coverage maps a real `app_id=CenterProbe` client with
  `state=floating center=on` and verifies the rectangle is centered.
  `opacity=<0.0-1.0>`, `corner=<PX>`, and `blur=<on|off>` are now parsed
  at map time into per-node effect override metadata (`node.effects` in
  `query -T`) so Phase 6's renderer has stable window-scoped state to
  consume. Values are inert visually until Phase 6; contract coverage maps
  a real `app_id=EffectProbe` client and verifies the effective opacity,
  corner radius, and blur metadata in `query -T -n focused`.
  `desktop=<SEL>` routes the mapped node to the
  selected desktop before focus is assigned, with selector support for
  names plus `focused`/`next`/`prev`; contract coverage maps a real
  `app_id=DeskProbe` client to a background `routed` desktop, verifies it
  is absent from the current tree, then focuses `routed` and verifies it
  is present there. `monitor=<SEL>` routes the mapped node to the selected
  monitor's focused desktop with the same selector subset; multimonitor
  contract coverage maps a real `app_id=MonProbe` client through
  `monitor=next`, verifies it is absent from the source monitor, then
  focuses the next monitor and verifies it is present there. `follow=on`
  switches focus to the destination desktop/monitor after `desktop=` or
  `monitor=` routing and then focuses the new window; contract coverage
  maps a real `app_id=FollowProbe` through `desktop=routed-follow
  follow=on`, and multimonitor coverage maps `app_id=MonFollow` through
  `monitor=next follow=on`. Routed windows are inserted directly into the
  rule-selected desktop instead of being inserted into the source desktop
  and moved afterward, so source-desktop live presel/receptacle state is
  not consumed by a window that never belongs there; multimonitor contract
  coverage maps `app_id=PreselRoute` through `desktop=right` while a source
  presel is active and verifies the source placeholder survives. A matching
  `state=scratch` rule routes the
  toplevel to Shale's scratchpad list instead of the BSP tree. The old
  hardcoded `app_id == shale-scratch` capture path has been removed, so
  scratchpad capture is now declarative via `rule -a CLASS state=scratch`.
  Contract coverage verifies both sides: `app_id=shale-scratch` without a
  rule tiles normally, and `rule -a Firefox state=scratch` keeps a real
  `app_id=Firefox` headless client out of `query -N` while making it
  available to `scratchpad toggle`.
- `scratchpad promote` now promotes a visible scratchpad window into the
  focused desktop as a normal managed node and sets its `locked` flag. With
  no argument, it targets the focused visible scratchpad window; with
  `last`, it targets the most recently shown visible scratchpad window; and
  with a profile, it targets a visible scratchpad entry for that profile.
  Contract coverage extends the rule-captured `app_id=Firefox` case above:
  after `scratchpad toggle`, `scratchpad promote` increases `query -N` by
  one and `query -T` shows a managed Firefox node with the `locked` flag.
- `desktop --add-void [NODE_SEL]` now inserts a persistent empty BSP leaf
  beside the selected/focused leaf instead of returning the old deferred
  error. Normal window insertion splits around that empty leaf instead of
  consuming it. Contract coverage adds a void after `desktop -R`, verifies
  multiple `client:null` leaves in `query -T`, maps a real headless client,
  and verifies the void leaves remain present.
- `node --split DIR COUNT` now splits the selected leaf into N equal BSP
  slots along the requested direction, preserving the selected leaf and
  filling the other slots with queued void leaves. This keeps the tree
  binary internally while supporting layouts like a left half plus three
  equal stacked slots on the right (`node --split east 2`, then
  `node biggest.~window --split south 3`). Parser coverage rejects invalid
  directions and non-integer counts, unit coverage verifies the exact nested
  geometry, and the IPC contract exercises the command through `shalec`.
  Upcoming clients consume queued count-split slots in tree order before
  normal insertion splits another window; explicitly focusing an empty leaf
  before mapping a new client also marks it for consumption. Queued empty
  slots render with the same `presel_feedback_color`,
  `presel_feedback_fill_alpha`, and border-width styling as visual
  preselection feedback, and that feedback is destroyed when the slot is
  consumed.
- Tiled layout now enforces both pixel and proportional minimum split sizes:
  defaults keep the old `layout.min_window_width=80` and
  `layout.min_window_height=60` floors, and add
  `layout.min_window_width_ratio=0.10` plus
  `layout.min_window_height_ratio=0.10`. Layout uses the larger floor against
  the desktop layout axis, not the current nested parent rectangle. Automatic
  insertion avoids splitting leaves that cannot fit two minimum-sized
  children, and count split refuses impossible counts instead of creating
  unusable slots.
- Xwayland integration exists behind `xwayland.enabled` (default
  `true`). At startup Shale creates wlroots' lazy Xwayland server, wires it
  to the compositor seat, exports `DISPLAY` when wlroots provides a display
  name, and registers a `new_surface` listener. Changing
  `xwayland.enabled` live toggles whether Shale-spawned children inherit
  that `DISPLAY`; the wlroots object itself is kept until compositor
  shutdown because destroying/recreating it in one run is not supported by
  the current wlroots integration. Contract coverage verifies the config
  key round-trips through IPC; if the host lacks the Xwayland binary,
  wlroots may decline creation, which Shale logs without failing the config
  IPC request. X11 surface management and contained smoke coverage are
  described below.
- The first monitor and its first desktop are no longer embedded fields on
  `shale_server` -- they're heap-allocated through the same `make_monitor`/
  `make_desktop` path as every other monitor/desktop, closing two real bugs
  this exposed: `shale_server.monitor.id`/`.desktop.id` were never assigned
  (no `next_monitor_id` counter existed at all, and the embedded desktop
  bypassed `make_desktop`'s id allocation, so it stayed `0` forever -- both
  invisible until monitor/desktop ids are ever surfaced over IPC, but a
  real latent bug), and `shale_desktop_remove`'s embedded-singleton guard is
  gone now that there's no singleton to special-case. This groundwork
  precedes real per-output monitor creation (multiple real monitors will
  need every monitor allocated the same way, not one embedded + N heap).
  Default names for the first monitor/desktop are now real, allocated
  values ("Monitor"/"Desktop") instead of an empty string that `query -M`/
  `-D` used to render as the literal fallback `"0"` -- a visible, intended
  side effect of this fix, not a regression (`test/contract/query.sh`,
  `test/contract/wm_restart_hard.sh` updated to match).
- `node -d DESKTOP_SEL` moves a window's real tree membership (not just a
  label) from its current desktop to another desktop in the same monitor's
  ring: `shale_node_owning_desktop` finds which desktop actually owns a
  node by walking to its tree root and matching desktop roots (no node had
  a desktop back-pointer before this), and `shale_tree_move_toplevel_to_desktop`
  detaches it from that desktop's tree and inserts it into the destination
  desktop's tree, disabling its scene node if the destination isn't the
  currently visible desktop. Emits a real `node_transfer` event.
  Found and fixed while adding this: `unlink_from_tree`/
  `insert_node_into_tree` and the two presel-receptacle helpers
  (`presel_collapse_receptacle`/`presel_split_receptacle`) all hardcoded
  `shale_focused_desktop(server)` regardless of which desktop a node
  actually belonged to -- latent since single-desktop but a real bug now
  that `monitor -a` can create background desktops (e.g. closing or
  preselecting on a window on a non-focused desktop would have mutated the
  wrong desktop's tree). All four now take/resolve the node's actual
  owning desktop. Also fixed the `node_transfer` event/JSON shape to match
  bspwm's real 6-field format (`src_monitor src_desktop src_node
  dst_monitor dst_desktop dst_node`, `bspwm.1.asciidoc`) instead of the
  placeholder 5-field shape recorded in `docs/ipc.md` before any emitter
  used it. Contract coverage in `test/contract/node.sh` moves a real mapped
  window to a throwaway desktop and back, asserting via `query -T`'s JSON
  node id on each side of the move.
- Each monitor's own rectangle is now the single source of truth for that
  monitor's layout, closing the real "retiles larger fine but does not
  shrink back down" bug: the old single global `server->layout_box`
  (recomputed as the union of every output, via
  `wlr_output_layout_get_box(layout, NULL, ...)`) is gone entirely, replaced
  by `shale_output_update_monitor_rect(server, output)`, which recomputes
  only the rectangle of the specific monitor whose output changed
  (`wlr_output_layout_get_box(layout, output->wlr_output, ...)`), and
  `shale_desktop_layout_rect(d)`, which every tiling/monocle/fullscreen/
  scratchpad/presel site now reads through instead of the old global.
  `shale_tree_relayout` is now a thin wrapper around a new monitor-scoped
  `shale_tree_relayout_monitor(server, m)`, which relayouts `m`'s own
  focused desktop regardless of which monitor currently has global focus --
  needed so a resize of a non-focused monitor (once real multi-monitor
  exists) doesn't silently no-op. Direct unit regression coverage in
  `test/test_tree.c` (`test_monitor_rect_independence`) builds two monitors
  with distinct rectangles and asserts each relayouts independently, and
  that shrinking one's rectangle actually shrinks its own leaves without
  touching the other's; contract coverage in `test/contract/monitor.sh`
  exercises the same shrink-then-grow-back through the real `monitor
  --mode` IPC command via `query -T`.
- Real per-output monitor creation: `server_new_output` no longer special-cases
  only the first `wlr_output`. Every connected output either reuses an
  existing output-less bootstrap monitor for the first output via
  `shale_monitor_bind_output`, or gets a brand-new `shale_monitor` (named
  from the `wlr_output`'s own name) with its own default desktop, inserted
  into `mon_head`/`mon_tail` in bspwm's rectangle order (top-to-bottom, then
  left-to-right) via a new `insert_monitor_sorted`. This is what actually
  gives two real displays independent desktop rings and layout rectangles
  instead of one BSP tree spanning the union of both screens' geometry.
  Unit-tested directly in `test/test_tree.c`
  (`test_monitor_bind_output_ordering`) with three synthetic outputs at
  distinct rectangles, since the headless test backend only ever creates
  one real output today -- full IPC-level verification against two real
  outputs (and hot-plug removal policy) is deferred to the next steps in
  this same effort (headless multi-output test support, then mirroring and
  hot-plug).
- **Implementation bug found during manual multi-monitor testing:** unplugging
  a monitor left its logical `shale_monitor`, desktop ring, and BSP tree in
  place with only `monitor->output` cleared. Windows on that monitor were
  therefore still logically present but rendered against a dead output, so
  they could not be reached normally. `output_destroy` now calls
  `shale_monitor_unbind_output`: if another monitor survives, the
  disconnected monitor's active desktop tree is merged into the fallback
  monitor's active desktop so one-window-per-monitor sessions remain visible
  as one tiled desktop after unplug. Any non-active desktops from the
  disconnected monitor are appended to the fallback monitor's ring, and the
  dead logical monitor is removed from `query -M`. If no other monitor
  exists, the old output-less bootstrap behavior
  remains because there is nowhere to migrate windows. Unit coverage in
  `test/test_tree.c` verifies both focused and background monitor unplug
  graph transitions. Real physical unplug/replug smoke is recorded as
  user-reported pass in `docs/manual-qa.md`. A follow-up real smoke exposed
  that focused-monitor unplug crashed during the merge relayout
  because `server->mon` still pointed at the removed monitor while border
  updates resolved `shale_focused_desktop(server)`; fixed by switching
  global monitor focus to the fallback before merging and relayout.
- A later manual unplug check exposed a remaining floating-window variant:
  floating toplevels on the unplugged monitor could remain logically managed
  but offscreen because they are global entries positioned by geometry, not
  part of the desktop tree merge. `shale_monitor_unbind_output` now migrates
  floating toplevels whose geometry resolves to the removed monitor into the
  survivor monitor rectangle. Unit coverage in `test/test_tree.c`
  (`test_unplug_monitor_migrates_floating_toplevel`) verifies the floating
  node remains managed and reachable on the fallback monitor.
- Real monitor focus and cross-monitor node transfer: `monitor -f SEL`
  now updates the focused monitor (`server->mon`), refocuses that monitor's
  focused client when one exists, relayouts the monitor, and emits
  `monitor_focus`. `node -m MONITOR_SEL` now moves the target node into the
  destination monitor's focused desktop using the same real tree-membership
  transfer path as `node -d`, with a 6-field `node_transfer` event. This
  also fixed a latent monitor-scope layout bug: `insert_node_into_tree`
  now relayouts the monitor that owns the destination desktop instead of
  assuming the globally focused monitor. Contract coverage exists in the
  new `shale:contract_multimonitor` Meson test: it starts headless with
  `SHALE_HEADLESS_EXTRA_OUTPUTS=1`, focuses `next`/`prev` monitors, maps a
  real headless xdg-shell client, moves it to the second monitor with
  `node -m next`, and moves it back with `node -m prev`, asserting `query
  -T` on each monitor.
- **Implementation bug found during manual multi-monitor testing:** after
  `node -m`, the moved window's Wayland surface could still be the seat's
  focused surface, so a later focus of that same window returned early from
  `shale_focus_toplevel` before updating `server->mon` or the owning
  desktop's focus. The next mapped window could then insert through the
  original monitor while that desktop's focus pointed at a node owned by
  the destination monitor, corrupting the tree and sometimes crashing.
  Fixed by making `shale_focus_toplevel` always run the tree/monitor focus
  bookkeeping, even when the Wayland keyboard surface is already focused,
  and by resolving the node's owning desktop instead of using
  `shale_focused_desktop(server)`. Regression coverage was added to
  `shale:contract_multimonitor`: move a window to the next monitor, focus
  it by node id while the original monitor was still focused, map a second
  client, and assert both windows remain on the destination monitor.
- Some monitor command parsing/execution exists for output mode, scale, and
  position on the first output.
- Rule storage exists.
- Scratchpad core exists outside the BSP tree.
- Receptacle insertion exists.
- `test/memory_baseline.sh` records headless Pixman/GLES RSS, PSS, private
  memory, and mapped-file attribution before more Phase 5 state is added.
- Headless multi-output test support: `SHALE_HEADLESS_EXTRA_OUTPUTS=<N>`
  makes `main.c` call `wlr_headless_add_output` N extra times after backend
  start (found the real headless backend inside the multi-backend
  `wlr_backend_autocreate` always wraps things in, via
  `wlr_multi_for_each_backend`, since `wlr_backend_is_headless` on
  `server.backend` itself is always false). Verified manually: with
  `SHALE_HEADLESS_EXTRA_OUTPUTS=2`, `query -M` reports three independent
  monitors, each with its own `query -D` desktop ring, confirming the
  per-output monitor creation above actually works with more than one real
  output, not just in the unit tests. No confirmed wlroots-side env var for
  this existed in the installed 0.18 version, so this is shale's own,
  version-independent mechanism; documented in `docs/testing.md`.
- `wlr-output-management` is now wired up at the protocol level:
  `shale_output_management_init` creates the manager global, publishes the
  current output heads through `wlr_output_manager_v1_set_configuration`,
  republishes after output geometry/destroy changes, and handles client
  `test`/`apply` requests through `wlr_output_configuration_v1_build_state`
  plus `wlr_backend_test`/`wlr_backend_commit`. Position changes are applied
  to Shale's output layout manually, as required by wlroots, and
  enable/disable reuses the same monitor bind/unbind policy as real
  hot-plug: disabled outputs migrate/park desktops according to
  `shale_monitor_unbind_output`, and re-enabled outputs bind back into the
  monitor graph. Compile and existing monitor/multi-monitor contracts cover
  regressions; external output-management smoke is recorded as user-reported
  pass in `docs/manual-qa.md`.
- Phase 6 startup work exposed a headless startup hang when the
  output-management global tried to publish a configuration before any output
  head existed. `shale_output_management_update` now no-ops until the output
  list is non-empty; main, multi-monitor, three-monitor, and Xwayland
  contracts cover the startup path after the fix.
- Xwayland surface management now creates `shale_toplevel` entries for
  `wlr_xwayland_surface` objects instead of only logging them. A thin
  toplevel helper layer abstracts surface lookup, app/class/title metadata,
  configure/activate/fullscreen/close/kill operations, and geometry so the
  existing BSP tree, scratchpad, IPC node actions, focus, query JSON, and
  rule paths can operate on either xdg-shell or Xwayland clients. Normal
  X11 windows enter the shared map/unmap path and can be tiled, floated,
  focused, closed, and matched by rules (`class:instance:title` for
  Xwayland; existing xdg app-id/title behavior is preserved). Override-
  redirect X11 surfaces are kept outside the BSP tree and shown at their
  requested coordinates. `test/contract_xwayland.sh` now provides contained
  smoke coverage with a tiny XCB client, verifying map/query and `node -k`
  through the real Xwayland path.
- Scoped config now stores monitor- and desktop-specific overrides through
  the same key/value backend using stable monitor/desktop IDs, with lookup
  order `desktop -> monitor -> global` where a desktop context is known.
  `shalec config -m SEL KEY [VALUE]` and `shalec config -d SEL KEY [VALUE]`
  both resolve selectors, get inherited values, and set scoped overrides
  without mutating the global value. Layout/border/scratchpad/preselection
  reads that have a desktop context consume those scoped values. Parser
  coverage asserts both `-m` and `-d`; direct tree coverage verifies scoped
  `window_gap` changes layout; contract coverage verifies inherited get,
  scoped set, global isolation, desktop-over-monitor precedence, and that
  `xwayland.enabled` is rejected as a scoped key.
- Query scope narrowing is implemented for the real monitor/desktop graph:
  `query -m SEL -D` lists only that monitor's desktop ring, `query -d SEL
  -D` lists that desktop, `query -m/-d -M` resolves to the scoped monitor,
  `query -m/-d -N` limits listed node IDs to the selected scope, and
  `query -T` without `-n` dumps the scoped desktop tree. Contract coverage
  asserts the single-monitor forms and multimonitor narrowing across
  separate `left`/`right` monitor desktop rings.
- Three-output contained smoke coverage exists in
  `test/contract_three_monitor.sh`: it starts Shale with
  `SHALE_HEADLESS_EXTRA_OUTPUTS=2`, verifies three independent headless
  monitors, names each monitor's focused desktop separately, asserts
  scoped `query -m focused/prev/next -D` sees independent rings including
  wraparound, and sends `wm -q` then waits for the compositor process to
  exit. This is not a substitute for the required real three-monitor
  NVIDIA exit check, but it covers the same graph and shutdown path in a
  contained backend.
- Contained Xwayland client smoke is now automated in
  `test/contract_xwayland.sh`. The test builds a tiny XCB client, launches
  it through Shale's `-s` startup path so it inherits the compositor's
  exported `DISPLAY`, waits for the X11 window to map, verifies `query -T`
  reports the managed Xwayland client class/title, and exercises `node -k`
  on that client. This also found and fixed a real implementation bug:
  Shale's broad SIGCHLD handler was calling `waitpid(-1, ...)`, which
  reaped wlroots' Xwayland child before wlroots could wait for it, causing
  Xwayland to disconnect with `waitpid ... No child processes`. Shale now
  tracks only its own spawned shell/hotkey/scratchpad children in
  `src/child.c` and reaps those specific PIDs.

Memory baseline on this host, captured with `test/memory_baseline.sh
--seconds 5` on 2026-07-09:
- Headless Pixman: RSS 11,800 kB, PSS 6,466 kB, private dirty 4,528 kB.
  The largest mapping is the 1280x720 wlroots shm output buffer
  (`/dev/shm/wlroots-*`, 3,600 kB).
- Headless GLES2/Mesa iris: RSS 91,016 kB, PSS 23,744 kB, private dirty
  14,640 kB. The largest RSS mappings are Mesa/Gallium (41,816 kB) and
  LLVM (23,932 kB); Shale's own heap is 8,076 kB. Treat PSS/private memory
  as the useful regression signal, not raw RSS.

Manual exit evidence:
- Real physical hot-plug/replug, external `wlr-output-management`, real
  three-monitor NVIDIA behavior, and scratchpad parity were reported as
  manually tested and passing by the user on 2026-07-12. Exact command/client
  transcripts were not captured in this repository; see `docs/manual-qa.md`
  for the recorded evidence entry.

Deferred to Phase 6:
- Visual rendering of per-window effect overrides (`opacity=`, `corner=`,
  and `blur=`). Phase 5 stores and reports the metadata; Phase 6's renderer
  consumes it.

## Phase 6 — Effects pipeline

Status: **active / partial**.

Implemented:
- `src/shaders/README.md` reserves the shader location.
- Config namespaces for blur, corner, shadow, and animation exist as inert
  runtime values.
- `query --effects` exposes initial scene render instrumentation:
  frame-event count, successful scene commits, and scene commit failures.
  This replaces the old empty-array placeholder and gives Phase 6 a contract
  surface before individual effect passes are added.
- Opacity is the first real effect slice. `opacity.enabled` and
  `opacity.default` are live config keys, rule-driven `opacity=<0.0-1.0>`
  overrides the configured default per window, effective opacity is applied
  to every wlroots scene buffer under the managed toplevel via
  `wlr_scene_buffer_set_opacity`, and `query --effects` reports opacity pass
  run/skip counters plus configured enabled/default state. Contract coverage
  maps an `opacity=0.8` rule client and verifies the opacity pass counter
  increases.
- Corner-radius metadata now follows the same effective-value path the
  renderer will consume: `corner.radius` is a live global/scoped config key,
  `rule -a ... corner=PX` overrides it per window, and `corner=0` explicitly
  suppresses a nonzero configured default. `query -T` reports the effective
  radius, and `query --effects` exposes corner run/skip counters plus the
  configured radius so the eventual SDF mask pass has a stable introspection
  row. Contract coverage verifies configured defaults, rule override,
  explicit zero override, and the `query --effects` row.
- Rounded corner scene-node fallback was removed after manual inspection:
  approximating an SDF with many tiny scene rects was laggy and could show
  mismatched corner/border color. The straight border strips still stop
  before the configured corner radius so the final shader path can own the
  curved edge, but `query --effects` now reports `visual:"shader-pending"`
  until the GLES SDF pass lands. The shader implementation should replace
  this with one GPU pass rather than reintroducing per-pixel scene nodes.
- Rounded corners have an initial GLES2 SDF overlay pass in the custom render
  wrapper, but it is disabled by default behind `corner.sdf.enabled=false`
  after a real-session manual test found that the direct GLES pass could leave
  client windows blank. When explicitly enabled with a GLES2 renderer and at
  least one visible window has a nonzero effective corner radius, Shale builds
  the wlroots scene output state, binds the output buffer's GLES FBO, and
  draws one SDF quad per rounded window using the effective border color plus
  optional `corner.mask_color`; `query --effects` reports `visual:"sdf"` only in that
  opt-in mode and `visual:"shader-pending"` otherwise. Headless GLES
  verification is blocked on this host because wlroots cannot create a GLES2
  renderer for the headless backend without a DRM FD, so nested X11/Wayland
  or real TTY DRM visual smoke is still required before enabling it by
  default. Because this is still an overlay rather than a true pre-composite
  window mask, it now damages the whole output while SDF corners are present
  or were present on the previous frame so stale corner pixels are cleaned up
  when windows close. The overlay draw list now follows scene stacking order
  and clips lower SDF quads against higher rounded window shapes, not whole
  bounding boxes, so a floating window's rounded cutout can reveal lower
  rounded window content instead of suppressing it. `corner.mask_color`
  supports `#RRGGBBAA` and now defaults to transparent (`#00000000`);
  setting an opaque mask color intentionally paints those cutouts instead.
  Presel and queued empty-region feedback borders now use the same configured
  `corner.radius` edge shortening as real window borders, so rounded-corner
  sessions no longer draw square presel outlines.
- Planned replacement for the current rounded-corner overlay: render each
  managed window into an intermediate texture, apply the SDF mask to that
  texture, then composite the masked texture in Shale's normal scene/stacking
  order. This is the chosen Phase 6 architecture over custom wlroots scene
  nodes or subsurface-only clipping because it gives correct layer/floating/
  scratchpad ordering without relying on private wlroots scene internals, and
  it removes the current full-output-damage and occlusion approximation once
  implemented.
- Floating windows now use `floating.width_ratio` and
  `floating.height_ratio` as live config keys for their initial floating
  rectangle, and floating outer geometry is clamped to the monitor. This fixes
  the Phase 6 visual regression where floating a tiled full-height window and
  moving it could leave the bottom border offscreen.
- Scene render instrumentation exposes wlroots render-timer fields.
  `query --effects` reports `timer_samples`, `last_render_ns`, and
  `avg_render_ns` on the `scene` row alongside frame/commit/failure
  counters. Render timers are currently opt-in with `SHALE_RENDER_TIMER=1`
  because real DRM/GLES startup on the Intel iris TTY path crashed during
  the first scene commit with timers enabled. Pixman software rendering and
  the default runtime keep those timing fields at zero.
- Renderer and visible-buffer introspection are exposed on the same scene
  row: `renderer` identifies the active wlroots renderer
  (`pixman`/`gles2`/`unknown`), `software` marks the Pixman
  fallback, and `last_buffers`/`avg_buffers`/`max_buffers` count visible
  scene buffers observed before each scene commit. The headless contract pins
  the Pixman fallback shape; GPU renderer values remain environment-specific
  and are left for nested/manual Phase 6 evidence.
- Scene damage instrumentation now records wlroots scene damage-ring
  snapshots at commit time plus output damage/needs-frame events.
  `query --effects` reports damage-frame counts, empty-damage frame counts,
  last/max damage rectangle counts, and output event totals on the `scene`
  row.
- Existing metadata-driven effect application now records dirty/clean counts
  for opacity and corner metadata. Dirty means the effective value for that
  node changed since its last effect application; clean means the path was
  visited with the same value. This is not region damage tracking yet, but it
  gives the eventual custom render path a tested invalidation counter to
  replace with per-effect damaged-region accounting.
- Metadata-driven effect changes now schedule an output frame and expose
  per-effect `invalidations` plus a scene-level `effect_frame_requests`
  counter in `query --effects`. This is still not per-region damage
  tracking; it is the explicit frame-invalidation hook the later custom
  render path will narrow to effect-specific damaged regions.
- Effect rule changes are now live for already-managed windows. `rule -a` and
  `rule -r` recompute only the Phase 6 effect metadata (`opacity=`,
  `corner=`, `blur=`) for existing clients, leaving placement/state rule
  behavior map-time only. Contract coverage maps a client before adding its
  effect rule, verifies `query -T` updates without remapping, and verifies
  removal restores configured/default effective values.
- Blur now has the same effective metadata/introspection path as the other
  early Phase 6 effects. `blur.enabled` gates rule-driven `blur=on`,
  `blur.exclude` suppresses matching windows by `app_id`/class, instance, or
  title pattern, `query -T` reports the effective blur state, and
  `query --effects` exposes blur run/skip/excluded and dirty/clean counters.
  This is still metadata only; the dual-kawase visual pass remains missing.
- The remaining Phase 6 effect metadata knobs are now surfaced together.
  `query -T` reports the per-node effective shadow object next to
  opacity/corner/blur and the per-node effective animation timing object,
  `query --effects` reports configured blur strength/exclusions, effective
  shadow state (`shadow.enabled`, radius, opacity, and offset) with run/skip
  plus dirty/clean counters, and animation timing config for window
  open/close, move, resize, and workspace transitions. Animation metadata
  now has the same run/skip, dirty/clean, and invalidation counters as the
  other Phase 6 metadata passes. Contract coverage exercises all effect
  config keys and verifies shadow and animation dirty/invalidation accounting
  with a mapped client. Visual animation passes remain missing.
- Shadow has an initial visual software fallback: when effective shadow state
  is enabled, Shale creates a black translucent scene-rect behind the managed
  window using `shadow.radius`, `shadow.opacity`, and `shadow.offset`.
  `query --effects` reports this as `visual:"rect"`. This is not the final
  separable gaussian silhouette pass, but it verifies scene-level visual
  plumbing, stacking, visibility, and Pixman fallback rendering.
- `shale:effects_pixman_smoke` verifies the Pixman software-renderer fallback
  can start headless, map a real xdg-shell client with all Phase 6 effect
  metadata configured, and report software renderer/effect instrumentation
  through `query --effects`. This is a smoke test for the fallback path and
  metadata plumbing; reference-image visual diffing is still missing.
- Phase 6 verification exposed an Xwayland startup-order bug: starting
  Xwayland before IPC setup could block ordinary headless startup before
  contracts could drive the compositor. Shale now exports `WAYLAND_DISPLAY`
  before backend start, initializes IPC before optional startup commands, and
  starts Xwayland synchronously only when a startup command needs it; the
  live `xwayland.enabled` config toggle and the dedicated Xwayland contract
  still verify the Xwayland path.
- The output frame path now enters Phase 6 through `src/render.c`.
  `output.c` only handles the wlroots output frame signal and delegates to
  `shale_render_output_frame`, which owns scene-buffer accounting,
  damage-ring accounting, render-timer sampling, `wlr_scene_output_commit`,
  and frame-done delivery. This is the first custom render-loop wrapper: it
  still delegates drawing to wlroots' scene renderer, but it gives the blur,
  corner, shadow, and animation passes one owned place to hook rendering and
  per-effect damage.
- Initial per-effect damage tracking lives in the render wrapper. Before
  each scene commit, `src/render.c` builds output-local regions for enabled
  corner, blur, shadow, and animation effects from real window geometry and
  intersects each one with the current scene damage. `query --effects`
  exposes `damage_runs` and `damage_skips` for those rows, and the Pixman
  smoke asserts that all four enabled effect regions run when the mapped
  client damages them. This is pass gating only; shader rendering and
  idle-frame skip coverage still need to land.

Missing:
- Custom render loop beyond the initial wlroots scene wrapper.
- Idle-frame proof that untouched effect regions produce only damage skips.
- SDF fragment corner masking, blur, gaussian shadows, fade animations,
  move/resize animations, software fallback verification, and deeper effect
  introspection.

Assumptions to resolve:
- Exact wlroots renderer path to wrap for wlroots 0.18.
- Whether effect shaders live under BSD-2-Clause with the rest of the tree
  or require separate MIT notices as the roadmap currently says.

Remediation:
- Add idle-frame damage-skip coverage, then replace the existing scene-rect
  shadow fallback with the real shadow pass and implement corner, blur, and
  animation passes against the render wrapper.

## Phase 7 — Session & ecosystem polish

Status: **planned**.

Implemented:
- No Phase 7 protocol support is implemented yet.

Missing:
- Session lock, screencopy/image capture, screenshot IPC, clipboard IPC,
  `zwlr_layer_shell_v1` for background wallpaper clients plus shell surfaces
  such as waybar/wofi/mako, idle notify, cursor themes, HiDPI/per-output
  scaling polish, touchscreen input (`WLR_INPUT_DEVICE_TOUCH`/`wl_touch`
  forwarding), and touchpad gestures.

Assumptions to resolve:
- Which external tools are the compatibility targets for each protocol:
  swaylock/hyprlock, OBS, grim/slurp, waybar, mako, swayidle, etc.

Remediation:
- Implement after Phase 6 because layer ordering and capture behavior depend
  on the final stacking/effects model.

## Phase 8 — Packaging & release

Status: **planned**.

Implemented:
- Project version is `0.1.0` in `meson.build`.

Missing:
- Arch `PKGBUILD`, Nix flake, Debian packaging, systemd/dinit units,
  default configs, display-manager session files, man pages, release tag,
  and clean fresh-VM install evidence.

Assumptions to resolve:
- BasaltOS packaging path and service manager priorities.

Remediation:
- Start packaging only after Phase 7 protocols are usable enough for a real
  login session.

## Cross-phase cleanup queue

These are small, high-value tasks that unblock better phase tracking:
- Add CI skeleton or explicitly move CI out of Phase 0.
- Decide whether `transpose` is required.
- Done: Phase 3 contract tests are split by subject under `test/contract/`
  (`query.sh`, `desktop.sh`, `monitor.sh`, `config.sh`, `wm.sh`, `rule.sh`,
  `subscribe.sh`, `scratchpad.sh`, `node.sh`), sourced in order by
  `test/contract_test.sh` so a failure names one command family.
- Add a `test_rule` target once rules validate/apply options, not just store
  raw strings.
- Add a manual QA evidence file for nested, bare DRM Mesa, bare DRM NVIDIA,
  and daily-drive results.
- Keep docs and tests synchronized: a new `docs/ipc.md` row should land with
  parser coverage and either contract coverage or an explicit later-phase
  audit note here.
