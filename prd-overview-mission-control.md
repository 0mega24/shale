# PRD: Overview (Mission Control) for shale

- **Date:** 2026-07-18
- **Status:** Draft
- **Related:** Inspired by `gfhdhytghd/hymission` (a Hyprland Mission Control plugin). Governed by `SCOPE.md`, `docs/architecture.md`, `docs/ipc.md`. Reuses `src/animation.c` (tween/scale) and follows the modal-overlay pattern established by `src/easymotion.c`.

---

## Problem Statement

shale has no way to see and reach every window at once. Today a user finds a
window by cycling focus, jumping desktops, or triggering easymotion (which
labels windows *in place* at their current, possibly tiny or hidden, layout
positions). There is no spatial, all-windows-at-a-glance view that scales
windows down, spreads them out, and lets the user pick one — the "Mission
Control / exposé" interaction that hymission provides for Hyprland.

The people who feel this are shale users running many windows across several
desktops on a monitor, who want a fast visual switcher instead of memorizing
which desktop holds which app. It matters because window-finding is one of the
most frequent interactions in a tiling WM, and shale already has every
primitive needed to do it well (scenefx compositing, a scale-capable animation
system, a modal-overlay precedent) — the capability is missing, not the
foundation.

## Goals

1. Provide a compositor-native **overview** mode that scales every eligible
   window on the focused monitor down into non-overlapping live previews,
   arranged across per-desktop sections, over a dimmed/blurred backdrop.
2. Let the user **pick a window** by keyboard jump-key, mouse click, or an
   alt-tab-style hold-and-cycle "switch mode", running a configurable IPC
   action (default: focus it and close the overview).
3. Support lightweight **in-overview window management**: close a window, and
   move a window to another desktop by dragging its preview.
4. Ship as a **built-in feature** that respects `SCOPE.md` — no plugin system,
   no custom shaders, no new Wayland protocols, no compositor-side widgets
   beyond the overlay itself; reuse scenefx effects and the existing tween loop.
5. Be **driven and configured through the existing IPC + config surfaces**
   (`shalec overview …`, `overview.*` config keys), consistent with
   easymotion, rules, and animations.

## Non-Goals (Out of Scope)

- **Touchpad gestures** (4-finger swipe to toggle, 3-finger scroll). Deferred
  to Phase 2, honoring `SCOPE.md`'s existing sequencing of gestures as a
  later-stage item. v1 is keyboard + mouse + switch-mode only.
- **All-monitors Mission Control.** v1 shows only the **focused monitor's**
  desktops. A single overview spanning every output is not in v1.
- **Scratchpad windows** as previews. Excluded from v1 (revisit later).
- **A grid-only layout** as the shipping default. Grid exists only as an
  internal fallback (see FR-Layout); the primary algorithm is natural/exposé.
- **Compositor-side status bar, clock, or widgets** inside the overview beyond
  window previews, desktop section framing, and per-preview affordances.
- **Replacing or merging easymotion.** Overview is a separate feature;
  easymotion stays as-is.
- **niri-style scrolling overflow strip** (hymission's `niri_mode`).
- **Creating/removing desktops from within the overview** (v1 moves windows to
  *existing* desktops only).

## Functional Requirements

### Activation & lifecycle

- **FR-A1 (MUST):** A new IPC subject `overview` MUST toggle the overview:
  `shalec overview [ACTION...]`. Invoking it when inactive opens the overview;
  invoking it when active closes it (dismiss without selecting).
- **FR-A2 (MUST):** The overview MUST default-bind to a key in `keybind.c`
  defaults (parallel to easymotion's `super+j`), with the exact chord chosen
  during implementation and documented.
- **FR-A3 (MUST):** Opening the overview MUST establish an input grab (like
  easymotion) that intercepts keyboard input for overview navigation, while
  still allowing VT-switch and other must-escape bindings (mirror
  `input.c:87` easymotion handling).
- **FR-A4 (MUST):** `Escape` MUST dismiss the overview without running an
  action. Toggling the bind again MUST also dismiss it.
- **FR-A5 (MUST):** The overview MUST be a modal, at-most-one-instance overlay
  scene tree that is always raised to the top of the scene graph while active
  (reuse the easymotion `ensure_on_top` reassert-every-frame pattern, since
  focus/scratchpad restacks reorder siblings).
- **FR-A6 (MUST):** Session lock, if engaged, MUST take precedence — the
  overview MUST NOT render above the lock surface, and MUST be dismissed (or
  refused) when a lock is active.
- **FR-A7 (SHOULD):** Opening/closing SHOULD animate (previews tween from each
  window's real on-screen box to its overview slot and back) using the
  existing `shale_curve`/tween infrastructure. If animations are disabled
  (`animation.profile = none` or equivalent), the overview MUST still open/close
  correctly, just without the tween.

### What is shown

- **FR-S1 (MUST):** The overview MUST show previews for every eligible window
  across **all desktops of the focused monitor**, grouped into a visible
  **section per desktop** (the workspace-strip concept, but as sections that
  hold the previews rather than a separate thumbnail bar).
- **FR-S2 (MUST):** Eligible window kinds are: **tiled (BSP) windows, floating
  windows, and fullscreen-state windows.** All three MUST appear, scaled like
  any other preview. **Scratchpad windows MUST NOT appear** in v1.
- **FR-S3 (MUST):** Each desktop section MUST be visually identifiable
  (e.g. label/frame with the desktop name or number). Empty desktops MUST be
  representable as an empty, droppable section (needed for FR-Ops move target),
  though their visual weight MAY be reduced.
- **FR-S4 (MUST):** The overview MUST reflect the live tree at open time:
  receptacles, void spaces, and other non-window layout artifacts MUST NOT
  produce previews (only mapped client windows do).
- **FR-S5 (SHOULD):** The overview SHOULD indicate which preview corresponds to
  the currently-focused window (e.g. a focus ring), reusing the existing
  focus-indicator styling where practical.
- **FR-S6 (MAY):** Each preview MAY show the window's app title and/or icon as
  an accompanying label.

### Preview fidelity (live scaled windows)

- **FR-P1 (MUST):** Previews MUST show **actual scaled window pixels**, not
  abstract boxes. Scaling MUST be achieved by scaling the window's scene
  buffers (the `wlr_scene_buffer_set_dest_size` texture-scale mechanism already
  used by `animation_apply_box` in `src/surface.c`), **not** by resizing the
  client (clients MUST NOT be sent a smaller configure to produce a preview).
- **FR-P2 (MUST):** Scaling MUST be correct for **multi-surface windows**
  (subsurfaces, xdg-popups, Xwayland children): each buffer in a window's scene
  subtree MUST be scaled *and repositioned proportionally* about the window
  origin, so a window with subsurfaces shrinks as one coherent image. (The
  current animation code sets a single dest size for every buffer, which is
  only correct for single-surface windows; the overview MUST handle the
  multi-surface case. This is the primary net-new rendering requirement.)
- **FR-P3 (MUST):** Preview aspect ratio MUST match the source window's aspect
  ratio (no stretching); previews are letterboxed within their allotted slot.
- **FR-P4 (MUST — hidden-desktop liveness = best-effort):** Windows on the
  **currently-visible desktop** MUST update live (continuous frames). Windows
  on **hidden desktops** MUST display their last-committed buffer and MUST
  update only if/when the client commits a new frame on its own; the overview
  MUST NOT force hidden clients to repaint, and MUST NOT show blank/garbage for
  a window that simply hasn't committed. A window with no valid buffer yet
  (never mapped a frame) MUST render as a neutral placeholder, not garbage.
- **FR-P5 (SHOULD):** Previews SHOULD carry the same per-window scenefx corner
  radius (and optionally a preview-specific radius from config) so previews
  look consistent with normal windows.

### Backdrop

- **FR-B1 (MUST):** While active, the overview MUST render a **dimmed and
  scenefx-blurred backdrop** behind the previews, reusing scenefx blur (no new
  shader). Dim strength/color and blur enable/strength MUST be configurable.
- **FR-B2 (MUST):** The backdrop MUST cover the focused monitor's output. On
  **other monitors**, normal contents MUST remain (v1 does not render an
  overview there); whether other monitors are also dimmed is configurable and
  defaults to **not dimmed**.
- **FR-B3 (SHOULD):** Layer-shell `top`/`overlay` surfaces (e.g. a bar,
  notifications) SHOULD remain above the backdrop per the existing stacking
  invariant unless config opts them under the overview; the default and the
  exact ordering MUST be documented.

### Layout algorithm

- **FR-Layout1 (MUST):** The primary layout algorithm MUST be
  **natural / exposé**: start from each window's real on-screen position and
  size within its desktop section, scale everything down, then iteratively push
  previews apart to eliminate overlap while preserving relative arrangement.
- **FR-Layout2 (MUST):** A **grid fallback** MUST exist and MUST be used
  automatically when the natural solver cannot produce a non-overlapping layout
  within a bounded effort (mirrors hymission falling back to grid). The active
  algorithm MUST be selectable via config (`overview.layout = natural|grid`).
- **FR-Layout3 (MUST):** Previews MUST NOT overlap after layout settles
  (aside from intended open/close animation transients).
- **FR-Layout4 (MUST):** Layout MUST honor configurable padding (section
  margins) and spacing (between previews), and a configurable minimum preview
  size below which the algorithm may reduce how much it preserves original
  positions.
- **FR-Layout5 (SHOULD):** The layout SHOULD be deterministic for a given set
  of windows and geometry (same inputs → same arrangement) to avoid jitter on
  re-open.

### Selecting a window

- **FR-Sel1 (MUST):** The overview MUST accept an optional action template,
  exactly like easymotion: `shalec overview 'node -f {}'`, where `{}` is
  substituted with the selected window's node id before the command is parsed
  and executed through the internal IPC path (`ipc_parse` → `ipc_exec`).
- **FR-Sel2 (MUST):** The **default action** (no template given) MUST focus the
  selected window (switching to its desktop if needed) **and close the
  overview**.
- **FR-Sel3 (MUST):** A custom action template MUST contain `{}`; if it does
  not, activation MUST fail with a clear error (mirror easymotion validation).
- **FR-Sel4 (MUST):** After a selection action runs, the overview MUST close
  (return to normal), matching the "focus + close" default expectation, unless
  a future config explicitly opts to stay open (not required in v1).

### Interaction methods

- **FR-I1 (MUST — keyboard jump keys):** Each preview MUST be assigned a jump
  key from a configurable key set (`overview.keys`, default `a-z`, same scheme
  as `easymotion.keys`); typing a preview's key selects it and runs the action.
- **FR-I2 (MUST — mouse):** Clicking a preview MUST select it. Hovering a
  preview MUST highlight it (and MAY follow-focus if a config toggle is on,
  mirroring hymission's hover-follow option).
- **FR-I3 (MUST — switch mode / alt-tab):** When the overview is opened via a
  modifier-held bind, the overview MUST support hold-and-cycle: repeated presses
  of the bind's trigger key advance a selection cursor across previews, and
  **releasing the held modifier commits** the current selection (runs the
  action). This is hymission's "switch mode". Directional key navigation
  (arrows/hjkl) between previews SHOULD also be supported in modal mode.
- **FR-I4 (Phase 2 — MUST NOT in v1):** Touchpad gestures are explicitly out of
  v1. A Phase-2 requirement (below) covers them.

### In-overview window operations

- **FR-Ops1 (MUST — close):** The overview MUST provide a way to **close a
  previewed window** (e.g. a modifier+jump-key, or a close affordance on
  mouse-over) that issues the equivalent of `node -c` (close) for that window.
  The preview MUST disappear and remaining previews SHOULD re-layout; the
  overview stays open.
- **FR-Ops2 (MUST — move to desktop):** The overview MUST allow **moving a
  window to another desktop** by dragging its preview onto another desktop's
  section and releasing. On drop, the window MUST be moved to the target
  desktop (equivalent to the existing move-to-desktop IPC), and the layout
  MUST update to reflect the new grouping. Dropping on the origin section MUST
  be a no-op.
- **FR-Ops3 (SHOULD):** Drag MUST show a drag preview/ghost following the
  cursor and MUST indicate a valid drop target (e.g. highlight the target
  section).
- **FR-Ops4 (MUST):** All in-overview operations MUST go through the existing
  internal IPC/tree operations (no bespoke tree mutation), so tree invariants,
  events, and rules stay consistent.

### Configuration

- **FR-C1 (MUST):** All tunables MUST live under an `overview.*` config
  namespace in the existing key/value config store, scoped like other keys
  (global/monitor/desktop lookup order). At minimum:
  `overview.layout` (`natural|grid`), `overview.keys`, `overview.padding`,
  `overview.spacing`, `overview.min_preview_width`, `overview.min_preview_height`,
  `overview.backdrop_dim`, `overview.backdrop_color`, `overview.blur`
  (on/off + reuse existing blur strength keys), `overview.focus_ring_color`,
  `overview.focus_ring_width`, `overview.corner_radius`,
  `overview.hover_follow` (bool), `overview.dim_other_monitors` (bool),
  and animation timing/curve (reuse `animation.*` or an `overview.animation.*`
  override).
- **FR-C2 (MUST):** Config changes MUST take effect on the next overview open
  (no restart). Changing config while the overview is open MAY defer to the
  next open.
- **FR-C3 (SHOULD):** Defaults MUST be sensible so `shalec overview` works with
  zero configuration.

### Governance / SCOPE

- **FR-G1 (MUST):** `SCOPE.md` MUST receive a **dated entry (2026-07-27)**
  adding the overview feature to scope, per SCOPE's "every new idea gets a
  dated entry before it enters code" rule. The entry MUST record: built-in
  (not a plugin), scenefx-native (no new shaders), focused-monitor scope for
  v1, and touchpad gestures deferred to Phase 2.
- **FR-G2 (MUST):** The feature MUST NOT introduce a plugin runtime, custom
  Wayland protocol, custom shader in shale's tree, or a compositor-side widget/
  status bar — consistent with SCOPE "Never".

### Documentation

- **FR-D1 (MUST):** `docs/ipc.md` MUST document the `overview` subject (command
  form, `{}` template, default action) and the `overview.*` config keys, in the
  same style as the existing easymotion §.
- **FR-D2 (SHOULD):** The example config (`contrib/shalerc.example`) SHOULD show
  an overview bind and a couple of `overview.*` keys.

## Non-Functional Requirements

- **NFR-1 (Performance — open latency):** Opening the overview SHOULD reach a
  fully laid-out, interactive state within one or two frames of the trigger on
  a typical desktop (≈ ≤ 100 ms) for up to ~30 windows on the monitor.
- **NFR-2 (Performance — steady state):** While the overview is open with all
  previews live, the compositor MUST remain interactive and SHOULD sustain the
  output's normal refresh; live scaling of the visible desktop's windows MUST
  reuse scenefx damage/compositing rather than any per-frame CPU readback.
- **NFR-3 (Memory):** The overview MUST NOT retain window buffers beyond what
  the scene graph already holds; dismissing it MUST free all overlay scene
  nodes, buffers, and drag state (mirror easymotion's `_clear`).
- **NFR-4 (Correctness under change):** Windows mapping/unmapping/closing while
  the overview is open MUST NOT crash or desync; the overview MUST either
  reflect the change (re-layout) or safely ignore it, with a documented choice.
- **NFR-5 (Multi-monitor safety):** Hot-plug/disconnect of an output while the
  overview is open MUST NOT crash; disconnecting the focused monitor MUST
  dismiss the overview cleanly.
- **NFR-6 (No regressions):** Normal tiling, focus, scratchpad, easymotion, and
  animation behavior MUST be unchanged when the overview is not active.
- **NFR-7 (Observability):** Overview activation/dismissal and action-execution
  failures MUST log via `wlr_log` at appropriate levels (mirror easymotion).

## User Workflows

### Open, glance, jump (keyboard)
1. User presses the overview bind.
2. All eligible windows on the focused monitor tween down into per-desktop
   sections over a dimmed/blurred backdrop; each preview gets a jump-key label.
3. User types a preview's key.
4. The default action focuses that window (switching desktop if needed); the
   overview closes.

### Alt-tab switch mode
1. User holds `Super` and taps `Tab` (example) to open the overview in switch
   mode; a selection cursor lands on the next window.
2. User taps `Tab` repeatedly to advance the cursor across previews (or uses
   arrows/hjkl).
3. User releases `Super`; the selected window is focused and the overview
   closes.

### Mouse pick
1. User opens the overview.
2. User hovers previews (highlighted; optionally follow-focus) and clicks one.
3. The action runs and the overview closes.

### Close a window from the overview
1. User opens the overview.
2. User triggers the close affordance on a preview (close-modifier + jump-key,
   or hover close button).
3. That window closes, its preview disappears, remaining previews re-layout,
   the overview stays open.

### Move a window to another desktop
1. User opens the overview.
2. User drags a preview from its section onto another desktop's section; the
   target section highlights.
3. User releases; the window moves to that desktop; previews re-group. The
   overview stays open.

### Custom action
1. User binds `shalec overview 'node --to-desktop next {}'` (illustrative).
2. Selecting a preview substitutes its node id into `{}` and runs the command
   through the internal IPC path; the overview closes.

## Integration Points

- **IPC parser/dispatch** (`src/ipc/parse.c`, `src/ipc/dispatch.c`): new
  `overview` subject, following `easymotion` as the template (`SUBJ_EASYMOTION`
  → `SUBJ_OVERVIEW`), including `{}` action-template parsing.
- **`shalec`**: passes through the new subject; no special client logic beyond
  argument forwarding.
- **Config store** (`src/config.c`, `shale_config_get*`): new `overview.*` keys,
  scoped resolution reused as-is.
- **Scene graph** (`docs/architecture.md`): a new top-level overlay tree
  (analogous to easymotion's, above managed windows, below session-lock/drag
  per the stacking invariant), plus reuse of the existing tree→scene geometry
  code and scenefx buffer scaling/blur setters.
- **Animation** (`src/animation.c`, `animation_profile.c`, `src/surface.c`):
  reuse `shale_curve` tweening and the box/scale-apply path; extend the
  buffer-scaling helper to the proportional multi-surface case (FR-P2).
- **Tree ops** (`src/tree.c` via IPC): focus, close (`node -c`), and
  move-to-desktop are invoked through existing internal command execution, not
  reimplemented.
- **Input** (`src/input.c`, `src/keybind.c`, `src/seat.c`): keyboard grab and
  key routing (easymotion pattern), pointer hit-testing against preview scene
  nodes for click/hover, and drag tracking via the existing pointer-drag
  machinery.
- **Multi-monitor/desktop** (`src/monitor.c`): enumerate the focused monitor's
  desktop ring and their windows; react to hot-plug per NFR-5.

## Acceptance Criteria

- **AC-1:** Given several windows across ≥2 desktops on a monitor, when the user
  runs `shalec overview`, then non-overlapping live previews of all eligible
  windows appear grouped by desktop over a dimmed/blurred backdrop, and the
  visible desktop's previews update live.
- **AC-2:** Given the overview is open, when the user types a preview's jump
  key with no custom action configured, then that window is focused (switching
  desktop if needed) and the overview closes.
- **AC-3:** Given `shalec overview 'node -f {}'`, when a preview is selected,
  then the selected window's id is substituted into `{}`, the command executes,
  and the overview closes; and given an action template lacking `{}`, activation
  fails with a clear error.
- **AC-4:** Given the overview opened via a held modifier, when the user cycles
  with the trigger key and releases the modifier, then the selected window is
  focused and the overview closes.
- **AC-5:** Given the overview is open, when the user clicks a preview, then it
  is selected; and when the user hovers a preview, it is highlighted.
- **AC-6:** Given the overview is open, when the user triggers the close
  affordance on a preview, then that window closes, its preview disappears,
  remaining previews re-layout, and the overview stays open.
- **AC-7:** Given the overview is open, when the user drags a preview onto a
  different desktop's section and releases, then the window is moved to that
  desktop and previews re-group; dropping on the origin section is a no-op.
- **AC-8:** Given a window with subsurfaces/popups, when previewed, then it
  scales as one coherent, correctly-positioned image (no blown-up subsurfaces).
- **AC-9:** Given windows on hidden desktops, when previewed, then they show
  their last-committed frame without blank/garbage, and no hidden client is
  forced to repaint.
- **AC-10:** Given the overview is open, when `Escape` is pressed or the bind is
  toggled again, then the overview dismisses without running any action and all
  overlay resources are freed.
- **AC-11:** Given the natural solver cannot resolve overlaps within its effort
  bound, when the overview lays out, then the grid fallback is used and no
  previews overlap.
- **AC-12:** Given a session lock is active, when `shalec overview` is invoked,
  then the overview does not render above the lock surface.
- **AC-13:** `SCOPE.md` contains a dated 2026-07-27 entry for the overview
  feature, and `docs/ipc.md` documents the `overview` subject and `overview.*`
  config keys.
- **AC-14:** With the overview never opened, all existing tiling/focus/
  scratchpad/easymotion/animation contract tests pass unchanged.

## Phase 2 (explicitly deferred, not cut)

- **P2-1:** Touchpad gestures — 4-finger vertical swipe to toggle the overview
  with continuous progress feedback, 3-finger horizontal swipe to scroll
  sections. Requires a dated `SCOPE.md` move of gestures per SCOPE rules.
- **P2-2:** All-monitors overview (single Mission Control spanning every output).
- **P2-3:** Scratchpad windows as previews.
- **P2-4:** Creating/removing desktops from within the overview.
- **P2-5:** "Force-live" rendering of hidden-desktop windows (upgrade FR-P4 from
  best-effort to guaranteed-live).

## Open Questions

1. **Multi-surface proportional scaling (FR-P2)** is the main net-new rendering
   work. Does scenefx/wlroots expose a clean per-subtree scale, or must shale
   compute per-buffer dest size + offset itself? If the latter proves fragile
   for popups that reposition mid-overview, is freezing popup geometry while the
   overview is open acceptable? *(Needs a spike before committing FR-P2's
   fidelity bar.)*
2. **Switch-mode binding mechanics.** shale's `keybind.c` needs to detect the
   held-modifier + trigger-key and the modifier *release* to commit. Does the
   current bind/chord machinery expose modifier-release events, or is new input
   plumbing required? Determines whether FR-I3 is v1-feasible as specified.
3. **Live updates for the visible desktop only vs. the focused window.** Are
   *all* visible-desktop windows genuinely committing frames while the overview
   grab is active, or does the grab/overlay suppress their frame callbacks?
   If frame callbacks stall under the grab, "live" may degrade to "last frame"
   even for the visible desktop — needs verification.
4. **Section framing vs. workspace strip.** v1 uses per-desktop *sections* that
   contain previews. Should there additionally be a compact strip for quick
   desktop switching, or is that widget-adjacent and better left out per SCOPE?
5. **Re-layout policy on window map/unmap during overview** (NFR-4): re-run the
   full natural solver (possible visual jump) vs. incrementally place/remove
   (less jumpy, more code). Decide before implementing.
6. **Close affordance ergonomics** (FR-Ops1): modifier+jump-key vs. an on-hover
   close button. Button implies more overlay chrome (mild SCOPE tension);
   modifier+key is lighter. Pick one for v1.
7. **Layer-shell stacking under the backdrop** (FR-B3): should a bar/notification
   stay above the overview by default? Needs a concrete default.
8. **Fullscreen windows in overview** (FR-S2): a fullscreen window escapes into
   `fullscreen_tree`; confirm it can be scaled and slotted into its desktop
   section like any other, and whether entering the overview should implicitly
   drop fullscreen state.
