> Reference only. Current scope, implementation status, debt, and gates are maintained in [MASTER.md](../MASTER.md).

# Architecture (v2, scenefx-based)

Everything lives in one process. The compositor owns the tree, the input
grabs, the render loop, and the IPC socket. External programs affect
shale exclusively through `shalec`-shaped IPC commands, exactly as
specified in `.wiki/reference/ipc.md`.

## Foundation: what we don't write

| Component | Provider | What it gives us |
|---|---|---|
| Session/DRM/KMS, input (libinput), xkbcommon, output management, most Wayland protocol implementations | wlroots | ~50k lines shale doesn't write. |
| Scene graph, damage tracking, output layout integration, direct scanout | scenefx (`fx_scene`, drop-in `wlr_scene` replacement) | Retained-mode compositing; shale mutates the tree, scenefx repaints. |
| Blur (dual-kawase), per-window SDF rounded corners | scenefx | Alpha-correct per-window effects, no hand-written shaders. |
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
  (`src/ipc/*.c`).
- `shalec`: thin CLI client.
- `shale-hkd`: sxhkdrc parsing and replay — removed in Phase 4a, superseded
  by the Lua config core's `bind()`.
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
texture plus per-window effect state (SDF corner radius, blur region)
applied through scenefx setters — see `.wiki/reference/ipc.md` §9.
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

- **scene sync** — after every BSP mutation, walk the tree and set scene
  node positions/sizes. No separate `tree_scene.c` was split out; this
  logic lives directly in `src/tree.c`'s relayout path and
  `src/surface.c`'s `shale_toplevel_apply_outer_box()`. Roughly the size
  of the old `render.c`'s geometry-sync code, none of its damage/shader
  logic.
- **rule-to-effect application** (`src/rule.c` + `src/ipc/dispatch.c`) —
  after every window map or rule change, read the effective
  opacity/corner/blur for that window and call scenefx setters on its
  buffer.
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
- **Scratchpad outside the tree.** See `.wiki/reference/ipc.md` §10. This is an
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
  Full command shape and JSON in `.wiki/reference/ipc.md` §11. Wallpaper assignment
  itself stays external (`.wiki/MASTER.md`); shale's job is only making sure the
  name a wallpaper spawner targets is identity-stable, not port-stable.

## Module map

This reflects the actual tree (`ls src/ src/ipc/`), not the v2 planning
sketch. The sketch called for a standalone `server.c` and `tree_scene.c`;
neither was split out — `main.c` kept session/seat/backend startup, and
scene sync lives directly in `tree.c`/`surface.c` (see "Writes are point
mutations" above). A standalone `util/` directory was never split out
either; logging/list/string helpers live alongside the modules that use
them.

```
src/
├── animation.c              # Animation interpolation math
├── animation_profile.c      # Runtime animation profile store
├── child.c                  # Child process spawn and reap helpers
├── config.c                 # Scoped config values and defaults
├── config_lua.c             # Lua parsing, staging, validation and apply
├── constraints.c            # Pointer constraint lifetime and activation
├── dnd.c                    # Drag icon and data-device drag state
├── drm_lease.c              # DRM lease protocol wiring
├── easymotion.c             # Node labels and modal action dispatch
├── fx.c                     # blur policy, scene geometry and blur telemetry
├── gestures.c               # Pointer gesture forwarding
├── history.c                # Process-global focus history
├── idle.c                   # Idle action timers and dim transitions
├── input.c                  # Input registration and keyboard policy
├── input_method.c           # IME grabs and popup placement
├── ipc.h                    # IPC wire commands, events and shared declarations
├── keybind.c                # Native bindings, chord and repeat state
├── layer.c                  # layer protocol lifetime, focus, layout and effects
├── log.c                    # Log sinks and rotation
├── log.h                    # Log sinks and rotation
├── main.c                   # process startup, signals and teardown
├── meson.build              # Shared library and compositor executable targets
├── mirror.c                 # Output mirror rendering and lifetime
├── monitor.c                # Monitor/desktop graph and migration
├── monitor_profile.c        # Pending monitor identity profiles
├── move_chord.c             # Keyboard window move/resize mode
├── output.c                 # output lifetime, mode transactions, power, frame rendering and telemetry
├── output_management.c      # Output-management protocol adapter
├── overview.c               # modal UI, capture, actions, layout placement and animations
├── overview_layout.c        # Pure overview placement algorithms
├── overview_layout.h        # Pure overview placement algorithms
├── pacing.c                 # FIFO and commit-timing protocol queues
├── protocols.c              # protocol globals and assorted state refresh
├── rule.c                   # Rule storage and match options
├── scene_effects.c          # Scene-buffer crop, corner and opacity adapter
├── scratchpad.c             # Scratchpad membership, launch queue and visibility
├── seat.c                   # keyboard focus, pointer dispatch and interactive grabs
├── session_environment.c    # Session environment import
├── session_lock.c           # Session lock lifetime and secure output scenes
├── shale.h                  # global server, all subsystem structs and APIs
├── surface.c                # xdg lifetime, effects, snapshots, animation, capture and shell state
├── syncobj.c                # Explicit-sync buffer lifetime tracking
├── tablet.c                 # Tablet-v2 input tools and pads
├── text_input.c             # Text-input focus and IME bridge
├── toplevel_drag.c          # Native toplevel drag state
├── touch.c                  # Touch point routing and pointer fallback
├── transient_seat.c         # Transient seat devices, focus and cursor state
├── tree.c                   # BSP model, geometry, borders, focus and scene translation
├── window_state.c           # Window minimized/maximized/fullscreen state requests
├── workspace_group.c        # Role and workspace group state plus migration
├── workspace_protocol.c     # Workspace protocol publication
├── xwayland.c               # X11 toplevel adapter and Xwayland lifetime
└── ipc/
    ├── dispatch.c           # Command execution by subject
    ├── json_parse.c         # Private JSON parser declarations/implementation
    ├── json_parse.h         # Private JSON parser declarations/implementation
    ├── parse.c              # CLI token parsing by subject
    ├── query.c              # JSON queries and event serialization
    ├── selector.c           # Node/desktop/monitor selectors
    ├── server.c             # IPC socket transport
    ├── state.c              # State dump and restore
    └── subscribe.c          # Subscriptions, event fanout and reports

shalec/
├── main.c                   # Command-line IPC client
└── meson.build              # Client build and install target

.wiki/                       # Master record, references, research, evidence, archive
contrib/                     # Session/portal integration, configs, shell, capture helpers
```

**Removed in Phase 4a:** `contrib/sxhkdrc.example` and `shale-hkd/` (the
sxhkdrc replay daemon, `shale-hkd/main.c` + `expand.c`) are gone from the
tree, along with their three registered Meson tests (`shale-hkd:expand`,
`:load`, `:real_sxhkdrc`). `src/keybind.c`'s bind table is now populated
either directly over IPC (`wm --bind`) or by `config_lua.c`'s `bind()`,
both funneling through the same `shale_bindings_add()`/`_add_lua()` pair.

### Lua evaluation lifecycle (Phase 4 Stage 4a)

- A fresh LuaJIT `lua_State` is created for every load attempt (startup
  and every `SIGUSR1` reload) and closed again once that attempt finishes
  — there is no persistent VM held on `shale_server` between reloads.
- `bind()`/`rule()`/`config()`/`config_for()` never touch the live
  config/rule/bind stores while the script is evaluating; they append to a
  `struct shale_lua_pending` staging list instead. Only once the whole
  script returns from `lua_pcall` without error does
  `apply_pending()` clear prior Lua-owned state and commit the staged
  state in one pass — a mid-script error therefore leaves zero
  partially-applied state.
- Provenance: `shale_config_entry`/`shale_binding`/`shale_rule` each carry
  a `bool from_lua`. Anything set directly through `shalec` (IPC) is
  `from_lua == false` and survives a Lua reload untouched;
  `shale_config_clear_lua_owned()`/`shale_bindings_remove_lua_owned()`/
  `shale_rule_remove_lua_owned()` only ever remove `from_lua == true`
  entries.
- Startup load order: `$XDG_CONFIG_HOME/shale/init.lua` (or
  `~/.config/shale/init.lua`) → `/etc/xdg/shale/init.lua` → a compiled-in
  default `init.lua` string in `config_lua.c`. Each failure is logged to
  `WLR_ERROR` and falls through to the next; there is no meson `install()`
  target yet, so the `/etc/xdg` path only ever resolves on a system that
  ships one out of band.
- `SIGUSR1` reload only retries the user's own `init.lua` — no fallback to
  `/etc/xdg` or the built-in default, since those are strictly a
  first-load safety net. A parse/runtime error emits `config_reload_error`
  over IPC and logs to stderr; the live state is untouched.
- Crash isolation: every Lua evaluation runs inside `lua_pcall`, so a
  script error (or `error()` call) is a normal Lua error return, never a
  C-level panic into the compositor.

### Lua API additions (Phase 4 Stage 4b/4c/4d)

- `profile(name, opts)`: `animation_profile.c` now keeps a runtime,
  name-keyed store (`server->anim_profiles`) seeded from the six compiled-in
  definitions instead of a fixed enum table — every resolution path
  (toplevel animation, layer-shell open fade, `query -T --json`'s
  `effects.animation.profile`) looks a profile up by name through
  `shale_anim_profile_resolve_kind()`. `opts` has optional
  `open`/`show`/`hide`/`close`/`geometry` sub-tables; a field left out keeps
  whatever the merge base (this run's own earlier call for the same name,
  else the live store, else compiled `default`) already had, so overriding
  a built-in only needs to restate the kinds that actually change.
- `monitor(identity, opts)` / `config_for(identity, key, value)`:
  `monitor_profile.c` holds an identity-keyed (`<MAKE>:<MODEL>:<SERIAL>`,
  .wiki/reference/ipc.md §11) pending-profile store, entirely Lua-owned (wholesale
  cleared and rebuilt on every apply). `shale_monitor_profile_apply()` runs
  both right after a fresh connect (`src/output.c`) and once per
  already-connected monitor at the end of every Lua apply, so a declaration
  takes effect immediately if the identity is already live and again on
  every future reconnect regardless of port. `shale.monitors()` returns the
  currently connected identities as a plain string array.
- `autostart{...}`: staged like everything else during evaluation, but only
  ever copied into the persistent `server->autostart_commands` list from
  the very first Lua evaluation (`server->autostart_ran` gates this in
  `apply_pending()`) — main() calls `shale_autostart_run()` once, after
  `WAYLAND_DISPLAY` is set and the IPC socket is up, which is always before
  any `SIGUSR1` reload can occur.
- `idle{{timeout_ms = N, action = "dim" | "off" | "<command>"}, ...}`:
  `idle.c` re-arms a single `wl_event_source` timer sized to the gap
  between consecutive (ascending-sorted) entries, all measured from one
  shared last-activity instant. `shale_idle_notify_activity()` is called
  alongside every existing `wlr_idle_notifier_v1_notify_activity()` call
  site (`src/input.c`, `src/seat.c`) — Stage 4c only adds the
  timer/notification consumption, the `ext-idle-notify-v1` global and
  activity plumbing already existed. `"dim"` renders as a scene-wide
  `wlr_scene_rect` overlay sized to the union of connected monitors'
  rectangles, re-stacked below session-lock surfaces on every entry so it
  never fights `ext-session-lock-v1` for topmost. Its opacity interpolates
  with smoothstep over `idle.fade_duration_ms`, reversing from the current
  opacity on activity. `"off"` fades each enabled output to black before
  disabling it, then wakes those outputs on activity. Output-power protocol
  requests use the same per-output fade (`idle.power_fade_duration_ms`),
  covering lock surfaces as well; they retain external wake ownership.
  Every other action string
  spawns through the same `shale_spawn_command()` helper as `autostart{}`
  and scratchpad. `idle_state` (.wiki/reference/ipc.md §6) fires on every stage
  transition, including the return to `"active"`.
- `shale_spawn_command()` (`src/child.c`) is now the one fork/setsid/exec
  path shared by the `-s` startup command, scratchpad, `autostart{}`, and
  `idle{}`'s non-`"dim"` actions, replacing three near-identical inline
  copies.
- `role(name, opts)` / `group(name, members)`: `workspace_group.c` holds two
  identity/name-keyed stores — monitor roles (identity → name, missing-monitor
  policy, optional fallback role) and workspace groups (name → per-role desktop
  mapping) — both Lua-owned, wholesale cleared and rebuilt on every apply
  alongside `monitor_profile.c`'s store. `shale_monitor_unbind_output()`
  branches to park/collapse/move_to_fallback handling for any role-bound
  monitor before falling through to the original Phase 5 disconnect path;
  `server_new_output()` restores a collapsed role's desktops by identity on
  reconnect. A new `group` IPC subject (`.wiki/reference/ipc.md` §13) provides full
  parity with the Lua API.

There is no per-file KEEP/REWRITE/DROP table to point to beyond
`.wiki/archive/docs/audit.md`, which predates several of these modules
(`easymotion.c`, `animation.c`, `animation_profile.c`, `session_lock.c`,
`output_management.c`, `ipc/state.c`, `ipc/json_parse.c` are not
mentioned there) — treat `.wiki/archive/docs/audit.md` as the historical v1→v2
decision record, and this module map as current.

Reload semantic validation and rollback limits are tracked by TD-07 in
[MASTER.md](../MASTER.md); evaluation staging alone is not a full transaction.
