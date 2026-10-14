> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/roadmap.md`. Claims below are preserved history.

# Roadmap (v2, scenefx-based rebuild)

Eight phases, numbered 0-7. This file is both the target roadmap and, as
of 2026-08-05, a status ledger for what is actually written, tested,
planned, and still unverified. `docs/phase-audit.md` remains the detailed
evidence ledger; this file is the shorter planning truth so the next work
is not sequenced against stale assumptions.

This supersedes the v1 roadmap. The difference from v1 isn't the feature
set — it's where features land:
multi-monitor, receptacles, void spaces, count-split, and scratchpad were
all real v1 deliverables, but several landed ad hoc, ahead of their
"official" phase, because the phase boundaries didn't anticipate them.
This version puts each of them in the earliest phase that actually needs
them, so nothing has to jump the queue again. Effects (blur and rounded
corners) are a **Phase 1** deliverable, not Phase 6 — scenefx
makes them close to free, so there's no reason to defer them.

See `SCOPE.md` for the three-tier in/later/never list, `docs/audit.md` for
what transplants from the real v1 tree vs. gets rewritten vs. dropped, and
`docs/architecture.md` for the scene-graph and module design each phase
builds toward. `docs/ipc.md` is frozen before Phase 3 writes any socket
code; Phase 3 implements it, not the other way around. The dated
`docs/release-readiness-v0.1.0.md` audit records the remaining packaging,
factory-default, validation, documentation, and release-management work.

Every phase has an exit test. Historically the code moved ahead of a few
formal gates; that reality is now documented rather than hidden. Status
terms:

- `complete`: implemented and backed by the required automated/manual
  evidence, with any residual risk named.
- `implemented, unverified`: source exists, but required real-client,
  hardware, visual, or end-to-end evidence is missing.
- `partial`: important code exists, but named deliverables are missing.
- `planned`: PRD/scope/roadmap only; no implementation.
- `not started`: no meaningful implementation or verification.

## Current truth snapshot (2026-08-05)

- Phase 0: `implemented, unverified`. Docs exist, but some older summary
  files still drift; this roadmap has been updated to reflect current
  scope.
- Phase 1: `complete`. SceneFX/wlroots compositor skeleton, effects,
  layer shell, and screencopy-backed visual evidence exist. Real NVIDIA
  validation is deliberately moved to Phase 7.
- Phase 2: `complete`. BSP tree operations, receptacles, void spaces,
  count-split, monocle, focus history, scene sync, and geometry visual
  smoke are implemented/tested. User-facing rotate IPC remains a
  deliberate spec decision, not currently exposed.
- Phase 3: `complete`. IPC parser/dispatch/query/subscribe/selector
  surface and `shalec` are implemented and contract-tested.
- Phase 4a/4b/4c: `complete` with caveats. Lua config/reload,
  profiles/monitor identity/autostart, and idle policy exist and have
  smoke/unit coverage. Physical monitor port-change and some real-input
  idle paths need real hardware/manual evidence.
- Phase 4d: `planned`. Hybrid workspace groups/dynamic monitor collapse
  policy is now Core scope, but no code exists yet.
- Overview v1: `implemented, manual visual validation pending`. The focused
  monitor now renders retained previews for eligible windows across its
  desktop ring, with modal keyboard/pointer selection, IPC and Lua-configurable
  behavior, source-to-target animation, natural and packed layouts, a distinct
  switch filmstrip, and coalesced live refresh. Jump/desktop labels remain.
- Phase 5: `implemented, unverified`. Multi-monitor, rules, scratchpad,
  Xwayland, scoped config, and most command surfaces exist and are
  contract-tested. `wlr-output-management` and presel overlay rendering
  are wired but unexercised; real reconnect/port-change behavior still
  needs hardware validation and will be reshaped by Phase 4d.
- Phase 6: `partial`. Session-lock, screencopy, image-capture,
  decoration, data-control, cursor themes, and integer scale support are
  wired. Real `swaylock`/OBS/portal validation is not done, and
  `shalec screenshot`/`shalec clipboard` wrappers are not implemented.
- Phase 7: `not started`. Packaging, install/session units, man pages,
  migration guide, and NVIDIA release gate remain.

## Phase 0 — Documents before code

**Current status:** `implemented, unverified`.

Written:
- `SCOPE.md`, `docs/ipc.md`, `docs/architecture.md`, `docs/audit.md`,
  `docs/testing.md`, `docs/phase-audit.md`, PRDs, and execution-plan docs
  exist.
- wlroots/scenefx Meson wraps and project build metadata exist.

Tested / verified:
- Current build has a registered `shale:` test list of 28 tests:
  parser, selector, tree, animation, bindings, child, Lua config,
  contract suites, visual/screencopy smokes, Xwayland, and related smoke
  tests.

Not done / caveats:
- Older status docs have repeatedly drifted from implementation reality.
  Treat `docs/phase-audit.md` plus this roadmap as the current planning
  truth and update both when a gate changes.
- Phase 0 is not promoted to `complete` because the "docs before code"
  ideal is historically false for this tree; the docs now reconcile
  reality rather than preceding all implementation.

**Goal:** every planning document is real and complete before anything
compiles.

Deliverables:
- `SCOPE.md`, `docs/ipc.md`, `docs/architecture.md`, `docs/audit.md` exist
  and are filled in (this pass).
- `docs/audit.md` tags the implementation tree as it existed at the
  Phase 0 reset. Later Stage 4a work removed `shale-hkd` entirely; any
  historical `shale-hkd` audit rows are no longer current implementation
  inventory.
- `wlroots` and `scenefx` pinned as meson subprojects.
- Old `docs/phase-audit.md` and `docs/phase5-design.md` moved to
  `docs/archive/` (real historical record, not deleted — see
  `docs/audit.md`).

Exit test: someone who has never touched shale can read `docs/ipc.md` and
list every command `shalec` will accept. `SCOPE.md` has no vague
"maybe"/"eventually" entries — every deferred item names the phase or
condition that unlocks it.

## Phase 1 — Walking skeleton, with effects

**Current status:** `complete`.

Written:
- Runtime uses wlroots 0.20 and SceneFX 0.5 through `fx_renderer_create()`.
- Output frame handling goes through scene output commit/frame-done paths.
- xdg-shell toplevels, layer-shell, session-lock manager setup, protocol
  globals, opacity/corner/blur effect plumbing, and `query --effects`
  are implemented.
- `wlr-screencopy-v1` is available and used by test clients for visual
  evidence.

Tested / verified:
- `shale:effects_gles_smoke` verifies the GLES/SceneFX smoke path.
- `shale:effects_visual_screencopy_smoke` captures a nonblank, varied
  rendered frame through real `wlr-screencopy-v1`.
- `test/phase1_three_windows_rss.sh` measured roughly 85 MB RSS with
  three mapped windows, under the 200 MB guardrail.
- A real Intel Iris Xe DRM session was manually smoked; NVIDIA hardware
  is deferred to Phase 7.

Not done / caveats:
- Real-hardware blur screenshot via `grim` remains blocked on a wlroots/
  output-global issue in this environment; headless screencopy is the
  accepted automated visual evidence.
- Xephyr visual smoke skips here because the host X server lacks DRI3.
- NVIDIA proprietary-driver validation is not dropped, but it is a Phase
  7 release gate, not a Phase 1 blocker.

**Goal:** a `tinywl`-shaped compositor that opens one window on one
monitor, rendered through scenefx with blur/corners live from the
first frame. No BSP tree, no IPC, no hotkeys beyond quit.

Deliverables:
- `main.c` plus the output/surface/input/seat modules, wlroots
  session/output/input wiring (`KEEP` per `docs/audit.md` — this is
  boilerplate that already works). Older drafts named a top-level
  `server.c`; the current tree does not have that module.
- `wlr_scene` replaced by `fx_scene` (scenefx) at every scene-tree
  creation site.
- `xdg-shell` surface support; a new surface gets an `fx_scene_buffer`
  under a floating tree.
- Hardcoded `corner.radius=8`, `blur.enabled=true`
  on every buffer (config-driven defaults land properly in Phase 3; Phase
  1 just proves the pipeline).
- Runs nested inside an existing compositor and from a TTY via
  `WLR_BACKENDS=drm`.
- Runs on the NVIDIA proprietary driver, not just Mesa — see "NVIDIA
  validation" below for why this is now a Phase 7 pre-release gate rather
  than a per-phase checkbox.

Exit test:
- Nested: open a terminal, it renders with rounded corners.
- Open a second window over the first; rounded corners remain clean over
  the first.
- Set the first window's opacity below 1.0 (client-side, e.g. terminal
  transparency); the blur behind it is visible.
- Compositor stays under 200 MB RSS with three windows open (compare
  against the v1 memory baseline in `docs/archive/phase-audit-v1.md`,
  which recorded ~91 MB RSS under GLES2/Mesa with far more running — this
  is a regression guard, not a new target).

Depends on: Phase 0 (wlroots + scenefx versions pinned in `meson.build`).

## Phase 2 — BSP tree & scene translator

**Current status:** `complete`.

Written:
- BSP node structure, insertion, preselection, receptacles, void spaces,
  count-split, flip/circulate/balance/equalize/rotate internals,
  monocle policy, per-desktop focus history, borders, and relayout
  scene-sync exist.
- The roadmap originally named a separate `tree_scene.c`; the real tree
  keeps scene sync in `src/tree.c` and `src/surface.c`.

Tested / verified:
- `shale:tree` covers tree algorithms.
- `shale:contract` and related contract fragments exercise node/desktop
  operations over IPC.
- `shale:phase2_geometry_visual_smoke` verifies spiral geometry, tree
  mutation geometry, and one real screencopy capture.
- RSS/open-close churn evidence exists in the audit trail.

Not done / caveats:
- `shale_rotate_tree()` exists and is unit-tested, but no user-facing
  `node --rotate` IPC verb or default binding exists. That is now a
  spec/product decision, not hidden missing code.
- Flicker-on-transform and monocle topmost visual behavior still need
  real interactive/visual confidence beyond headless geometry.
- Fullscreen geometry is not proven correct, especially when entered from
  a floating window. The required behavior is closer to monocle's
  full-surface policy but stronger: occupy the full output, ignore usable-
  area reservations when appropriate for shell/fullscreen clients, suppress
  border/gap/corner, and render square corner-to-corner.

**Goal:** windows tile. All bspwm tree ops work, plus the extended
primitives that were ad hoc in v1: receptacles, void spaces, count-split,
full monocle policy. Effects stay on throughout.

Deliverables:
- `tree.c`: node struct (`first_child`/`second_child`/parent/split
  type/split ratio/client/presel), ported largely verbatim from the real
  v1 tree per `docs/audit.md` — the algorithm was already correct.
- Insertion modes: focused-leaf automatic insertion (longest axis) and
  preselection.
- Tree ops: rotate, flip/mirror, circulate, balance, equalize.
- **Receptacles** (`node -i`) and **void spaces** (`desktop --add-void`)
  as first-class Phase 2 deliverables, not later additions.
- **`node --split DIR COUNT`** count-split with queued void-leaf
  consumption order.
- **Monocle full-surface policy**: config-driven suppression of
  border/gap/corner for monocle, plus a documented reorder action for the
  visible monocle stack independent of tree shape.
- Per-desktop focus history.
- Scene sync: after every mutation, walk the tree and set scene node
  positions/sizes against the SceneFX scene. This lives in `src/tree.c`
  and `src/surface.c`, not a separate `tree_scene.c`.
- Border rendering as scene-tree nodes; effect state (corner/blur)
  stays attached per-window via scenefx setters through every insert/
  remove/resize.
- Hardcoded keybinds for now (compositor-owned; real IPC-driven binding
  is Phase 4).

Exit test:
- Open three windows: spiral-BSP tiling with visible gaps, borders,
  corners, and blur all present.
- Focus moves west/east/north/south via hardcoded keys.
- Kill the middle window: tree rebalances, no gap left.
- Insert a receptacle, then map a client into it; open a void space,
  confirm it stays empty across further window opens.
- `node --split east 2` then split one of the resulting slots again:
  nested geometry matches the requested layout exactly.
- Rotate a subtree: layout updates in one frame, no flicker.
- Entering monocle keeps the focused window on top; the reorder action
  changes which window is visible without changing tree shape.
- 100 open/close cycles: RSS growth under 10 MB.
- Automated: unit coverage for every tree op above, matching the real
  depth of the v1 `test_tree.c` suite (traversal, rotate/flip, equalize/
  balance, circulate, insertion modes, live-retile presel, detach/
  reattach, monocle geometry) — that suite transplants close to verbatim.

Depends on: Phase 1.

## Phase 3 — IPC & shalec, to the spec

**Current status:** `complete`.

Written:
- IPC server framing, parser, selector resolution, dispatch, query JSON,
  state save/load, subscription events, and `shalec` exist.
- Monitor identity selector form resolves connected EDID/fallback
  identities.
- `workspace` is currently only an alias for `desktop`; Phase 4d must
  decide whether it becomes a real group subject.

Tested / verified:
- `shale:parser`, `shale:selector`, `shale:contract`,
  `shale:contract_multimonitor`, `shale:contract_three_monitor`,
  `shale:contract_restart_cleanup`, `shale:contract_floating_close`, and
  `shale:contract_xwayland` cover the main IPC surface.
- Framing, malformed requests, client-kill behavior, monitor hotplug
  events, Waybar-style subscribe output, query schemas, and identity
  selector behavior are covered by contract/unit tests.

Not done / caveats:
- Pointer action paths are build/source verified but lack a synthetic
  input harness for full contract testing.
- New workspace-group semantics are not implemented here; the existing
  IPC surface remains per-monitor desktop-ring oriented.

**Goal:** the project becomes itself — everything moves behind the socket
specified in `docs/ipc.md`. The spec was frozen in Phase 0; this phase
implements it, not the other way around.

Deliverables:
- `ipc/server.c`: framing exactly as `docs/ipc.md` §2.
- `ipc/parse.c` + selector resolution: the **full** flag surface already
  documented in `docs/ipc.md` §5 — `node`, `desktop`, `monitor`, `query`,
  `config` (including `-m`/`-d` scoping), `rule`, `wm`, `scratchpad`,
  `subscribe` — not a reduced skeleton. Most of this parser transplants
  from the real v1 `ipc_parse.c`/`ipc_selector.c` per `docs/audit.md`.
- The `<MAKE>:<MODEL>:<SERIAL>` monitor identity **selector form**
  (`docs/ipc.md` §11) resolves against a monitor's live `wlr_output`
  identity, for any currently-connected monitor. This is pure
  parser/selector-resolution work (`src/ipc/selector.c`) and belongs here,
  not in Stage 4b or Phase 5, both of which used to also claim it — see
  those sections for what's actually still theirs: the **pending-profile
  store** (a not-yet-connected identity's declared profile, held and
  applied on connect) is Stage 4b's, since Lua's `monitor()` declaration is
  what populates it; per-output monitor creation/hot-plug-migration and the
  rest of `wlr-output-management` are Phase 5's.
- `ipc/dispatch.c`: routes to handlers against the Phase 2 tree; unknown
  subjects/flags return status `1`.
- `ipc/query.c`: `-T`/`-N`/`-D`/`-M`/`-H`/`-S`/`--effects`, JSON shapes
  from `docs/ipc.md` §6. `--effects` reports scenefx-backed state, not
  shale's own pass counters (the real architectural change vs. v1).
- `ipc/subscribe.c`: event fan-out, terse and `--json` modes, catalogue
  from `docs/ipc.md` §6.
- `shalec.c`: client, ~250-300 lines, mirrors `bspc` invocations.
- Historical Phase 3 config path: `shalerc` as a shell script running
  `shalec` calls, no parser. This was superseded in Phase 4a by native
  Lua `init.lua`; the IPC/`shalec` surface remains available.
- CI script that parses `docs/ipc.md`'s subject/verb tables and fails the
  build if the parser doesn't cover every declared row.

Exit test:
- `shalec query -T -d focused` returns JSON matching the `docs/ipc.md` §6
  schema.
- Every subject/verb pair in `docs/ipc.md` executes without an "unknown
  subject/flag" error.
- `shalec subscribe node_focus` streams events as windows are focused;
  `--json` mode carries the same information structured.
- Killing a `shalec` client mid-request doesn't crash `shale`.
- Malformed frames (short length, oversize length, non-UTF-8) terminate
  the connection cleanly per `docs/ipc.md` §2, not a crash.
- A ~40-line waybar module driven by `shalec subscribe` updates on focus
  change.
- The CI verb-coverage gate is green: every `docs/ipc.md` row has a
  handler.

Depends on: Phase 2, `docs/ipc.md` (frozen in Phase 0).

## Phase 4 — Lua config core & daily-drive policy

**Current status:** Stage 4a/4b/4c `complete`; Stage 4d `planned`.

Written:
- `src/config_lua.c` links LuaJIT, loads `init.lua`, registers Lua APIs,
  stages config atomically, and reloads on `SIGUSR1`.
- Lua-owned provenance exists for bindings, rules, config, profiles, and
  monitor profile state.
- Runtime animation profile store, EDID-keyed monitor profile store,
  `monitor()`/`config_for()` identity handling, `shale.monitors()`,
  `autostart{}`, and `idle{}` exist.
- `shale-hkd` and sxhkdrc support have been removed from the build.

Tested / verified:
- `shale:lua_config` unit coverage.
- `shale:lua_config_smoke` covers startup config, `SIGUSR1` reload,
  Lua-owned clearing, direct-`shalec` preservation, and reload-error
  event behavior over the real IPC socket.
- `shale:lua_config_stage4b_smoke` covers profiles, monitor identity
  config, and autostart run-once behavior.
- `shale:lua_config_stage4c_smoke` covers idle dim/action sequencing.
- `shale:animation` and `shale:animation_profile_smoke` cover profile
  store behavior.

Not done / caveats:
- `bind(combo, function)` is not supported; string-command binds are the
  implemented v1 surface.
- There is no Meson install rule for `/etc/xdg/shale/init.lua`; the
  compiled-in fallback is what actually backs "no config" today.
- Physical monitor unplug/replug on a different port is structurally
  supported through identity stores but still needs real EDID hardware
  validation.
- Idle return-to-active from real input has manual evidence only; the
  headless harness lacks synthetic input.
- Stage 4d workspace groups are not written at all yet. No Lua API,
  IPC/query surface, parking/collapse model, or reconnect policy exists
  for hybrid virtual/split workspace groups.

**Goal:** startup configuration moves into a compositor-linked LuaJIT
runtime. `init.lua` becomes the primary declarative config surface for
binds, rules, scoped config, profiles, monitor profiles, autostart, and
idle policy. `shalec` remains the live/runtime IPC control surface, but
`shale-hkd` and sxhkdrc support are removed rather than carried as a
parallel config path.

Phase 4 is split into independently shippable stages so the highest-risk
runtime and reload semantics land before monitor-profile and idle-policy
subsystems build on top of them.

### Stage 4a — Lua VM core

Deliverables:
- LuaJIT linked into the compositor. Linked via plain `dependency('luajit')`
  (pkg-config), not a Meson wrap/subproject — no maintained meson-wrapped
  LuaJIT exists upstream (LuaJIT's own build is a hand-rolled Makefile),
  and the dev/CI environment already ships a system `luajit.pc`.
- `~/.config/shale/init.lua` loading, respecting `$XDG_CONFIG_HOME`, with
  fallback to an installed default `/etc/xdg/shale/init.lua`.
- Ordinary Lua `require()` works for modules in the shale config
  directory; the full Lua/LuaJIT standard library is available.
- Lua API for the core existing stores: `bind()`, `rule()`, `config()` /
  `config{}`, and `config_for()`.
- Lua-owned provenance on config entries, bindings, and rules, so reloads
  clear only state created by the previous Lua run while preserving direct
  `shalec` changes.
- Atomic `SIGUSR1` reload: evaluate a complete candidate config into a
  staging structure, then full-replace Lua-owned state only after the
  script succeeds.
- `config_reload_error` IPC event plus stderr logging when parse/runtime
  errors reject a candidate config.
- Crash isolation around Lua evaluation through protected calls; a broken
  config never crashes or partially mutates the compositor.
- `shale-hkd`, sxhkdrc parsing, and shale-hkd-specific tests/build targets
  removed from the tree.

Exit test:
- With no user config, the installed default `init.lua` produces a usable
  session: terminal, close/kill, focus movement, desktop switching, and the
  existing binding timing config all work.
- A custom `init.lua` using `bind()`, `rule()`, `config()`, and
  `config_for()` applies on startup and is visible through `shalec
  wm --binds`, `rule -l`, and `config`.
- Sending `SIGUSR1` applies a changed config without a restart and removes
  Lua-owned entries that disappeared from the file.
- Live state created through direct `shalec` survives a Lua reload.
- A syntactically broken or throwing `init.lua` is rejected atomically:
  previous-good state remains visible, `config_reload_error` is emitted,
  and the compositor keeps running.
- The tree no longer builds or tests `shale-hkd`.

### Stage 4b — Profiles, monitors, and autostart

Deliverables:
- Runtime named profile store seeded from built-in animation/effect
  defaults; `profile(kind, opts)` can override a built-in by name or add a
  new profile.
- `animation.profile` and rule-based profile selection resolve against the
  runtime profile table.
- **Pending monitor profile store**: `monitor(identity, opts)`/
  `config_for()` declarations targeting an identity selector (Phase 3's
  `<MAKE>:<MODEL>:<SERIAL>` form, already resolves against connected
  monitors) for a monitor that ISN'T yet connected are held and applied,
  in order, the moment a matching EDID identity connects — independent of
  which connector it uses. This is the piece Phase 3's selector work
  deliberately left undone.
- `monitor(identity, opts)` and `shale.monitors()` Lua API.
- `autostart{}` runs configured commands once at session startup and never
  reruns on `SIGUSR1` reload.

Exit test:
- A Lua-defined animation profile changes window animation/effect behavior
  and survives reload as Lua-owned state.
- `shale.monitors()` returns the connected monitor identities during
  config evaluation.
- A monitor profile declared by EDID identity applies position, mode,
  desktop ring, and scoped config when the monitor is connected.
- Unplug/replug on a different port preserves the identity-derived logical
  profile.
- `autostart{}` commands run once at initial startup and do not run again
  on reload.

### Stage 4c — Idle policy

Deliverables:
- `idle{}` Lua API for ordered timeout/action entries.
- Shale consumes `ext-idle-notify-v1` directly for idle timers, pulling
  this protocol forward from the old Phase 6 ecosystem-polish bucket.
- `"dim"` is an internal scene-wide overlay.
- `"lock"`, `"suspend"`, and arbitrary string actions spawn through the
  same shared command helper used by scratchpad/autostart.
- `idle_state` IPC event emitted on entering dim/lock/suspend and returning
  active.

Exit test:
- Idle timeout enters dim with the internal overlay and emits `idle_state`.
- A later timeout runs the configured lock command.
- A later timeout runs the configured suspend command.
- Input at any stage returns to active, clears dim state, and emits
  `idle_state`.

Phase 4 exit test:
- Stages 4a, 4b, and 4c pass.
- Stage 4d workspace-group tests pass once Stage 4d is implemented.
- A full workday daily-drive session runs from Lua config without a
  compositor restart.

Depends on: Phase 3.

### Stage 4d — Workspace groups and dynamic monitor policy

Current status: `implemented, unverified on real hardware`. `src/workspace_group.c`
plus a new `group` IPC subject (`docs/ipc.md` §13) and Lua `role()`/`group()`
API exist and are contract- and unit-tested against the headless harness.
Identity-based reconnect restore is implemented (`shale_workspace_role_restore`,
wired from `server_new_output()`) but not exercised by any test, headless or
real: `wlr_headless_add_output()` never reuses a connector name, so the
synthetic `unknown:unknown:HEADLESS-N` identity this harness produces can
never match across a disconnect/reconnect cycle. Real-EDID validation is
needed to close this gap. Restart-persistence asymmetry (Lua roles/groups
survive restart, IPC-declared ones don't) and the zero-live-monitor
degenerate case are implemented per the PRD but likewise untested.

Deliverables:
- Lua API and backing compositor model for monitor roles and workspace
  groups, per `prd-hybrid-workspace-groups.md`.
- Hybrid activation semantics: a group may target all monitors, one
  monitor, or an explicit subset. Activating a partial group changes only
  its member roles; re-activating a broader group restores its linked
  members.
- Missing-monitor policy for every role/member: `park`, `collapse`, or
  `move_to_fallback`, with no implicit window loss and no unreachable
  workspace state.
- Identity-based reconnect restore: parked/collapsed workspaces return to
  the physical monitor role identified by EDID identity, not connector.
- Query/event surface for group state so bars, overview, and recovery
  tools can report available, parked, collapsed, and missing members.
- `docs/ipc.md` updated to decide whether `workspace` becomes a real
  group subject or remains a `desktop` alias with group control elsewhere.

Exit test:
- With two monitor roles (`laptop`, `remote`), configure:
  `workspace 1 = laptop:1 + remote:1`, `workspace 2 = laptop:2`,
  `workspace 3 = remote:3`.
- Activate `1`, then `3`, then `1`: the remote monitor returns to
  `remote:1` and the laptop remains on `laptop:1`.
- Disconnect `remote`: windows from `remote:1`/`remote:3` remain visible
  through query/recovery surfaces and follow the configured missing-role
  policy.
- Reconnect `remote` on a different connector: identity restore returns
  the parked/collapsed members to the remote role.

Depends on: Stage 4b monitor identity/profile store. Overview depends on
this stage for all-monitor semantics.

## Phase 5 — Multi-monitor, rules, scratchpad, Xwayland

**Current status:** `implemented, unverified`.

Written:
- Real per-output monitor objects and desktop rings exist.
- Monitor focus, desktop focus/move/swap/reorder/reset/add/remove,
  cross-monitor node moves, scoped config, rule placement/effects,
  scratchpad, Xwayland, and preselection overlay code exist.
- Hotplug disconnect migrates desktops/windows to a surviving monitor.
- Pending monitor profiles from Stage 4b now provide identity-keyed
  logical monitor config on connect.

Tested / verified:
- `shale:contract_multimonitor` and `shale:contract_three_monitor`
  exercise multiple headless outputs.
- `shale:contract`, `shale:contract_floating_close`,
  `shale:contract_xwayland`, and rule/scratchpad/monitor/desktop
  fragments cover most command surfaces.
- Xwayland maps/tiles/floats/closes under contract coverage.
- Rule options are contract-tested with representative app IDs/options.
- Scratchpad invariants are contract-tested through IPC.

Not done / caveats:
- `wlr-output-management` implementation exists, but no real
  `kanshi`/`wlr-randr` client has been run against it and no contract
  client exists.
- Presel overlay rendering exists but is not visually captured; only
  geometry-level presel behavior is tested.
- Real hardware disconnect/reconnect and physical port-change restore
  still need validation.
- The old "reconnect re-binds prior monitor state" wording is superseded
  by Stage 4b identity profiles and Stage 4d workspace policies. Raw
  per-monitor-ring migration alone is not enough for the desired hybrid
  workspace UX.
- Keybind-triggered scratchpad behavior is source-reviewed but not
  driven by a real keypress harness.
- Real-client rule coverage for daily-driver apps is not audited. Electron
  loading/splash/transient windows such as Vesktop may tile into the BSP
  tree because Wayland clients are ordinary xdg-shell/Xwayland toplevels
  unless Shale rules explicitly match their app id/class/title/role and
  set `state=floating`, `center`, `follow`, or scratchpad behavior.
- Floating-to-fullscreen state transitions are broken/unverified: borders
  can remain visible, corners can stay rounded, and the fullscreen box can
  behave like a broken monocle that respects reserved usable area rather
  than taking the full output like quickshell-style full-surface clients
  require.

**Goal:** feature parity with bspwm proper, including the scratchpad fork,
shipped together rather than staged — v1 proved these all depend on each
other in practice (rule routing needs the monitor/desktop graph; the
scratchpad needs rule-driven capture).

Deliverables:
- Real per-output monitor creation: every connected output gets its own
  `shale_monitor` with independent desktop ring, inserted in rectangle
  order (top-to-bottom, left-to-right).
- Hot-plug: disconnect migrates the active desktop tree and floating
  windows to a surviving monitor. Reconnect behavior is now split across
  Stage 4b identity profiles and Stage 4d workspace-group policy; Phase 5
  alone does not promise the final hybrid workspace restore model.
- **Monitor identity & profiles** (`docs/ipc.md` §11,
  `docs/architecture.md`): the EDID identity itself, the selector form,
  `query -M`'s identity object, and `monitor_connect`/`monitor_disconnect`
  are Phase 3's (already implemented — see that section); the
  pending-profile store that makes a declared-but-not-yet-connected
  profile apply automatically on connect is Stage 4b's. What's left for
  Phase 5 specifically: real per-output monitor creation/hot-plug so there
  are multiple independent monitors for identity/profiles to mean anything
  across (see the bullet above), and a monitor profile assigning a stable
  logical name external tools (wallpaper spawners, status bars) can
  target — that's `monitor -n` against an identity selector. Stage 4b now
  provides the Lua `monitor()` declaration path for connected identities;
  physical port-move and missing-monitor restore still need real-hardware
  evidence.
- `wlr-output-management` (kanshi, wlr-randr).
- Full `desktop`/`monitor` command surface: focus, swap, move, reorder,
  rename, remove, reset, add-void — all real tree/graph operations, not
  placeholders.
- Scoped config (`config -m`, `config -d`), lookup order desktop → monitor
  → global.
- Rule engine, full option set: `desktop=`, `monitor=`, `state=`,
  `layer=`, `follow=`, `sticky=`/`hidden=`/etc. flags, `border=`,
  `center=`, plus effect overrides (`opacity=`, `corner=`, `blur=`)
  applied through scenefx setters at map time and live on rule change.
- Daily-driver rule audit: collect app ids/classes/titles for the real
  apps used during migration, especially Electron startup/loading dialogs,
  launchers, file pickers, and transient utility windows, then ship example
  Lua `rule()` entries so they float/center/follow like the current X11
  setup instead of entering the BSP tree by default.
- Scratchpad: separate-list architecture, the three invariants (always
  on top while visible, at most one visible, hide-on-blur-no-debounce),
  `promote`. `state=scratch` is the declarative capture mechanism from
  day one — no interim hardcoded `app_id` marker.
- Xwayland: wrapped via a thin toplevel-abstraction layer so tree/rule/
  IPC code is shared with xdg-shell; on by default with a config toggle,
  per `SCOPE.md` (already implemented and contract-tested in v1 — not
  deferred here just because a generic template plan assumed a
  from-scratch start).
- Preselection UI: `presel_feedback_color`-filled overlay tracking presel
  direction/ratio, with live-retile as the default mode.

Exit test:
- Triple-monitor setup (whatever multi-monitor hardware/headless-output
  configuration is available at Phase 5 time): independent desktops per
  output. The NVIDIA-specific pass of this same check is deferred to and
  consolidated in Phase 7's pre-release gate (see "NVIDIA validation" —
  re-scoped 2026-07-27), not required to close Phase 5 itself.
- Disconnect-side migration: desktops/windows remain reachable on a
  surviving monitor. Identity/profile reconnect and hybrid workspace
  restoration are Stage 4b/4d exit criteria, not raw Phase 5 guarantees.
- A kanshi profile applies through `wlr-output-management`.
- A monitor profile declared in `init.lua` by identity selector (position,
  mode, desktop ring, scoped config) applies correctly when that monitor
  is plugged into a *different* port than it was configured against, and
  `query -M`'s `name` stays stable across the move.
- `rule -a Firefox desktop=^2 corner=0` both places Firefox on desktop 2
  and disables its corners.
- A scratchpad terminal toggles in/out via keybind and obeys all three
  invariants under manual test.
- A real Xwayland client (e.g. an X11-only app) maps, tiles, floats, and
  closes correctly.
- Vesktop/Electron startup/loading windows and other real daily-driver
  transient dialogs follow the intended floating/centered rule behavior.
- A floating window switched to fullscreen loses border/gap/corner, fills
  the intended full output area corner-to-corner, and restores cleanly when
  leaving fullscreen.

Depends on: Phase 4.

## Phase 6 — Session protocols & ecosystem polish

**Current status:** `partial`.

Written:
- `ext-session-lock-v1` manager and lock-surface handling exist.
- `wlr-screencopy-v1`, `ext-image-copy-capture-v1`, output capture
  sources, linux-dmabuf, data-control, xdg-decoration, cursor themes,
  xdg-output, xdg-activation, cursor-shape, idle-notify, and integer
  output scale support are wired.
- `wlr-screencopy-v1` is exercised by Shale's visual smoke clients.
- Parser validation rejects fractional output scale as out of current
  scope.

Tested / verified:
- `shale:effects_visual_screencopy_smoke` and
  `shale:phase2_geometry_visual_smoke` prove real screencopy frames are
  obtainable through the compositor protocol.
- Integer `monitor --scale` behavior is contract-tested.
- Idle policy exists from Stage 4c and restacks below session lock in
  source.

Not done / caveats:
- No real `swaylock`/`hyprlock` session-lock client has been tested.
- No real OBS/PipeWire/portal screen-share path has been tested.
- `ext-image-copy-capture-v1` has an automated foreign-toplevel SHM smoke.
  Window sources render from a dedicated per-toplevel scene, are reused across
  sessions, and capture globals are filtered from security-context clients.
  DMA-BUF and real portal/PipeWire clients remain manual validation items.
- `xdg-decoration-v1` is wired but untested with a real decoration client.
- `shalec screenshot` and `shalec clipboard` commands do not exist.
- Portal/OBS polish is now tracked in `prd-portal-obs-polish.md`; wrappers
  are tracked in `prd-screenshot-clipboard-wrappers.md`.

**Goal:** everything the daily driver needs from the wider Wayland
ecosystem, now that layer ordering and the effects model are stable.

Deliverables:
- `ext-session-lock-v1` (swaylock/hyprlock).
- `wlr-screencopy-v1` + `ext-image-copy-capture-v1` (OBS, grim/slurp).
- `xdg-decoration-v1` (SSD/CSD negotiation).
- `xdg-desktop-portal-wlr` works out of the box; Portal/OBS integration
  follows `prd-portal-obs-polish.md` rather than being inferred from
  screencopy protocol coverage alone.
- Cursor themes, per-output scaling (integer only — fractional is
  `SCOPE.md` later-stage).
- Built-in `shalec screenshot`/`shalec clipboard` IPC commands
  (`SCOPE.md` later-stage item promoted here once the underlying
  protocols are proven; detailed in
  `prd-screenshot-clipboard-wrappers.md`).

Exit test:
- swaylock locks and unlocks correctly.
- OBS captures a specific window via screencopy.
- Shale's Phase 4 Lua idle policy coexists with session lock and
  screencopy clients after the ecosystem protocols are enabled.
- Screenshare through `xdg-desktop-portal-wlr` works in a real
  video-call client.

Depends on: Phase 5.

## Phase 7 — Packaging & 0.1 release

**Current status:** `not started`.

Written:
- Nix flake/dev shell support exists and is useful for development, but
  that is not the full release packaging story.

Tested / verified:
- No clean install from a distro package has been verified.
- No fresh VM `greetd` session install has been verified.

Not done:
- Arch/BasaltOS `PKGBUILD`, Debian packaging, systemd/dinit units,
  `greetd` session file, sample installed `/etc/xdg/shale` config, man
  pages, migration guide, and release tag.
- NVIDIA proprietary-driver/triple-monitor release gate.

**Goal:** ship it. First-class citizen on BasaltOS, opt-in everywhere
else.

Deliverables:
- Arch `PKGBUILD` (BasaltOS repo), Nix flake, Debian packaging
  (nice-to-have).
- systemd and dinit user service units.
- `greetd` session file, sample `/etc/xdg/shale/` configs.
- Man pages: `shale(1)`, `shalec(1)`, `shale-init.lua(5)`,
  `shale-ipc(7)` (renders `docs/ipc.md`).
- Migration guide from bspwm (subject/verb table, deltas called out).
- **NVIDIA validation** (re-scoped here from a per-phase checkpoint, see
  "NVIDIA validation, as a Phase 7 pre-release gate" below): Phase 1's
  three effect checks and Phase 5's triple-monitor exit test both pass on
  the real NVIDIA triple-monitor rig from a TTY.
- Tag `0.1.0`.

Exit test: a clean install on a fresh Arch VM via the `PKGBUILD` alone
boots to a working shale session from a `greetd` session file. Someone who
has never touched shale can configure it using only the man pages. A
bspwm user can migrate their `bspwmrc` using only the migration guide.
The NVIDIA pre-release gate above passes on real hardware. `0.1.0` is not
tagged until all of these hold.

Depends on: Phase 6.

## NVIDIA validation, as a Phase 7 pre-release gate

**Re-scoped 2026-07-27** (`docs/execution-plan-2026-07-27.md` Step 3 /
`docs/phase-audit.md` Phase 1). This section previously made an NVIDIA
triple-monitor rig pass a *running checkpoint* required by Phase 1's exit
test and by every Phase 2–6 exit test individually. That rig has never
been available in this development environment — this is a single-
machine dev environment with Intel Iris Xe/eDP-1, not the NVIDIA
triple-monitor daily-drive rig the original v1 plan assumed. Nothing has
ever enforced the per-phase requirement; leaving it in the roadmap read as
though it were a live gate when in practice six phases would have stayed
permanently unclosable on hardware nobody running this plan has.

Decision: NVIDIA validation moves from a per-phase running checkpoint to
a **single pre-0.1.0-release gate in Phase 7**. Phases 1–6 are judged on
Mesa/Iris Xe (or headless GLES2 for automated evidence) and are not
`blocked` by the absence of NVIDIA hardware. Phase 7 does not close, and
`0.1.0` does not tag, until the three Phase 1 effect checks (rounded
corners, clean overlap, visible blur behind reduced opacity) and Phase
5's triple-monitor exit test both pass on real NVIDIA hardware from a
TTY. Phase 5's exit test line referencing "triple-monitor NVIDIA setup"
(above) is satisfied on whatever multi-monitor hardware is available
during Phase 5 itself; the NVIDIA-specific pass is deferred to and
consolidated in Phase 7, not dropped.

Why downgrade rather than mark Phases 1-6 `blocked`: `blocked` implies an
open item with a path to resolution that this project controls. Six
phases sitting `blocked` on hardware acquisition is not actionable
information for anyone working this plan day to day, and it would starve
every other exit criterion of attention behind a checkbox nobody here can
tick. A single named Phase 7 gate keeps the requirement real (0.1.0 does
not ship without it) without pretending it's being checked continuously
when it demonstrably has not been.

Residual guidance carried over from the original checkpoint:
- Track scenefx's NVIDIA-related issues (e.g. border/blur precision) and
  pin around them if needed, once the rig is available.
- If NVIDIA blur breaks, the fallback is per-output `blur.enabled=false`
  as a rule, not disabling the feature globally — supported from Phase 5
  once scoped config exists.

## Later-stage-of-0.1 items, sequenced

**Current status:** `planned`.

This is the consolidated planned-work ledger. Unless an item explicitly
says otherwise, it is not implemented and should not be treated as an
implicit Phase 6/7 deliverable.

Core planned work:
- **Workspace groups / dynamic monitor policy (Phase 4d):** not
  implemented. Captured in `prd-hybrid-workspace-groups.md`. This is the
  hybrid virtual/split workspace model: all-monitor groups, monitor-only
  groups, explicit monitor-role membership, and deterministic `park` /
  `collapse` / `move_to_fallback` behavior when a monitor role disappears.
- **Sticky windows (deliberately-cross-desktop windows):** not
  implemented. Requested 2026-08-09, explicitly as a real feature to build
  intentionally, distinct from the desktop-scoping *bug* fixed the same
  day (`docs/phase-audit.md`'s Phase 5 section, "Third pass" — floating/
  fullscreen windows were visible on every desktop by accident, now fixed
  to stay tied to the desktop they were opened on). A real sticky feature
  would need an explicit opt-in (a `NODE_FLAG_STICKY`-style flag, or
  `entry->desktop == NULL` meaning "shown on whichever desktop is
  focused on its monitor") rather than reusing the accidental behavior
  the bug fix just removed.
- **Connected-monitor overview:** core implementation completed 2026-09-11. The
  missing PRD was restored at `docs/prd-overview-mission-control.md`, the rendering
  questions were resolved in `docs/overview-spike.md`, and the pure sectioned
  grid/switch-filmstrip layout core is implemented and unit-tested in
  `src/overview_layout.c`. `src/overview.c` now supplies retained multi-buffer
  previews, all-desktop collection across connected monitors, modal keyboard
  and pointer input, selection actions, a global dimmed SceneFX UI overlay, `overview`
  IPC, `overview.*` config, and a default binding. Source-to-target open/close
  animation, a real transition state machine, natural layout with packed-grid
  fallback, a separate switch filmstrip, stable rebuild selection, and
  frame-coalesced preview refresh, radius-matched selection chrome, and an
  empty-desktop-aware workspace carousel are implemented. Remaining work is
  limited to jump/desktop text labels and physical-GPU visual/performance validation. Captured in
  `docs/prd-overview-mission-control.md` and admitted to Core by `SCOPE.md`.
- **Overview rendering spike:** complete at the source-analysis level in
  `docs/overview-spike.md`. SceneFX has no subtree-scale primitive; Shale will
  generalize its existing retained close-snapshot transform, which already
  scales every buffer and relative offset. Modifier release is available in
  the current input path, modal routing does not suppress frame callbacks, and
  fullscreen scene trees can be captured without changing fullscreen state.
  Multi-surface and visible-refresh visual smokes remain implementation gates.
- **Daily-driver rule audit:** planned in Phase 5. The rule engine exists,
  but Shale still needs real app-id/class/title evidence and example Lua
  rules for Electron splash/loading windows, launchers, file pickers,
  transient utility dialogs, and other windows that should float/center
  rather than enter the BSP tree.

Overview follow-on work:
- **Parked workspace-group overview:** not implemented. Connected-output rings
  are composed now; a later extension may place parked members, collapsed
  roles, and missing-role policy into the carousel.
- **Touchpad gestures for overview/workspaces:** not implemented. Captured
  in `prd-touchpad-gestures.md`; waits on overview v1 and workspace-group
  semantics. First target is four-finger overview toggle and three-finger
  section/workspace movement.
- **Scratchpad previews inside overview:** explicitly deferred by
  `docs/prd-overview-mission-control.md` P2-3.
- **Create/remove desktops from overview:** explicitly deferred by
  `docs/prd-overview-mission-control.md` P2-4.
- **Force-live hidden-desktop previews:** explicitly deferred by
  `docs/prd-overview-mission-control.md` P2-5. v1 uses last committed buffers
  for hidden-desktop windows and must not force clients to repaint.

Later-stage UX / compositor features:
- **Workspace-transition animations:** not proven as a complete UX feature.
  The general animation engine has landed for windows/layer-shell geometry,
  opacity, scale, offset, and close behavior, but a deliberate workspace-
  switch transition model remains later-stage unless separately promoted
  with tests and UX requirements.
- **Native cursor zoom:** not implemented. Captured in
  `prd-native-zoom.md`; waits on the overview/per-subtree scaling spike.
  Scope includes `cursor.zoom_factor`, an animated IPC toggle, cursor-follow
  behavior, and a no-cost fast path when zoom is disabled.
- **Non-BSP layouts:** not implemented. Captured in
  `prd-non-bsp-layouts.md`; waits on a cleaner layout/scene-sync boundary
  so master-stack/spiral-style engines do not fork `tree.c`.
- **Fractional per-output scaling:** not implemented. Integer scale is
  implemented and contract-tested; fractional values remain later-stage.
- **Richer JSON event payloads:** not implemented. The frozen v1 JSON
  shape exists; richer payloads remain later-stage.
- **Additional `bsp.overflow_policy` values:** not implemented and not
  currently planned for 0.1. The only implemented value is `float`; a
  second value such as deny/queue needs a concrete reported case where
  floating fallback is wrong.

Ecosystem and convenience work:
- **Portal/OBS polish:** not implemented as validation/polish work,
  although compositor capture protocols are already wired. Captured in
  `prd-portal-obs-polish.md`; requires real PipeWire,
  `xdg-desktop-portal-wlr`, OBS/browser/video-call testing, monitor-hotplug
  capture checks, lock interaction checks, and troubleshooting docs.
- **Screenshot/clipboard wrappers:** not implemented. Captured in
  `prd-screenshot-clipboard-wrappers.md`. Underlying screencopy/data-control
  protocols exist; `shalec screenshot` and `shalec clipboard` do not.
- **Real session-lock client validation:** not complete. `ext-session-lock`
  code exists, but a real `swaylock`/`hyprlock` path and lock/unlock QA are
  still required.
- **Real decoration-client validation:** not complete. `xdg-decoration-v1`
  is wired, but no real client has verified the SSD/CSD behavior.

Performance and reliability gates:
- **Perf baseline gate:** open in `docs/perf-plan-2026-07-29.md`. Shale
  still needs measured sway/swayfx/bspwm+picom baselines, a clean analyzed
  `perf record` capture, RSS/CPU/GPU comparisons, and a subjective
  daily-drive pass that no longer feels slow or memory-heavy.
- **`grim`/screenshot repro:** still open in the perf plan. Frame-scheduling
  fixes landed, but the screenshot failure reportedly still reproduces and
  needs fresh logs from a rebuilt running binary.
- **Blur visual verification:** open in the perf plan. The optimized blur
  heuristic and backdrop staleness fixes compile and test, but need a real
  visual pass for tiled, floating, monocle, and stale/black-backdrop cases.
- **`corner.sdf.enabled` cost isolation:** open in the perf plan. Needs an
  A/B run with the daily-drive workload.

Release, docs, and QA:
- **Packaging:** not started. Arch/BasaltOS `PKGBUILD`, Debian packaging,
  systemd/dinit units, `greetd` session file, installed default config,
  man pages, migration guide, and release tag remain Phase 7 work.
- **NVIDIA proprietary-driver triple-monitor release gate:** not done.
  Deferred to Phase 7 before `0.1.0`, not dropped.
- **Manual daily-drive soak:** incomplete. Lua reload paths are smoked, but
  no single real workday run has covered profiles, monitor identity,
  autostart, idle policy, reload, OBS/portal, and real app rules together.
- **Manual QA matrix upkeep:** ongoing. `docs/manual-qa.md` and
  `docs/testing.md` need new entries whenever Phase 4d, overview, Portal/
  OBS, performance, packaging, or real hardware gates are checked.

Removed / deliberately not planned:
- **`external_rules_command`:** removed by scope decision; Lua config rules
  replace this shell-out hook.
- **Plugin system, custom protocols, custom shaders, compositor widgets:**
  still `Never` per `SCOPE.md`.

Per `SCOPE.md`: these are real goals or explicit decisions, not forgotten
ideas. Items with PRDs should update their PRD, `SCOPE.md`, this roadmap,
and `docs/phase-audit.md` together when status changes.

Important sequencing decisions:
- Workspace groups (Phase 4d) precede showing parked/collapsed roles in the
  overview; connected per-monitor rings no longer depend on that extension.
- Overview v1 precedes touchpad gestures because gestures need a target
  interaction to drive.
- Overview's multi-surface/per-subtree scaling spike precedes native
  cursor zoom because both features need the same scene-scaling answer.
- Non-BSP layouts wait until the tree-to-scene boundary is explicit enough
  to avoid duplicating `tree.c` behavior.

Animations landed once the effect plumbing settled: a picom-parity
multi-track animation engine (opacity/scale/offset, arbitrary
cubic-bezier curves, deferred close, geometry tweening) plus
`animation.profile`/rule-based profile selection and minimal layer-shell
support — see `docs/ipc.md` §12.
