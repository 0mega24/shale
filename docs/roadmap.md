# Roadmap (v2, scenefx-based rebuild)

Eight phases, numbered 0-7. This supersedes the v1 roadmap. The
difference from v1 isn't the feature set — it's where features land:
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
code; Phase 3 implements it, not the other way around.

Every phase has an exit test. If the exit test fails, don't start the next
phase. Tag `phase-N-complete` at each real gate.

## Phase 0 — Documents before code

**Goal:** every planning document is real and complete before anything
compiles.

Deliverables:
- `SCOPE.md`, `docs/ipc.md`, `docs/architecture.md`, `docs/audit.md` exist
  and are filled in (this pass).
- `docs/audit.md` tags every file in the current `src/`, `shalec/`,
  `shale-hkd/`, `test/`, `docs/` tree — done in this pass.
- `wlroots` and `scenefx` pinned as meson subprojects.
- Old `docs/phase-audit.md` and `docs/phase5-design.md` moved to
  `docs/archive/` (real historical record, not deleted — see
  `docs/audit.md`).

Exit test: someone who has never touched shale can read `docs/ipc.md` and
list every command `shalec` will accept. `SCOPE.md` has no vague
"maybe"/"eventually" entries — every deferred item names the phase or
condition that unlocks it.

## Phase 1 — Walking skeleton, with effects

**Goal:** a `tinywl`-shaped compositor that opens one window on one
monitor, rendered through scenefx with blur/corners live from the
first frame. No BSP tree, no IPC, no hotkeys beyond quit.

Deliverables:
- `main.c`/`server.c`/`output.c`/`surface.c`/`input.c`/`seat.c`, wlroots
  session/output/input wiring (`KEEP` per `docs/audit.md` — this is
  boilerplate that already works).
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
- `tree_scene.c`: after every mutation, walk the tree and set scene node
  positions/sizes against `fx_scene`.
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
- `shalerc`: shell script running `shalec` calls, no parser.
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
- A full workday daily-drive session runs from Lua config without a
  compositor restart.

Depends on: Phase 3.

## Phase 5 — Multi-monitor, rules, scratchpad, Xwayland

**Goal:** feature parity with bspwm proper, including the scratchpad fork,
shipped together rather than staged — v1 proved these all depend on each
other in practice (rule routing needs the monitor/desktop graph; the
scratchpad needs rule-driven capture).

Deliverables:
- Real per-output monitor creation: every connected output gets its own
  `shale_monitor` with independent desktop ring, inserted in rectangle
  order (top-to-bottom, left-to-right).
- Hot-plug: disconnect migrates the active desktop tree and floating
  windows to a surviving monitor; reconnect re-binds.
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
  target — that's `monitor -n` against an identity selector, exercised
  once Stage 4b's `monitor()` Lua API can declare it.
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
- Disconnect/reconnect a monitor: windows survive, workspace layout
  restored on the surviving monitor, then re-bound on reconnect.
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

Depends on: Phase 4.

## Phase 6 — Session protocols & ecosystem polish

**Goal:** everything the daily driver needs from the wider Wayland
ecosystem, now that layer ordering and the effects model are stable.

Deliverables:
- `ext-session-lock-v1` (swaylock/hyprlock).
- `wlr-screencopy-v1` + `ext-image-copy-capture-v1` (OBS, grim/slurp).
- `xdg-decoration-v1` (SSD/CSD negotiation).
- `xdg-desktop-portal-wlr` works out of the box.
- Cursor themes, per-output scaling (integer only — fractional is
  `SCOPE.md` later-stage).
- Built-in `shalec screenshot`/`shalec clipboard` IPC commands
  (`SCOPE.md` later-stage item promoted here once the underlying
  protocols are proven).

Exit test:
- swaylock locks and unlocks correctly.
- OBS captures a specific window via screencopy.
- Shale's Phase 4 Lua idle policy coexists with session lock and
  screencopy clients after the ecosystem protocols are enabled.
- Screenshare through `xdg-desktop-portal-wlr` works in a real
  video-call client.

Depends on: Phase 5.

## Phase 7 — Packaging & 0.1 release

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

Per `SCOPE.md`: non-BSP layout algorithms, touchpad gestures, fractional
scaling, and richer JSON event payloads are real goals, not cut
features — they're sequenced after Phase 5 (non-BSP layouts need
`tree_scene.c`'s translator boundary stable so a second layout engine has
a clean seam). Track their unlock conditions in `SCOPE.md`, not here.

Animations landed once the effect plumbing settled: a picom-parity
multi-track animation engine (opacity/scale/offset, arbitrary
cubic-bezier curves, deferred close, geometry tweening) plus
`animation.profile`/rule-based profile selection and minimal layer-shell
support — see `docs/ipc.md` §12.
