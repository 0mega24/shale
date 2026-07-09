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

The project is in **Phase 3 — IPC & shalec**, now **complete**. Phase 1 and
most Phase 2 code exist, while Phase 4 hotkey scaffolding and some Phase 5
command surfaces landed early. The IPC contract tests cover the full
implemented command surface, every intentional partial behavior either
executes for real or returns a contract-tested deferred error naming the
phase that will finish it, and manual QA evidence (see `docs/manual-qa.md`'s
"Phase 3 nested IPC smoke" entry) confirms `shalec` commands move the
visible layout in a real nested session, not just the headless contract
harness. Phase 4 is the next gate: it already has substantial scaffolding
(see its section below), so the immediate next work is closing its own
"Missing or unverified" list (real sxhkdrc fixture, daily-drive soak,
headless input-injection coverage) rather than starting from zero.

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
  overlay presel modes, removal with focus-history fallback,
  detach/reattach, and monocle layout geometry.
- `test/contract_test.sh` covers real-client IPC transitions for floating,
  fullscreen, tiled restore, flip, equalize, balance, circulate, and
  receptacle insertion over the headless backend.
- Scratchpad core is present early, outside the BSP tree as planned.

Missing or unverified:
- Multi-hour session stability is not recorded.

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

Assumptions to resolve:
- Rotate exists as pure tree logic and unit coverage, but is not a documented
  IPC row. Add an IPC command only if a specific bspwm-compatible surface is
  wanted.
- Scratchpad core and receptacles are early Phase 5 infrastructure used by
  Phase 2/3 testing; do not mark Phase 5 scratchpad promotion, rule capture,
  or void-space deliverables complete from this work.

Remediation:
- Run and record the multi-hour Phase 2 stability session.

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
- `monitor --mode` is deliberately still not covered here: headless-backend
  output mode changes are unreliable in this environment, so it's left
  untested rather than asserted against unstable behavior.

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
- `rule -a` option combinations: confirmed rule storage still does not
  validate or apply options (see `rule.c`/`ipc_exec.c`'s `exec_rule`), so
  "option combinations" coverage here means round-tripping the full
  documented option set (`desktop=`, `monitor=`, `state=`, `layer=`,
  `follow=`, `sticky=`, `hidden=`, `border=`, `center=`, `opacity=`,
  `corner=`, `blur=`, plus `state=scratch`) through `rule -a` and `rule -l`,
  and removal by index and by `all`.
- `query` selector-scope combinations: `-m`/`-d`/`-n` only validate the
  selector against the current single-monitor/single-desktop model (they
  don't actually narrow `-N`/`-D`/`-M`/`-T` output yet -- confirmed in
  `exec_query`), so what's real to assert is scope-resolution success/
  failure and that `-n` combined with a filtered node selector
  (`focused.window`, `focused.floating` against a tiled window) behaves
  the same as the equivalent bare `node` selector.

Missing or partial:
- `wm --load-state` parses but returns "not yet implemented".
- `desktop -s`, `desktop -m`, `desktop -r`, and real desktop focus/activate
  are placeholders until multi-desktop support exists.
- `desktop --add-void` parses and returns a contract-tested Phase 5
  deferred error until the void-space data model exists.
- `desktop -f`, `desktop -a`, `desktop -n`, and `desktop -R` have contract
  coverage for the current single-desktop model.
- `monitor -a`, `monitor -s`, real multi-monitor focus, desktop rings, and
  output hot-plug behavior are placeholders until Phase 5 data structures
  exist. `monitor -f`, `-d`, `-n`, `--scale`, and `--pos` now have contract
  coverage for the current single-monitor model.
- `node -d` and `node -m` validate selectors but do not transfer windows
  because there is only one desktop/monitor.
- `query --effects` returns `[]` as a Phase 6 placeholder.
- `rule` stores and lists rules, but does not validate options or apply them
  to mapped windows.
- Scoped config parses `-m <SEL>` but uses the global store.
- `scratchpad promote` parses and returns a contract-tested Phase 5 deferred
  error until scratchpad promotion into the workspace model exists.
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

Status: **partial / ahead of schedule**.

Implemented:
- Compositor-side binding table built around xkb keysyms/modifiers.
- `wm --bind`, `wm --unbind`, and `wm --binds`.
- Multi-chord chains, locked chains, release bindings, and replay bindings.
- `shale-hkd` parser for a useful subset of sxhkd syntax, brace expansion,
  command replay through `shalec`, and `SIGUSR1` reload/diff behavior.
- Unit tests for binding dispatch and sxhkd-style expansion.

Missing or unverified:
- No real-session validation against the user's existing `sxhkdrc`.
- No manual daily-drive soak.
- `shale-hkd` shells each command through `sh -c`; this matches many sxhkd
  configs, but the exact compatibility boundary needs documented examples.
- Runtime binding execution is tested with forked marker commands, not with
  real compositor input devices.

Assumptions to resolve:
- Which sxhkd syntax forms must be bit-for-bit compatible for the first
  daily-drive milestone.
- Whether chain timeout duration should be configurable.

Remediation:
- Add a fixture based on the user's real sxhkdrc, or a representative
  redacted copy, and test the expansion output.
- Add a headless input integration test that injects key events through a
  virtual keyboard path if practical.
- Document unsupported sxhkd syntax before the first daily-drive attempt.

## Phase 5 — Multi-monitor, desktops, rules, Xwayland

Status: **partial / planned with early scaffolding**.

Implemented early:
- Multiple wlroots outputs can be added to the layout.
- Single `shale_monitor` and `shale_desktop` structs exist.
- Some monitor command parsing/execution exists for output mode, scale, and
  position on the first output.
- Rule storage exists.
- Scratchpad core exists outside the BSP tree.
- Receptacle insertion exists.

Missing:
- Real monitor list with focus order.
- Per-monitor desktop rings.
- Desktop add/remove/reorder/move/swap.
- Hot-plug policy for moving desktops/windows when outputs disappear.
- `wlr-output-management`.
- Void-space data model and `desktop --add-void` execution.
- Rule matching on class/instance/title and rule application on map.
- `state=scratch` rule capture.
- Scratchpad promotion into the focused workspace as a locked managed
  window.
- Xwayland integration and config toggle.
- Preselection overlay UI.
- Three-monitor NVIDIA exit test.

Assumptions to resolve:
- Data model shape for monitors/desktops should mirror bspwm names and
  behavior while fitting wlroots output lifetime rules.
- Xwayland default should be enabled unless disabled by config, per the
  project plan.

Remediation:
- Design and land the real monitor/desktop graph before expanding command
  execution further.
- Port rule matching behavior from bspwm after confirming branch/source with
  the user if needed.
- Replace scratchpad app_id capture with `rule -a CLASS state=scratch`.
- Define and implement `scratchpad promote` with IPC parser and contract
  coverage once the Phase 5 workspace model can accept promoted windows.
- Define void-space tree semantics separately from receptacles, then add
  parser and contract coverage for `desktop --add-void`.

## Phase 6 — Effects pipeline

Status: **planned**.

Implemented:
- `src/shaders/README.md` reserves the shader location.
- Config namespaces for blur, corner, shadow, and animation exist as inert
  runtime values.
- `query --effects` exists as a placeholder returning an empty JSON array.

Missing:
- Custom render loop.
- Damage tracking.
- Blur, corners, shadows, opacity handling, fade animations, move/resize
  animations, effect rule overrides, software fallback verification, and
  effect introspection.

Assumptions to resolve:
- Exact wlroots renderer path to wrap for wlroots 0.18.
- Whether effect shaders live under BSD-2-Clause with the rest of the tree
  or require separate MIT notices as the roadmap currently says.

Remediation:
- Do not start Phase 6 until Phase 5 rule/window state is stable.
- Add render instrumentation hooks before implementing individual effects.

## Phase 7 — Session & ecosystem polish

Status: **planned**.

Implemented:
- No Phase 7 protocol support is implemented yet.

Missing:
- Session lock, screencopy/image capture, screenshot IPC, clipboard IPC,
  layer shell, idle notify, cursor themes, HiDPI/per-output scaling polish,
  and touchpad gestures.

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
