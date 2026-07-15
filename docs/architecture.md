# Architecture (v2, scenefx-based)

Everything lives in one process. The compositor owns the tree, the input
grabs, the render loop, and the IPC socket. External programs affect
shale exclusively through `shalec`-shaped IPC commands, exactly as
specified in `docs/ipc.md`.

## Foundation: what we don't write

| Component | Provider | What it gives us |
|---|---|---|
| Session/DRM/KMS, input (libinput), xkbcommon, output management, most Wayland protocol implementations | wlroots | ~50k lines shale doesn't write. |
| Scene graph, damage tracking, output layout integration, direct scanout | scenefx (`fx_scene`, drop-in `wlr_scene` replacement) | Retained-mode compositing; shale mutates the tree, scenefx repaints. |
| Blur (dual-kawase), drop shadows, per-window SDF rounded corners | scenefx | Alpha-correct per-window effects, no hand-written shaders. |
| Xwayland | wlroots xwayland | Wrapped by a thin toplevel-abstraction layer (`src/xwayland.c`) so the same tree/IPC/rule code handles xdg-shell and X11 clients. |
| Layer shell | wlr-layer-shell | Waybar, wallpaper, notifications, lock-screen layers with no shale-side protocol code beyond wiring layers to scene trees. |
| Screen capture | wlr-screencopy, ext-image-copy-capture | OBS, grim, slurp. |
| Output config | wlr-output-management | kanshi, wlr-randr; shale's `monitor` commands write through this. |
| Session lock | ext-session-lock-v1 | swaylock/hyprlock. |
| Idle | ext-idle-notify-v1 | swayidle-shape daemons. |

`scenefx` is pinned as a meson subproject, not vendored. It is pre-1.0
(0.4.x as of this writing) but stable enough to build against — SwayFX and
mwc ship on it. Expect version bumps during shale development; update
deliberately, not automatically.

## What shale actually owns

- The BSP tree: nodes, splits, ratios, insertion modes, focus history,
  receptacles, void spaces, count-split, monocle policy (`src/tree.c`).
- The per-monitor/per-desktop graph: monitor ring, desktop rings, hot-plug
  migration (`src/monitor.c`).
- IPC: socket server, command dispatch, event stream, to the frozen spec
  (`src/ipc_*.c`).
- `shalec`: thin CLI client.
- `shale-hkd`: sxhkdrc parsing and replay.
- Rules: pattern matching and effect/placement application (`src/rule.c`).
- Scratchpad: the separate-list architecture (`src/scratchpad.c`).
- Config store: key/value with monitor/desktop scoping (`src/config.c`).

Everything in this list is render-backend agnostic except the small
tree-to-scene translation layer described below.

## Scene-graph structure

```
fx_scene (root), per output
├── background_layer_tree   # wlr-layer-shell background
├── bottom_layer_tree       # wlr-layer-shell bottom
├── tiling_tree              # BSP-tiled xdg-shell/Xwayland windows
│   ├── bsp_node_0
│   │   ├── bsp_node_2
│   │   │   ├── client_scene_buffer   (window A)
│   │   │   └── client_scene_buffer   (window B)
│   │   └── client_scene_buffer       (window C)
│   └── ...
├── floating_tree            # floating windows, layer-ordered within
├── fullscreen_tree          # fullscreen escapes into here
├── scratchpad_tree           # always the topmost managed group when visible
├── top_layer_tree           # wlr-layer-shell top (waybar)
├── overlay_layer_tree       # wlr-layer-shell overlay (notifications)
├── session_lock_tree        # ext-session-lock-v1 surface
├── drag_icon_tree           # drag-and-drop icons
└── cursor                   # hardware cursor plane where possible
```

Each `client_scene_buffer` is an `fx_scene_buffer` carrying the surface
texture plus per-window effect state (SDF corner radius, shadow region,
blur region) applied through scenefx setters — see `docs/ipc.md` §9.
scenefx composites: corners are genuinely transparent, so a floating
rounded window over another window shows the lower window through the
rounded corners with correct alpha, no punch-out, no manual clip-order
bookkeeping.

**Stacking order invariant:** layer-shell background/bottom, then tiled
windows, then floating windows (layer-ordered `below`/`normal`/`above`
within that group), then scratchpad windows as the topmost managed group
when visible, then layer-shell top/overlay, then session-lock, then drag
icons. This mirrors the real ordering already validated in the v1 tree
(`shale_scene_restack`) and is reasserted on focus change, relayout,
state/layer change, layer-shell commit/map/unmap, session-lock map, and
`node -A`.

## Writes are point mutations, not repaints

The scene graph is retained-mode. Focusing a node doesn't repaint — it
mutates the scene tree (update border color node, raise a floating window,
adjust z-index). scenefx recomputes damage from the mutations; the render
loop itself is scenefx's frame scheduler per output, not shale's.

What shale writes for rendering:

- **`tree_scene.c`** — after every BSP mutation, walk the tree and set
  scene node positions/sizes. Roughly the size of the old `render.c`'s
  geometry-sync code, none of its damage/shader logic.
- **rule-to-effect application** (`src/rule.c` + `src/ipc_exec.c`) — after
  every window map or rule change, read the effective opacity/corner/blur/
  shadow for that window and call scenefx setters on its buffer.
- **layer-shell wire-up** — on layer-surface commit, attach it to the
  correct layer tree.

Everything else — damage, presentation timing, GL context, effect
shaders — is scenefx and wlroots. `src/shaders/` does not exist in v2;
there is nothing for it to hold.

## BSP tree design notes (carried forward, not reinvented)

These are real design decisions already made and validated; documented
here so they're first-class architecture, not "landed ahead of schedule"
footnotes.

- **Receptacles vs. void spaces.** A receptacle is a placement slot the
  next matching window may consume. A void space is a deliberate empty
  region that stays empty until explicitly removed or explicitly focused
  before the next map. `node --split DIR COUNT` produces queued
  receptacle-shaped slots consumed in tree order.
- **Monocle full-surface policy.** `borderless_monocle` and
  `gapless_monocle` suppress border/gap; corner suppression for monocle
  (so a client like quickshell can occupy the whole allowable surface with
  square corners) is config-driven, not a hardcoded special case — the
  effective corner radius resolves through the same rule/config path as
  any other window, with monocle mode itself able to zero it.
- **Monocle stacking.** Entering or cycling monocle keeps the focused
  window on top; a documented reorder action changes which window is on
  the visible surface without changing tree shape.
- **Floating stacking policy.** Tiled windows first, then floating windows
  (respecting `layer=below/normal/above` within the group). Focusing a
  tiled window never places it above an existing floating window.
- **Scratchpad outside the tree.** See `docs/ipc.md` §10. This is an
  architectural decision, not a feature: it means toggling a scratchpad
  window is O(1) and can never be perturbed by a tree relayout.
- **Per-monitor rectangle is the source of truth for that monitor's
  layout.** No global layout-box union; each monitor's own rectangle
  drives its own tiling independently, which is what makes hot-plug and
  independent per-output resize correct.
- **Monitor identity is EDID-keyed, not connector-keyed.** A connector
  name (`DP-1`) identifies a port; an EDID make/model/serial identifies
  the physical screen. `shale_monitor` carries both. Position, mode,
  desktop ring, and scoped `config` targeted at an identity selector
  before that monitor is even connected are stored as a pending profile
  and applied automatically the moment a matching output binds — this is
  what makes "plug a known monitor into any port and get the right
  workspaces/position/gaps back" work without an external profile daemon.
  Full command shape and JSON in `docs/ipc.md` §11. Wallpaper assignment
  itself stays external (`SCOPE.md`); shale's job is only making sure the
  name a wallpaper spawner targets is identity-stable, not port-stable.

## Module map

```
src/
├── main.c            # wl_display, event loop, arg parsing, SIGCHLD reaping
├── server.c          # (new in v2) session, seat, backend startup — split out of main.c
├── output.c          # monitor lifecycle, fx_scene output binding
├── output_management.c # wlr-output-management protocol
├── input.c            # keyboard/pointer/touch wiring
├── seat.c             # focus, cursor, pointer_modifier drag move/resize
├── keybind.c          # (renamed from bindings.c) bind table, chord state
├── tree.c             # BSP nodes, splits, ratios, ops, receptacles, void, monocle
├── tree_scene.c        # (new) tree-to-fx_scene translator
├── monitor.c           # per-monitor/per-desktop graph, hot-plug
├── rule.c              # pattern matching, placement + effect application
├── surface.c           # xdg-shell surface handling
├── xwayland.c           # Xwayland toplevel abstraction
├── layer.c              # (new) wlr-layer-shell handling
├── scratchpad.c         # separate-list scratchpad
├── history.c            # focus history
├── child.c              # process-group tracking, SIGCHLD reaping
├── config.c             # key/value store, monitor/desktop scoping
├── shale.h
├── ipc/
│   ├── server.c        # socket server, framing
│   ├── parse.c         # subject/verb/args parser
│   ├── dispatch.c       # route to handler by subject (renamed exec.c)
│   ├── query.c          # tree/monitor/effects JSON output
│   ├── selector.c        # selector resolution
│   ├── subscribe.c       # event fan-out, terse + JSON
│   └── error.c           # (new) status/error text table
└── util/
    ├── log.c
    ├── list.c
    └── string.c

client/
└── shalec.c           # ~250-300 line client

hkd/
└── shale-hkd.c          # sxhkdrc replay daemon, chord/mode replay

docs/                    # this spec set
contrib/
├── shalerc.example
└── sxhkdrc.example
```

This is a light reshuffle of the real v1 tree (`src/ipc_exec.c` →
`src/ipc/dispatch.c`, `src/bindings.c` → `src/keybind.c`, new
`src/tree_scene.c`/`src/layer.c`/`src/server.c`), not a from-scratch
layout — see `docs/audit.md` for the exact per-file KEEP/REWRITE/DROP
mapping from the current tree into this one.
