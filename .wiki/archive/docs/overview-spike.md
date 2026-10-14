> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/overview-spike.md`. Claims below are preserved history.

# Overview rendering and interaction spike

Date: 2026-09-11  
Status: static/source spike complete; visual hardware validation remains

This resolves the four blocking questions in
`docs/execution-plan-2026-07-27.md` and records the external implementations
used to shape the restored `docs/prd-overview-mission-control.md`.

## Decision summary

| Question | Answer | Requirement decision |
| --- | --- | --- |
| Multi-surface scaling | SceneFX/wlroots has no scene-subtree scale. Shale must transform each captured buffer's size and relative offset. Existing close snapshots already do this correctly. | FR-P2 stays MUST; factor the snapshot primitive |
| Modifier release | Shale receives and routes releases before client forwarding; `@` release chords already prove it. | Switch release-to-commit stays MUST |
| Frame callbacks under modal grab | EasyMotion consumes input only. It does not disable source scene nodes or alter output traversal, so visible clients remain eligible for frame callbacks. | Live visible previews stay SHOULD until a visual test proves refresh wiring |
| Fullscreen capture | Fullscreen changes the scene parent, not ownership of the toplevel scene tree. The same capture walk can snapshot it without leaving fullscreen. | FR-P6 stays MUST; never drop fullscreen state |

## Q1: coherent multi-surface scaling

### Finding

The inspected SceneFX 0.5 API provides node positioning and per-buffer
destination sizing, but no scale transform on `wlr_scene_node` or
`wlr_scene_tree`. `wlr_scene_node_for_each_buffer()` reports each buffer's
absolute scene position, so a compositor can derive buffer-local geometry and
apply a uniform transform.

Shale already implements precisely that operation for retained close
snapshots in `src/surface.c`:

1. walk every buffer below a source root;
2. retain the underlying `wlr_buffer` in a compositor-owned scene buffer;
3. store each buffer's position relative to one origin and its committed size;
4. for an animated target box, scale both relative position and destination
   dimensions;
5. position the snapshot tree at the transformed outer origin.

That path is safer than `animation_apply_box()`, which resizes only the root
xdg-toplevel content and intentionally restores natural sizing for children.
The close snapshot implementation is therefore the prototype result, not just
an analogy.

### Decision

Extract a reusable retained visual primitive from close snapshots. Overview
creates one visual per card and applies a uniform scale based on the source
outer box. It must preserve buffer transforms, source boxes, opacity, color
metadata, and retained buffer references.

Do not reparent and resize the live toplevel scene. Mango's overview does that
through its normal client resize path, which is coherent within Mango's model
but would cause client configures and fight Shale's BSP/floating/fullscreen
state. Shale's previews are compositor-owned mirrors.

Committed popup geometry is frozen in a captured visual until a refresh. This
is acceptable. Rebuilding immediately on every popup commit is unnecessary;
coalesce capture refresh to an output frame.

### Remaining validation

- Add a synthetic scene-tree unit/visual fixture with a root and offset child
  buffers at 0.25x/0.5x/1.0x.
- Confirm opaque regions and SceneFX corner state behave under destination
  scaling.
- Bound captured buffers per card dynamically; the close animation's current
  fixed 16-buffer array is not an acceptable overview limit.

## Q2: switch-mode modifier release

### Finding

`src/input.c` derives `released` from every keyboard event and calls modal
handlers before normal bindings and client forwarding. `src/keybind.c` already
supports release chords with the `@` prefix and stops repeat on release.

No new protocol or backend plumbing is needed. The overview controller needs a
modal `handle_key(server, modifiers, keysym, released)` call ahead of
EasyMotion/bindings and a release keysym captured when switch mode opens.

### Decision

Hold-modifier switch mode is feasible in v1. It should track the physical
release keysym (`Super_L`, `Alt_L`, or a configured equivalent), not infer
completion merely from the modifier mask, because masks may already exclude the
released key on that event.

The controller must also remember which key presses were forwarded before the
modal started so their releases can still be forwarded consistently, following
the existing `forwarded_keycodes` discipline.

## Q3: live previews and frame callbacks

### Finding

EasyMotion is not a Wayland input-grab object. It is compositor-side routing:
its handler consumes key events while active, and its overlay is added to
`SHALE_FX_UI`. It does not disable toplevel scene trees, suppress output frames,
or interfere with `wl_surface.frame` dispatch. Pointer focus may be cleared for
other interactive grabs, but frame callback eligibility is based on scene/output
visibility, not keyboard focus.

Therefore the modal itself does not stall visible clients. A retained preview
will still be static unless Shale refreshes its mirrored buffer when the source
surface commits.

### Decision

Separate two promises:

- Hidden desktops use last-committed retained content and are never forced to
  repaint.
- Visible source windows remain frame-callback eligible, and their card mirrors
  refresh from commits at most once per output frame.

The second remains a SHOULD until a screencopy smoke with an animating client
proves that refresh logic end to end. Failure does not block the first usable
overview, but must be documented rather than called live.

## Q4: fullscreen windows

### Finding

Shale reparents fullscreen toplevel scene trees to `SHALE_FX_FULLSCREEN`, but
the `shale_toplevel` and its `scene_tree` remain ordinary objects. A buffer walk
is independent of that parent. Capturing it does not require a state change.

### Decision

Capture fullscreen like any other eligible toplevel. Overview never implicitly
changes fullscreen state. Once a card visual is complete, the ordinary source
tree may be covered by the dim backdrop or temporarily disabled to prevent a
duplicate; it is restored before action dispatch and remains fullscreen.

## Prior-art findings

### Hymission

Current Hymission is the closest behavioral reference. It has explicit
open/close/toggle operations, current-workspace/all-workspace scopes, grid and
natural solvers, selection expansion, release-to-commit switch sessions,
multi-monitor handling, gestures, and a pure layout demo/stress harness.

What Shale should adopt:

- explicit idempotent controller operations;
- pure solver binaries/tests, including randomized worst-case fixtures;
- separate collection scope from layout engine;
- coalesced hover/selection relayout;
- stable selection across rebuilds;
- a state machine that treats opening/closing as real states.

What Shale should not adopt in v1: its much larger workspace strip, gestures,
selected-card push-away tuning, Niri mode, close buttons, and all-monitor
behavior. Those obscure the smaller focused-monitor acceptance boundary.

Reference: <https://github.com/gfhdhytghd/hymission>

### skippy-xd

skippy-xd separates switch, expose, and paging metaphors; filters current/all
desktops; retains window pixmaps for rapid activation; and offers pointer
actions without requiring persistent compositor chrome.

Shale adopts the key distinction between expose mosaic and switch filmstrip,
plus current-desktop/current-app filters and middle-click close. It does not
copy X11 polling, FIFO, window-pixmap, or pointer-warp behavior.

Reference: <https://github.com/richardgv/skippy-xd>

### Mango

The pinned Mango tree provides a compact C/SceneFX reference. Its overview
sorts cards by area, searches a maximum common scale, packs non-overlapping
rectangles, recenters rows, supports jump hints, left-click focus, right-click
close, hot corners, and a centered alternate layout.

Shale should reuse the concepts of aspect-preserving common-scale search,
deterministic packing, and a geometry-only test seam. It should not call its
normal client resize function for preview cards: Shale's no-configure
requirement and hidden-desktop support favor retained mirrors.

Local reference: `sources/mango/src/layout/overview.c` and
`sources/mango/docs/window-management/overview.md`.

### KWin ExpoLayout

KWin's shared ExpoLayout is used by multiple overview/present-window effects.
Its public design discussion treats layout quality as a multi-objective problem:
large previews and good space utilization are not enough if spatial order and
movement become surprising.

Shale's natural solver should therefore score scale, occupied area, movement
from source center, and x/y order inversions. Grid remains the deterministic
fallback.

Reference: <https://invent.kde.org/plasma/kwin/-/issues/189>

### GNOME Shell

GNOME treats the overview as a shell-wide workspace/window/application mode.
Its live current-workspace thumbnails and workspace navigation validate the
section model, but its app grid, dash, search, and dynamic-workspace policy are
outside Shale's deliberately smaller compositor scope.

Reference: <https://help.gnome.org/gnome-help/shell-introduction.html>

### Niri

Niri zooms whole workspaces rather than repacking independent cards. Its useful
layering rule is explicit: background/bottom layers participate in the zoom,
while top/overlay layers remain above the overview. It also demonstrates that
dragging and gestures are valuable after the core overview is stable.

Shale v1 keeps its own UI and lock layers above cards and excludes layer-shell
surfaces from card collection. Workspace-scale navigation and drag/drop remain
follow-ons.

Reference: <https://github.com/niri-wm/niri/blob/main/docs/wiki/Overview.md>

## Recommended implementation slices

1. Pure card/section solver with grid and filmstrip modes, invariants, fixtures,
   and randomized tests.
2. Reusable retained visual extracted from close snapshots, with multi-buffer
   scaling tests.
3. Controller state plus `overview` IPC parsing, no rendering yet beyond a dim
   overlay and debug target boxes.
4. Card renderer, jump labels, pointer hit testing, and internal IPC focus/close.
5. Switch history order and modifier-release commit.
6. Natural solver and fallback scoring.
7. Visible-source refresh smoke, teardown stress, performance capture, and
   release documentation.

This ordering preserves NFR-4 at every slice and makes renderer bugs separable
from geometry, collection, and input bugs.

