> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/prd-overview-mission-control.md`. Claims below are preserved history.

# Overview / Mission Control product requirements

Status: connected-monitor Exposé, switcher, and workspace carousel implemented; physical-GPU visual validation pending
Restored and amended: 2026-09-11

This document restores the Overview PRD referenced by `SCOPE.md`, the roadmap,
and `docs/execution-plan-2026-07-27.md` but missing from the repository. It
incorporates the decisions already recorded there plus the rendering-spike
results in `docs/overview-spike.md`.

## Product statement

Shale provides a compositor-native modal view for finding and acting on open
windows without destroying the BSP layout. Expose mode shows every eligible
window across connected monitors and their desktop rings as non-overlapping
previews on the owning monitor. Switch mode provides a separate compact
filmstrip for hold-modifier window cycling. Workspace mode provides an
aspect-correct carousel of every connected desktop, including empty desktops.
All modes are keyboard- and pointer-operable and leave the underlying tree and
client geometry untouched.

The feature is built into Shale. It is not a plugin, external screenshot tool,
or compositor-side application launcher.

## Goals

- Make roughly 30 windows understandable and selectable in under 100 ms.
- Preserve desktop grouping so a window's location remains legible.
- Preserve window aspect ratio and multi-surface composition.
- Offer direct jump keys, spatial keyboard navigation, and pointer selection.
- Keep expose and Alt-Tab-style switching as distinct layouts.
- Reuse Shale's SceneFX layers, animation engine, modal-input pattern, and
  internal IPC dispatch path.
- Return to exactly the pre-overview compositor state on cancel or selection.

## Non-goals for v1

- An application launcher, search provider, dock, or permanent widget.
- Creating or removing desktops in the overview.
- Scratchpad previews.
- Touchpad gestures.
- Parked or collapsed workspace-group roles without a connected output.
- Forcing hidden-workspace clients to render new frames.
- A new shader, Wayland protocol, or extension/plugin ABI.
- Drag-and-drop window movement. The IPC action exists in v1; direct dragging
  is a follow-up after selection and teardown are proven.

## Terminology

- **Preview:** compositor-owned retained scene buffers representing one
  toplevel, including its subsurfaces and committed popups.
- **Section:** the previews belonging to one desktop on its owning monitor.
- **Expose mode:** a non-overlapping, sectioned mosaic of eligible windows.
- **Switch mode:** a centered horizontal filmstrip ordered for rapid cycling.
- **Selected preview:** the keyboard/switch target. Hover may optionally track
  it, but hover is not selection by definition.
- **Commit:** leave overview and run the configured action for the selection.

## Functional requirements

### Entry, exit, and state

- FR-S1: `overview open`, `overview close`, and `overview toggle` are
  idempotent state-machine operations.
- FR-S2: The state machine is `hidden -> opening -> active -> closing ->
  hidden`; repeated input during transitions must not create a second overlay.
- FR-S3: Escape cancels without changing focus, desktop, tree membership,
  floating geometry, fullscreen state, or stacking.
- FR-S4: Selecting a window closes the overlay, then dispatches its action
  through `ipc_parse()` and `ipc_exec()`.
- FR-S5: An empty eligible set returns an execution error for window modes;
  workspace mode remains valid because empty desktops are selectable objects.
- FR-S6: Opening while EasyMotion or an interactive move/resize is active is
  rejected. Session lock always wins and tears down overview.

### Window collection and scope

- FR-C1: Exposé collects normal tiled, pseudo-tiled, floating, and fullscreen
  toplevels owned by every desktop on every connected monitor.
- FR-C2: Hidden flags exclude a window. Scratchpad, layer-shell, session-lock,
  unmanaged override-redirect, and popup-only surfaces are excluded as cards.
- FR-C3: `all-desktops` is the expose default and groups cards by desktop ring
  order. Empty desktops are omitted.
- FR-C4: `current-desktop` limits collection to the active desktop of each
  connected monitor.
- FR-C5: `current-app` limits collection to the focused toplevel's app ID/class.
- FR-C6: The initial selection is the focused toplevel when eligible; otherwise
  it is the first card in visual order.
- FR-C7: Switch order begins with focus history, then appends eligible windows
  absent from history in stable desktop/tree/stack order.

### Preview fidelity

- FR-P1: Previews preserve the committed aspect ratio.
- FR-P2: Every buffer in a toplevel subtree is scaled and repositioned by the
  same transform about the toplevel origin. The root surface, subsurfaces, and
  committed popups appear as one coherent image.
- FR-P3: Preview creation must not send client configure events or mutate live
  BSP/floating/fullscreen geometry.
- FR-P4: Hidden-desktop previews use retained last-committed buffers. Visible
  previews should refresh when their source commits, but refresh is allowed to
  coalesce to one update per output frame.
- FR-P5: A popup that commits or repositions while overview is active updates
  on the next coalesced preview refresh. Until then, its captured geometry is
  intentionally frozen.
- FR-P6: Fullscreen is presentation state, not overview state. A fullscreen
  client is captured like any other card and remains fullscreen after exit.
- FR-P7: Preview corners, opacity, and optional shadow use existing SceneFX
  nodes/setters. No preview-specific shader is permitted.
- FR-P8: Overview owns strong references to captured `wlr_buffer` objects until
  teardown or replacement.

### Layouts

- FR-L1: Expose and switch are separate layouts, not input modes sharing one
  geometry.
- FR-L2: Expose `grid` searches row counts and maximizes usable preview area
  while preserving aspect ratios and configured gaps.
- FR-L3: Expose `natural` starts from source centers, removes overlap, and
  minimizes movement and spatial inversions. It may fall back to grid when it
  cannot satisfy bounds/minimum-size invariants.
- FR-L4: All-desktop expose reserves one section per non-empty desktop, ordered
  by the monitor's desktop ring. A section never overlaps another section.
- FR-L5: Switch uses one centered filmstrip, scales all cards to fit, and may
  show only the nearest subset when the minimum preview size would otherwise be
  violated.
- FR-L6: Every layout is a pure geometry operation over immutable inputs and is
  testable without a Wayland backend or renderer.
- FR-L7: Solver invariants are: within monitor bounds, no overlap including
  configured gaps, positive dimensions, preserved aspect ratio within integer
  rounding tolerance, stable output for identical input, and selected ID
  retained when the eligible set still contains it.

### Interaction

- FR-I1: Jump labels select a card using the same configurable alphabet and
  Cairo/Pango rendering approach as EasyMotion. More windows than single-key
  labels may use deterministic multi-key prefixes.
- FR-I2: Arrow keys move selection spatially. Enter commits. Escape cancels.
- FR-I3: In switch mode, repeated forward/reverse invocations cycle with
  wraparound; releasing the configured modifier commits and closes.
- FR-I4: Left click commits the hovered card.
- FR-I5: Middle click requests a graceful close through `node -c` and rebuilds
  the eligible set. It adds no close-button chrome.
- FR-I6: Right click is reserved for future context/drag behavior and does
  nothing in v1.
- FR-I7: The pointer is not warped on entry or exit.
- FR-I8: All focus, close, and move-to-desktop actions use internal IPC rather
  than bespoke tree mutation.

### Appearance and animation

- FR-A1: The overview overlay lives in `SHALE_FX_UI`, below session lock and
  above ordinary windows/layers, and reasserts that placement when necessary.
- FR-A2: A monitor-sized dim rectangle is required. Backdrop blur is optional
  and uses SceneFX's existing blur node.
- FR-A3: Opening and closing use the built-in `skippy` animation profile by
  default. Reduced-motion is expressible with profile `none` or duration zero.
- FR-A4: Selected/hovered indication is a border/scale treatment derived from
  ordinary SceneFX/scene rectangles, not custom chrome.
- FR-A5: Desktop labels are minimal text attached to sections. They are part of
  the modal overlay, not persistent compositor widgets.

## Configuration

The initial key set is deliberately small. Geometry tuning beyond these keys
belongs behind solver evidence rather than being exposed speculatively.

| Key | Type | Default | Values / meaning |
| --- | --- | --- | --- |
| `overview.mode` | enum | `expose` | `expose`, `switch`, `workspaces` |
| `overview.filter` | enum | `all-desktops` | `all-desktops`, `current-desktop`, `current-app` |
| `overview.layout` | enum | `natural` | `grid`, `natural` |
| `overview.action` | string | `node -f {}` | Internal IPC action template |
| `overview.animation` | profile | `skippy` | Named animation profile |
| `overview.keys` | string | inherit EasyMotion | Jump-label alphabet |
| `overview.outer_gap` | integer px | `32` | Monitor-edge inset |
| `overview.inner_gap` | integer px | `20` | Card gap |
| `overview.section_gap` | integer px | `32` | Gap between desktop sections |
| `overview.section_label_height` | integer px | `24` | Reserved label band |
| `overview.min_preview_short_edge` | integer px | `48` | Readability floor |
| `overview.max_preview_scale` | number | `1.0` | Prevent or permit upscaling |
| `overview.dim_color` | color | `#000000A0` | Backdrop dim |
| `overview.blur` | boolean | `false` | SceneFX backdrop blur |
| `overview.focus_follows_mouse` | boolean | `true` | Hover tracks selection |
| `overview.switch_release_key` | keysym | `Super_L` | Release-to-commit key |

Configuration is desktop/monitor/role scope-aware except the release keysym,
which is read at modal entry and then frozen for that session.

## IPC contract

The exact flag table belongs in `docs/ipc.md`. Required semantic operations:

```text
shalec overview [toggle|open|close]
    [--mode expose|switch|workspaces]
    [--filter all-desktops|current-desktop|current-app]
    [--layout grid|natural]
    [--reverse]
    [--action "node -f {}"]
```

`toggle` is the default verb. `--reverse` is switch-only. Opening with options
freezes the resolved options for the modal session. A later `open` with the same
options is a no-op; with different options it rebuilds in place.

Events:

- `overview_state <open|closed> <mode> <filter>`
- `overview_selection <node-id>`

JSON events contain the same fields with normal protocol versioning rules.

## Architecture constraints

- The production preview path generalizes the retained-buffer capture and
  per-buffer proportional transform already used by close snapshots in
  `src/surface.c`. Shared mechanics must be factored, not copied a third time.
- The solver is renderer-independent and owns no scene nodes.
- The controller owns modal state, collection, selection, IPC actions, and
  teardown; the renderer owns only overlay scene objects and buffer references.
- Source toplevel trees remain in their ordinary parents and are never resized
  for overview. They may be visually covered or temporarily disabled only when
  a matching captured preview is ready.
- Teardown is one idempotent function that destroys all overlay trees, drops
  every retained buffer, clears selection/grab state, and schedules damage.
- Layout is precomputed when the eligible window set or source geometry changes;
  activation may reuse that model but captures current buffers at open.

## Non-functional requirements

- NFR-1: Median keypress-to-interactive time under 50 ms and worst-case target
  under 100 ms for 30 ordinary windows on the reference system.
- NFR-2: No client configure is caused by opening, navigating, or closing.
- NFR-3: Repeated open/close for 1,000 cycles has no retained buffers, scene
  nodes, timers, or heap allocations left behind.
- NFR-4: With overview never opened, existing behavior and contract tests are
  unchanged.
- NFR-5: Layout computation for 100 randomized cards terminates deterministically
  and satisfies FR-L7.
- NFR-6: Session lock preempts overview without one frame of overview content
  above the lock surface.

## Acceptance criteria

- AC-1: Expose spans connected monitors and shows every eligible desktop ring
  as ordered, non-overlapping sections on its owning monitor.
- AC-2: Grid output satisfies every FR-L7 invariant for fixtures and randomized
  inputs.
- AC-3: Natural output satisfies invariants or explicitly falls back to grid.
- AC-4: Root surface plus at least two offset subsurfaces retain relative
  geometry at 0.25x, 0.5x, and 1.0x preview scales.
- AC-5: Opening and closing causes zero xdg-toplevel configures.
- AC-6: Hidden-desktop cards display their last committed contents.
- AC-7: A visible animated client continues updating its preview while open.
- AC-8: Tiled, floating, pseudo-tiled, and fullscreen windows select and restore
  without state mutation.
- AC-9: Jump key, arrows+Enter, and left click all focus through IPC.
- AC-10: Middle click closes through IPC and the layout closes the resulting gap.
- AC-11: Switch mode cycles forward/reverse and commits on modifier release.
- AC-12: Current-desktop and current-app filters include exactly the intended
  windows.
- AC-13: Escape, session lock, output removal, and source-window destruction all
  tear down safely.
- AC-14: Existing test suites pass unchanged when overview is not entered.
- AC-15: Empty input fails without allocating an overlay.
- AC-16: The 1,000-cycle teardown test and performance target pass.
- AC-17: Workspace mode renders every connected desktop, including empty ones,
  and keyboard or pointer activation switches the owning monitor to it.
- AC-18: Preview content, shadow, and selection chrome retain matching scaled
  corner radii for the complete transition.

## Follow-on phases

- Optional inclusion of parked and collapsed workspace-group roles on a
  connected monitor.
- Four-finger open/close and three-finger section navigation.
- Drag/drop between existing desktops, then create/remove desktop affordances.
- Scratchpad previews.
- Optional forced live rendering for hidden desktops only if a real use case
  justifies the power and protocol cost.
