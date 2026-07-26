# PRD: Native Cursor Zoom (Magnifier) for shale

- **Date:** 2026-07-26
- **Status:** Draft
- **Related:** Inspired by `FShou/hypr-zoom` (a small external Go binary that
  animates Hyprland's built-in `cursor:zoom_factor` config value by repeatedly
  shelling out to `hyprctl keyword`). Governed by `SCOPE.md`,
  `docs/architecture.md`, `docs/ipc.md`. Reuses `src/animation.c`/
  `src/animation_profile.c` (tween/easing) and shale's existing
  `config`/IPC conventions instead of an external polling process.

---

## Problem Statement

hypr-zoom itself does no rendering — it only reads and repeatedly rewrites
Hyprland's own built-in cursor-zoom render feature (`cursor:zoom_factor`) via
`hyprctl getoption`/`hyprctl keyword`, in a fixed-step loop with an easing
function, entirely as an external process. That works for Hyprland because
Hyprland already renders a zoomed view of the whole output around the cursor
natively; hypr-zoom just makes toggling it smooth instead of an instant jump.

shale has **no cursor-zoom render feature at all** yet, and no compositor
would want the *external polling process* part of hypr-zoom's design even if
it did — shale already ships a real tween/animation subsystem
(`src/animation.c`, `src/animation_profile.c`) driven by the compositor's own
frame loop, and an IPC surface (`shalec config KEY VALUE`, `docs/ipc.md`) built
for exactly this kind of "set a live compositor parameter" interaction. A
native implementation means: (1) the zoom render feature itself, done inside
shale, and (2) the smooth-toggle animation driven internally, with no shelling
out and no polling loop external to the compositor.

This is useful to anyone who wants an accessibility-style magnifier or a
presentation/screen-share "zoom in on this" tool without a second running
process re-issuing IPC calls every few milliseconds.

## Goals

1. A `cursor.zoom_factor` config key (float, default `1.0`) that the
   compositor honors by rendering the focused output's content magnified
   around the current cursor position — the shale-native equivalent of
   Hyprland's `cursor:zoom_factor`.
2. A dedicated IPC verb that **animates** the zoom level smoothly between two
   values, entirely inside the compositor (no external process, no repeated
   `config` calls from a client), reusing the existing tween/easing
   infrastructure and its curve/duration config conventions rather than
   inventing a parallel one-off animation mechanism.
3. Default toggle behavior matching hypr-zoom's most useful mode: invoking the
   toggle when not zoomed animates in to a configured target; invoking it
   again animates back out to `1.0`.
4. The zoomed view **follows the live cursor position** every frame while
   active (not just at the moment zoom starts), since that's the entire
   point of a magnifier vs. a static output scale.
5. Ship within `SCOPE.md`'s existing constraints: no new Wayland protocol,
   no custom shader, no plugin/external-process dependency.

## Non-Goals (Out of Scope, v1)

- **Touchpad/scroll-wheel gesture triggering.** `SCOPE.md` already sequences
  gestures as a later-stage item; v1 is IPC/keybind-triggered only, same as
  hypr-zoom's own CLI-triggered model.
- **Multi-monitor simultaneous zoom.** v1 zooms only the monitor the cursor
  is currently on, matching Hyprland's single-active-output behavior.
- **A magnifier "lens" shape** (a smaller floating loupe window showing a
  zoomed crop, independent of the rest of the output). v1 is a full-output
  uniform zoom exactly like `cursor:zoom_factor`, not a windowed lens.
- **Zooming a specific window's content** rather than the whole output.
  Overview/Mission Control (`prd-overview-mission-control.md`) already owns
  per-window scaled previews; this feature is output-level, not per-window.
- **Screen-reader / assistive-tech integration** beyond the visual zoom
  itself (no focus-tracking-follows-magnifier semantics).

## Functional Requirements

### Rendering (primary open technical question)

- **FR-R1 (MUST):** The focused output's rendered content MUST be uniformly
  scaled by `cursor.zoom_factor` and recentered so the point under the cursor
  stays under the cursor (the same visual contract as Hyprland's
  `cursor:zoom_factor`).
- **FR-R2 (MUST — needs a design spike before implementation):** shale
  composites through plain `wlr_scene`/scenefx via
  `wlr_scene_output_commit()` (`src/output.c`). Unlike Hyprland (which owns
  its own render pass), `wlr_scene` has no public "zoom the whole output"
  primitive — only `wlr_scene_output_set_position()` (pan, not scale) and
  per-node position/buffer-dest-size setters (used today for **per-window**
  scaling in `animation_apply_box`, not per-output). Implementing FR-R1
  therefore needs one of:
  - (a) An intermediate off-screen render of the full output via
    `wlr_scene_output_build_state()`/a custom render pass, then a scaled,
    cursor-centered blit to the real output — more compositor render-path
    work than a config toggle, but no shader and no new protocol.
  - (b) Scaling every top-level node under the output's scene subtree by
    reusing the same per-window buffer-dest-size mechanism the animation
    system already applies to individual windows, recursively, recentered
    on the cursor — simpler to reuse existing code, but needs verification
    that it stays visually/perf-correct for arbitrary window counts and
    multi-surface windows (the same class of problem
    `prd-overview-mission-control.md`'s FR-P2 already had to solve for
    previews).
  This PRD does not pick between (a)/(b) yet — that's the first
  implementation task, not a planning decision to make blind.
- **FR-R3 (MUST):** While `cursor.zoom_factor > 1.0`, the zoomed view MUST
  re-center on the cursor's current position every frame the cursor moves,
  not just at zoom-start (cursor motion already drives a per-frame path via
  `process_cursor_motion` in `src/seat.c`; recentering can piggyback on it
  or on the output's own frame callback).
- **FR-R4 (SHOULD):** Locked/session-lock surfaces and the easymotion overlay
  MUST NOT be affected by zoom scaling in a way that misaligns their
  hit-testing (input coordinates stay in real, unzoomed space — zoom is
  render-only, matching Hyprland's own behavior where clicks land at the
  real cursor position, not the visually-zoomed one).

### Config surface

- **FR-C1 (MUST):** `cursor.zoom_factor` (float, default `1.0`, minimum
  `1.0`) is a real, live-effective config key via the existing generic
  `config`/`config -m`/`config -d` path (`src/config.c`), not a special-cased
  one-off — consistent with every other numeric compositor knob shale
  already exposes.
- **FR-C2 (MUST):** Setting `cursor.zoom_factor` directly via
  `shalec config cursor.zoom_factor <value>` MUST apply instantly (no
  animation) — this is the "raw knob," matching how `easymotion.*` and
  other config keys behave; animation is a separate, explicit verb (FR-A1).

### Animated toggle

- **FR-A1 (MUST):** A new verb — either a new `zoom` IPC subject
  (`shalec zoom [TARGET] [--duration MS] [--easing NAME]`) or a `wm`-subject
  action, to be decided during implementation to match `docs/ipc.md`'s
  existing subject taxonomy — MUST animate `cursor.zoom_factor` from its
  current value to a target value over time, driven by the compositor's own
  frame/timer loop (the same tween mechanism `src/animation.c` already runs
  for geometry/close animations), not by a client re-issuing `config` calls
  in a loop the way hypr-zoom's external binary does.
- **FR-A2 (MUST):** Default behavior without an explicit target MUST toggle:
  if `cursor.zoom_factor` is currently `1.0` (not zoomed), animate to a
  configured target (default matching hypr-zoom's `2.0`); if already zoomed,
  animate back to `1.0`. This mirrors hypr-zoom's `force`-less default
  exactly.
- **FR-A3 (SHOULD):** Easing/duration SHOULD reuse `animation_profile.c`'s
  existing curve vocabulary and per-profile duration config rather than
  hypr-zoom's separate flag-per-invocation model (`--duration`, `--steps`,
  `--easing`, `--interp`), so zoom animations feel consistent with every
  other shale animation and are configured the same way (`animation.*`
  config keys / profiles), not via one-off IPC flags.
- **FR-A4 (MAY):** A `zoom_state` (or similar) IPC event, consistent with
  the existing event catalogue conventions in `docs/ipc.md`, MAY be emitted
  on zoom start/stop for status-bar integration — but see
  `PROJECT_STATUS.md`'s "Event catalogue gap" note first: several existing
  event types are already documented-but-unemitted, so a new event type
  should not repeat that mistake — implement the emit site at the same time
  as the type is added.

## Non-Functional Requirements

- **NFR-1:** No new Wayland protocol, no custom shader, no external
  process/plugin dependency — the entire feature lives inside shale's
  existing compositor process (`SCOPE.md`'s "Never" list).
- **NFR-2:** Zoom rendering must not regress frame timing for the common
  `cursor.zoom_factor == 1.0` (disabled) case — the render path this PRD
  adds must be a no-op fast path when not zoomed, not an always-on
  extra composite pass.

## Open Questions

1. Which of FR-R2's (a)/(b) rendering approaches is actually viable against
   shale's current scenefx/wlroots version — needs a small spike/prototype
   before the rest of this PRD's requirements are locked in as MUSTs.
2. Subject/verb naming: new `zoom` subject vs. folding into `wm`, and how it
   interacts with `docs/ipc.md`'s frozen-spec process (`SCOPE.md`/
   `docs/roadmap.md` note the IPC spec is frozen in Phase 0 and implemented,
   not redesigned, in Phase 3 — a new verb here is a spec *addition*,
   which needs the same docs-before-code sequencing as everything else in
   `docs/ipc.md`).
3. Where this sequences relative to Overview/Mission Control
   (`prd-overview-mission-control.md`) and the Lua config core
   (`prd-lua-config-core.md`) — not yet decided; this PRD does not claim a
   phase slot.

## Status

Draft only. Not yet promoted into `SCOPE.md`'s Core or "Later stage of 0.1"
lists — per `SCOPE.md`'s own rule, that requires a dated, explicit decision
entry there, which hasn't been made. Tracked in `PROJECT_STATUS.md` alongside
the other draft PRDs until that decision happens.
