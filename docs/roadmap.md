# Development phases

Nine phases, numbered 0-8. Every phase after Phase 3 should be dogfoodable:
you should be able to daily-drive shale by the end of Phase 5, with effects
arriving through Phase 6. Each phase lists its exit criteria, the concrete
deliverables that satisfy them, and what it depends on. See `docs/testing.md`
for how each phase gets verified before moving on. See
`docs/phase-audit.md` for the current implementation status, open
assumptions, and remediation queue.

## Current State

Development is moving into Phase 6. Phase 5 is complete, with automated
coverage and user-reported manual exit evidence recorded in
`docs/phase-audit.md` and `docs/manual-qa.md`. Phase 4's original full-day
daily-drive soak remains deferred by project decision, but it no longer
blocks Phase 6 work.

Remaining near-term work:
- Design the Phase 6 render path around wlroots 0.18 before landing effects.
- Add render instrumentation hooks for damage/effect verification.
- Implement and verify the effect pipeline incrementally: opacity first,
  then corners, blur, shadows, and animations.

## Phase 0 — Foundations

**Goal:** lock decisions that would be expensive to change later, before any
compositor code exists.

Deliverables:
- Naming locked: `shale` (compositor), `shalec` (client), `shalerc` (startup
  script), `shale-hkd` (hotkey shim).
- License: BSD-2-Clause (matches bspwm and sxhkd).
- Repo scaffold: `meson.build`, `src/`, `docs/`, CI skeleton.
- `docs/ipc.md`: the full subject/verb/flag matrix and event-stream format,
  written before any IPC code, so the client-side contract is fixed first.
- Decision: bspc-strict grammar for shared subjects, shale-native subjects
  for anything new (recorded in `docs/ipc.md`'s compatibility posture).

Exit criteria: this document, `docs/ipc.md`, and a buildable-but-empty
`meson.build` exist and are committed.

## Phase 1 — Walking skeleton

**Goal:** a `tinywl`-derived compositor that opens one window on one
monitor. No BSP tree, no IPC, no hotkeys beyond what's needed to quit.

Deliverables:
- Fork `tinywl.c`, split into `main.c`, `output.c`, `surface.c`, `input.c`,
  `seat.c`.
- `xdg-shell` surface support (map, unmap, configure).
- Single output, floating cursor, keyboard focus, single hardcoded
  quit-key binding.
- Runs from a TTY via the wlroots DRM backend.
- Runs nested inside an existing sway/gnome session for fast iteration.
- Runs on the NVIDIA proprietary driver, not just Mesa. This is a Phase 1
  checkbox specifically so a driver-quirk discovery doesn't surface at
  Phase 8 (see `docs/testing.md` hardware matrix).

Exit criteria: a client (e.g. `alacritty` or `foot`) opens, renders, and
closes cleanly both nested and on bare DRM, on both the NVIDIA proprietary
driver and Mesa.

Depends on: Phase 0 (wlroots version pin recorded in `meson.build`).

## Phase 2 — BSP tree

**Goal:** reimplement bspwm's tree inside shale's process. The original plan
allowed hardcoded keybindings to stand in until Phase 4; in the current tree,
IPC and hotkey scaffolding landed early, so Phase 2 validation uses `shalec`
and the test suite instead of adding temporary keybindings.

Deliverables:
- `tree.c`: node struct with parent, children, split type, split ratio,
  client pointer.
- Insertion modes: focused-leaf automatic insertion using the focused leaf's
  longest axis, and preselection. Spiral or biggest-leaf insertion would be a
  new policy knob, not Phase 2 completion work.
- Per-desktop focus history.
- Tree operations: rotate, flip/mirror, circulate, balance, equalize.
  `docs/ipc.md` currently exposes flip/mirror, circulate, balance, and
  equalize; rotate exists as tree logic but is not currently a documented IPC
  row. `transpose` is intentionally out of Phase 2 unless a compatible
  bspwm-shaped command is designed later.
- Geometry wired to `wlr_scene` nodes.
- Monocle layout keeps the focused window on top when entering or cycling
  monocle, and exposes a documented way to reorder the visible monocle stack
  independently of tree shape so users can choose what is on the surface.
  It must also support a full-surface mode for shell/panel clients such as
  quickshell: no gaps, no borders, and no rounded corners, using config-driven
  policy rather than hardcoded special cases.
- Solid-color border rendering (no effects yet — those are Phase 6).

Exit criteria: opening N windows produces a BSP-tiled layout; automated tests
cover the tree operations and implemented IPC rows above; a contained smoke
run exercises the layout with real clients; and the compositor does not crash
across a multi-hour Phase 2 session.

Depends on: Phase 1.

## Phase 3 — IPC & shalec

**Goal:** the project becomes itself — everything moves behind the socket
specified in `docs/ipc.md`.

Deliverables:
- Unix socket server at `$XDG_RUNTIME_DIR/shale-socket`, framing exactly as
  specified in `docs/ipc.md` (length-prefixed argv, status-byte response).
- Command parser: subject → verb → flags, per the `docs/ipc.md` matrix.
- `node`, `desktop`, `monitor`, `query`, `config`, `rule`, `subscribe`, `wm`
  implemented against the hardcoded Phase 2 tree operations.
- `shalec` client (~200 lines of C: connect, frame argv, print response).
- `query -T` JSON output matching the shape documented in `docs/ipc.md`.
- `subscribe` event stream, both terse and `--json` modes.

Exit criteria: every row in `docs/ipc.md`'s subject tables is implemented
and covered by the IPC contract tests in `docs/testing.md`; the Phase 2
hardcoded keybindings are fully replaced by `shalec` calls.

Depends on: Phase 2.

## Phase 4 — Hotkey handling & shale-hkd

**Goal:** bindings move behind IPC entirely. An existing `sxhkdrc` works
unmodified.

Deliverables:
- Compositor-side key binding table built on `xkbcommon`.
- `wm --bind`, `wm --unbind`, `wm --binds` (per `docs/ipc.md`).
- Chord/mode support (bspwm-style `super + m : {t,f}` mode chains).
- Modifier-release detection (sxhkd's `super + @Return` shape).
- `shale-hkd`: parses `~/.config/sxhkd/sxhkdrc`, replays each binding as a
  `shalec wm --bind` call.
- `SIGUSR1` reload: re-parse, diff against the live binding table, apply
  only the delta.

Exit criteria: **first daily-drive milestone.** An existing `sxhkdrc` is
copied in unmodified and every binding fires correctly; a full working
session (open terminal, tile, switch desktops, quit) runs hands-on for a
full day without a compositor restart.

Depends on: Phase 3.

## Phase 5 — Multi-monitor, desktops, rules, Xwayland

**Goal:** feature parity with bspwm proper, scratchpad included.

Deliverables:
- Multiple outputs, each with an independent desktop ring.
- Output hot-plug (connect/disconnect handled without a restart).
- `wlr-output-management` protocol support (for `kanshi` and similar).
- Full `desktop`/`monitor` command surface from `docs/ipc.md`.
- Window rules with pattern matching on class/instance/title.
- Receptacles (empty leaf nodes as placement slots).
- Void spaces: explicit empty layout regions that can be added to a
  workspace, remain part of that workspace's tree, and are not consumed by
  normal window insertion.
- Scratchpad rule integration: `rule -a CLASS state=scratch` routes a
  matching client into the scratchpad list instead of the BSP tree,
  replacing the hardcoded `app_id` capture added ahead of schedule in
  Phase 2 (see below).
- Scratchpad promotion: a visible scratchpad window can be promoted out of
  the scratchpad list into the focused workspace as a locked managed window,
  preserving the window while making its placement explicit and persistent on
  that workspace.
- Xwayland integration behind a config toggle.
- Preselection UI: a semi-transparent overlay showing the pending split.

Exit criteria: a three-monitor NVIDIA setup runs with independent desktop
rings per monitor, hot-plug survives a monitor being unplugged and
replugged mid-session, and the scratchpad behaves identically to the
`0mega24/bspwm` fork it's ported from, module for module.

> **Note:** the scratchpad's core module (`src/scratchpad.c`,
> `src/history.c`-adjacent) landed early, alongside Phase 2, because it's
> an architectural decision rather than a feature: unlike the bspwm fork
> (where a scratchpad window is a tree leaf carrying a `scratch` flag),
> shale keeps scratchpad windows out of `shale_node`/`shale_desktop`
> entirely — a separate `shale_scratchpad` list on the server. Toggling a
> scratchpad window never triggers a tree relayout and can never be
> accidentally tiled by a tree operation. What Phase 5 adds is the rule
> engine that makes capture declarative (`state=scratch`) instead of the
> temporary hardcoded `app_id` marker. See `docs/ipc.md`'s `scratchpad`
> subject for the full command surface, already specified.

Depends on: Phase 4.

## Phase 6 — Effects pipeline

**Goal:** the picom-shaped work — written from scratch, MIT-headered
shaders. See `LICENSE` and the discipline note there: read the algorithms,
write the shader from math, never paste picom source.

Deliverables:
- Custom render loop wrapping wlroots' scene renderer.
- Per-effect damage tracking (a blur pass only runs when its region
  changed).
- Blur: dual-kawase implementation.
- Rounded corners: render each managed window into an intermediate texture,
  apply the SDF mask there, then composite that texture in scene/stacking
  order. This replaces the temporary post-scene overlay path; rounded
  cutouts must reveal the actual lower scene content and respect floating,
  scratchpad, layer, and presel ordering without full-rectangle clipping
  hacks.
- Drop shadow: separable gaussian silhouette pass.
- Fade animations on map/unmap.
- Move/resize animations with easing curves.
- Per-window effect overrides via `rule` (a fullscreen game gets zero
  passes).
- Software-renderer fallback for GPU-less environments (VMs, TTY debug).
- `query --effects` introspection, per `docs/ipc.md`.

Exit criteria: all seven effects in the plan's effect inventory are
independently toggleable at runtime via `config`, damage tracking is
verified to skip untouched regions (see `docs/testing.md`'s render-perf
methodology), and the software fallback renders correctly with no GPU
present.

Depends on: Phase 5 (needs the full window/rule surface to scope effects
per-window).

## Phase 7 — Session & ecosystem polish

**Goal:** everything a daily driver needs that isn't the window manager
itself.

Deliverables:
- `ext-session-lock-v1` (swaylock/hyprlock work against shale).
- `wlr-screencopy-v1` and `ext-image-capture-source-v1` (OBS, screenshots).
- Built-in `shalec screenshot` IPC command.
- Built-in `shalec clipboard` IPC command.
- `zwlr_layer_shell_v1` support (background wallpaper clients such as
  swaybg/swww, plus waybar, wofi, mako layers).
- Idle notification protocol (swayidle/xss-lock replacement).
- Cursor themes, HiDPI and per-output scaling.
- Touchpad gestures mapped to IPC where sensible (workspace swipe, etc.).

Exit criteria: swaylock, waybar, mako, and OBS screen capture all work
against shale with no shale-specific patches.

Depends on: Phase 6 (layer-shell ordering interacts with the effects
pipeline's stacking).

## Phase 8 — Packaging & release

**Goal:** ship it. First-class citizen on BasaltOS, opt-in everywhere else.

Deliverables:
- Arch `PKGBUILD` (feeds into BasaltOS's repo).
- Nix flake.
- Debian packaging (nice-to-have, not blocking).
- systemd and dinit user service units.
- Sample `shalerc`, `sxhkdrc`, and waybar config under `/etc/xdg/shale/`.
- Session file for lightdm/gdm/sddm/greetd.
- Man pages: `shale(1)`, `shalec(1)`, `shale-hkd(1)`, `shalerc(5)`.
- Tag `0.1.0`.

Exit criteria: a clean install on a fresh Arch VM, via the `PKGBUILD` alone,
boots to a working shale session from a greetd session file.

Depends on: Phase 7.
