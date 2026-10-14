> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../MASTER.md). Original location: `SCOPE.md`. Claims below are preserved history.

# SCOPE.md

Three lists. Nothing moves from a lower list to a higher one without a
dated entry here justifying the move. Nothing ships in the earliest phases
without going through here first. This file exists so "wouldn't it be cool
if" ideas have somewhere to go that isn't the parser.

This is the v2 (scenefx-based) scope, replacing the v0.1 plan's implicit
scope. Unlike a from-scratch v0.1, several "in scope" items below were
already built and manually validated against real hardware before this
document existed — they're in scope because they work, not because
they're aspirational. Everything v0.2 called "0.2+" is not cut from the
project; it's a later stage of the same 0.1 line, sequenced after the
core is solid, not a separate release someday.

## Core (earliest phases)

- BSP tree: all tree ops (rotate, flip/mirror, circulate, balance,
  equalize), automatic + preselection insertion, focus history.
- Receptacles (empty placement-slot leaves) and void spaces (persistent
  empty layout regions), both already implemented — kept as first-class
  primitives, not ad hoc additions.
- `node --split DIR COUNT` (count-split into equal queued slots).
- Monocle layout, including full-surface policy (no gap/border/corner) for
  shell clients such as quickshell, and a documented reorder action for the
  visible monocle stack independent of tree shape.
- Multi-monitor: independent desktop rings per output, hot-plug
  connect/disconnect with tree and floating-window migration,
  `wlr-output-management` (kanshi).
- Monitor identity & profiles: EDID-keyed identity (not connector-keyed),
  so position/mode/desktop-ring/scoped-config profiles declared in Lua
  `monitor()`/`config_for()` reapply correctly regardless of which port a
  known monitor is plugged into (`docs/ipc.md` §11). Reusability for
  per-monitor wallpaper tiling/rules/workspace numbers was the original
  ask; shale's part of that is a stable identity-derived name external
  tools can target, not owning wallpaper rendering itself (still "Never,"
  below).
- Multi-desktop: full `desktop`/`monitor` command surface (focus, swap,
  move, reorder, rename, remove, reset, add-void).
- Workspace groups / dynamic monitor workspace policy (added 2026-08-05;
  requirements in `prd-hybrid-workspace-groups.md`): a Lua-configured
  policy layer over the per-monitor desktop rings that can express hybrid
  virtual/split workspace layouts such as "workspace 1 activates laptop:1
  and remote:1, workspace 2 is laptop-only, workspace 3 is remote-only."
  This is Core because it defines the day-to-day workspace semantics that
  overview, Waybar/status output, monitor reconnect, and keybind defaults
  must respect. The compositor must never destroy or make windows
  unreachable just because a monitor role disappears; missing-monitor
  members are either parked, temporarily collapsed onto a fallback monitor,
  or moved by explicit policy, then restored by monitor identity when the
  role returns.
- Scoped config (`config -m SEL`, `config -d SEL`), lookup order
  desktop → monitor → global.
- xdg-shell and Xwayland (already implemented and contract-tested — not
  deferred just because a template plan assumed a from-scratch start).
- Layer-shell (waybar, wallpaper, notifications, lock-screen layers).
- Rules: `class`/`class:instance`/`class:instance:title` matching, full
  option set (`desktop=`, `monitor=`, `state=`, `layer=`, `follow=`,
  `sticky=`, `hidden=`, `border=`, `center=`, plus effect overrides).
- Effects via scenefx from day one: blur, shadow, rounded corners
  (per-window SDF, alpha-correct). No hand-written shader replaces these.
- Per-window effect overrides via rules, applied at map time and live on
  rule change.
- IPC command + event sockets, implemented exactly to `docs/ipc.md`.
- `shalec` client.
- Lua config core (added 2026-07-18 by explicit project decision):
  compositor-linked LuaJIT runtime for startup/reload-time config,
  including binds, rules, scoped config, profiles, monitor profiles,
  autostart, and idle policy. This replaces `shale-hkd`/sxhkdrc entirely;
  direct `shalec` and shell scripting remain the live/runtime control
  surface.
- Overview / Mission Control (added 2026-07-27 by explicit project
  decision; full requirements in `docs/prd-overview-mission-control.md`): a
  compositor-native modal overlay that scales every eligible window across
  connected monitors and their desktop rings into non-overlapping retained
  previews grouped per desktop on the owning monitor,
  over a dimmed/blurred backdrop, and lets the user pick one by jump-key,
  mouse, or hold-and-cycle switch mode. **Built in, not a plugin.**
  scenefx-native — the backdrop blur and preview corners are existing
  scenefx setters, and no new shader ships for this. The overlay follows
  the modal pattern `src/easymotion.c` already established (input grab,
  reassert-on-top, `{}`-substituted action template through the internal
  IPC path) and reuses `src/animation.c`'s tween loop rather than adding a
  second one. A separate workspace-carousel mode shows every connected
  desktop, including empty ones, and activates it directly. Parked/collapsed
  workspace-group roles remain deferred. **Touchpad gestures are explicitly deferred** and stay a
  later-stage item below — they do not enter scope with this entry.
  Two references worth reading before designing shale's own, same spirit
  as checking `0mega24/bspwm` before the scratchpad: `gfhdhytghd/hymission`
  (Hyprland exposé — the source of the per-desktop-section model) and
  `richardgv/skippy-xd` (X11 expose *and* alt-tab switcher — the source of
  the separate filmstrip switch layout, the current-desktop/all-desktops
  scope filters, and middle-click-to-close, which is the close affordance
  that adds no overlay chrome and so doesn't tension against "no
  compositor-side widgets" below).
- Scratchpad (ported from the `0mega24/bspwm` fork): separate list outside
  the BSP tree, always-on-top-while-visible, at-most-one-visible,
  hide-on-blur invariants, `promote`.
- Session lock (`ext-session-lock-v1`), screencopy/image-capture.

## Later stage of 0.1 (sequenced after core, not cut)

- Fade / move / resize / workspace-transition animations. scenefx does not
  tween; when these land they are shale-side tween loops driving scene
  node position and scenefx opacity setters, not new shaders.
- Non-BSP layout algorithms (e.g. a spiral/master-stack alternative to the
  BSP tree). Real goal, sequenced late because it needs the tree/scene
  translator boundary (`docs/architecture.md`) to be stable first so a
  second layout engine has a clean seam to plug into instead of forking
  `tree.c`; planning record in `prd-non-bsp-layouts.md`. Reference when
  this phase starts: `inclement/vivarium`
  (wlroots-based, non-BSP tiling layouts) — worth reading its layout
  module for shape ideas before designing shale's own, same spirit as
  checking `0mega24/bspwm` before designing scratchpad.
- Screenshot IPC command, clipboard IPC command (protocols land early via
  scenefx/wlroots; the `shalec` convenience wrappers come after; planning
  record in `prd-screenshot-clipboard-wrappers.md`).
- Touchpad gestures. Unlock condition sharpened 2026-07-27: the concrete
  first consumer is the overview's 4-finger-swipe toggle and 3-finger
  section scroll (`docs/prd-overview-mission-control.md` P2-1); planning
  record in `prd-touchpad-gestures.md`. This moves up after overview v1
  and workspace groups agree on cross-monitor/section semantics, not
  before.
- Native cursor zoom / magnifier (added 2026-07-27 as a *later-stage*
  item, not Core; requirements in `prd-native-zoom.md`): a
  `cursor.zoom_factor` config key plus an internally-tweened animated
  toggle verb, replacing the external animate-`hyprctl`-in-a-loop design
  it was modeled on. Deliberately not Core because it has an unresolved
  technical spike — `wlr_scene`, which shale composites through, has no
  whole-output zoom primitive, only per-node position and buffer-dest-size
  setters. Unlock condition: after the overview's multi-surface
  proportional-scaling spike lands, since both features need the same
  per-subtree scale primitive and doing zoom first would mean solving it
  twice.
- Fractional (non-integer) per-output scaling.
- `xdg-desktop-portal-wlr` / OBS integration polish beyond "works";
  planning record in `prd-portal-obs-polish.md`.
- Optional richer JSON event payloads beyond the frozen v1 shape (the
  `--json` flag itself ships early — see `docs/ipc.md`).
- `external_rules_command`: **removed 2026-07-27.** The config key
  existed in `src/config.c` but nothing ever consumed it. Decided against
  implementing it as a real external-scripting hook: the Lua config core
  (above) is about to give shale real `rule()`/`bind()`/`config_for()`
  hooks with proper provenance, which makes a shell-out rules command
  both redundant and slower than an in-process Lua callback. The default
  key was removed from `src/config.c`'s default table and the reference
  in `docs/ipc.md` §5 was updated to record the removal.
- `bsp.overflow_policy`: **decided 2026-07-27, kept single-valued for
  0.1.** The config key (`src/config.c`) only ever implements `"float"` —
  when a new window can't be tiled into a full BSP tree without violating
  `layout.min_window_width`/`layout.min_window_height`, it's placed
  floating instead, logged and IPC-emitted (`node_state ... floating on`,
  `docs/ipc.md` §6), not silently. Considered implementing a second value
  (e.g. `"deny"` refuses the map, `"queue"` holds the client until space
  frees) now; decided against it — no real user has asked for
  alternate-policy behavior yet, and `float` is the only fallback that
  doesn't need new client-facing semantics (a denied/queued map is a
  protocol-visible behavior change, not just an internal fallback choice).
  Kept the key rather than removing it, unlike `external_rules_command`
  above: it's a real, exercised code path today (not a dead stub), and
  the name gives a future alternate policy somewhere to land without an
  IPC spec change. Unlock condition for a second value: a concrete
  reported case where floating-fallback is the wrong behavior.

## Never

- Compositor-side widgets or status bars.
- Forking wlroots or scenefx.
- Custom Wayland protocols.
- Custom shaders shipped in shale's own tree (scenefx owns blur/shadow/
  corners; if a future need genuinely exceeds scenefx's per-window SDF
  masking, that's a scenefx feature request, not a shale shader).
- Plugin system or third-party extension runtime. The built-in Lua config
  core is explicitly in Core as of 2026-07-18; this does not reopen scope
  for arbitrary plugin loading.

## The rule that matters

Every new idea gets written into this file with a dated entry before it
enters code. The exception process for pulling something out of "later
stage" early: write a paragraph in this file justifying why it's actually
a blocker for the current phase, then move the item up. No silent scope
creep into the parser or the tree.
