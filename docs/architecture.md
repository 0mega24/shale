> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Architecture (scenefx-based)

Everything lives in one process. The compositor owns the tree, the input
grabs, the render loop, and the IPC socket. External programs affect
shale exclusively through `shalec`-shaped IPC commands, exactly as
specified in `docs/ipc.md`.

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
- Rules: pattern matching and effect/placement application (`src/rule.c`).
- Scratchpad: the separate-list architecture (`src/scratchpad.c`).
- Config store: key/value with monitor/desktop scoping (`src/config.c`).

Everything in this list is render-backend agnostic except the small
tree-to-scene translation layer described below.

## The core library

`src/core/` is the window model of [stage 6](roadmap.md#stages): screens, workspaces, sections,
windows and split trees. The compositor does not use it yet. It has no wlroots, SceneFX, wayland or
Lua, so its tests need no session.

- `src/core/model.h` is the header for users of the library, `src/core/internal.h` for its own files.
- Flat tables hold what is stored. A record names another one by a checked id, never by a pointer.
- `shale_arrangement_resolve()` calculates where everything is from the tables. No stored fact says
  where a section is now, so an unplug changes one flag, and a replug gives the old picture back.
- `shale_model_configure()` takes the config lines, at the start and on a reload. A section is found again
  by its key, so a config that did not change moves nothing. A screen that no line lists is blank until
  the user opens a workspace there. When only such screens are connected, they get all sections.
- Limits: 65,536 rows for each table, names of 63 bytes, identities of 255 bytes, 4 screens in the
  list of a section. A command that would pass a limit is refused.

## State records

`src/events/` holds what shale tells others about its state: one record for each screen, workspace,
section and window, one for the focus and one for the session (`records.h`), in the words of the [roadmap](roadmap.md). A window has an `id` for its
whole life, and shale never uses one again in the same run. The node id changes when a window goes
through the scratchpad.

- Code that changes something in a record calls `shale_events_mark()` for a screen, a workspace, a section,
  the focus or the session, or `shale_events_mark_window()`. When a section goes to another screen, the compare step
  gives its windows the new screen. A mark costs nothing more until the turn of the event loop
  ends.
- Then `compare.c` compares the marked kinds and the marked windows with their last records, once, and
  sends what changed: `monitor_geometry`, and one patch to each client of the [stream](stream.md).
- Before that it brings along what follows a window: the state that its client and the bars see, popups,
  the input-method popup, a drag, the focus of a transient seat and the idle inhibitors. No frame does this
  work, so a change that these follow needs a mark too.
- Each record has the revision of the turn that changed it last. A patch is all records that are newer than
  what the client has, plus the ids that it knows and that are gone. There is no queue: `stream.c` keeps at
  most one unsent message, one answer to a command and the list of known ids for each client. A command runs at
  once, and its answer gets the revision when the turn ends. Until the answer is out, shale does not read from
  that client. `messages.c` writes the JSON.
- Last, `end_turn()` calls the hooks of the config with what changed. Their own changes are compared and sent at
  once, as one more turn that calls no hook. Without a hook this costs one look at an empty list.
- With `SHALE_CHECK_MODEL=1` it compares everything after each turn, and aborts when something changed
  that nobody marked, or when a follower is not where it belongs. The log names the record and the field.
- A new field needs a line in the struct, a line in its field table, and a mark where it changes.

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
├── modal                    # overview
├── session_lock_tree        # ext-session-lock-v1 surface
├── drag_icon_tree           # drag-and-drop icons
└── cursor                   # hardware cursor plane where possible
```

Each `client_scene_buffer` is an `fx_scene_buffer` carrying the surface
texture plus per-window effect state (SDF corner radius, blur region)
applied through scenefx setters — see `docs/ipc.md` §9.
scenefx composites: corners are genuinely transparent, so a floating
rounded window over another window shows the lower window through the
rounded corners with correct alpha, no punch-out, no manual clip-order
bookkeeping.

**Stacking order invariant:** layer-shell background/bottom, then tiled
windows, then floating windows (layer-ordered `below`/`normal`/`above`
within that group), then scratchpad windows as the topmost managed group
when visible, then layer-shell top/overlay, then the overview,
then session-lock, then drag icons. `shale_scene_restack` enforces this order. It is reasserted on focus
change, relayout, state/layer change, layer-shell commit/map/unmap,
session-lock map, and `node -A`.

Xwayland sends a click to the top X window at that point, so X must have the
same order. SceneFX's own X restack is off, because it orders only windows that
overlap inside a damaged region. `shale_xwayland_restack` compares the scene with
the X stack once after each event that changes the order or the visible windows,
and moves only the windows that are out of place.

X reads moves and restacks from the socket of the xwm, and clicks from the Wayland socket, in no fixed
order. After each change shale sends the xwm an event of its own; when it comes back, X has done
the change. A press for an X11 window that comes before that waits in shale, with the motions,
buttons, scrolls and keys after it (`shale_xwayland_hold_press`). Shale itself never waits. If X
hangs, all of it goes out when the pointer or the keyboard leaves the window, or after 2 s. If the window
or X goes away, it is dropped.

## Writes are point mutations, not repaints

The scene graph is retained-mode. Focusing a node doesn't repaint — it
mutates the scene tree (update border color node, raise a floating window,
adjust z-index). scenefx recomputes damage from the mutations; the render
loop itself is scenefx's frame scheduler per output, not shale's.

A scene in which nothing changes draws no frame. Even a raise to the place that a node already has makes
damage, and the damage makes the next frame, so do no such write in `output_frame`. A mirror has no
scene: `mirror_stale` says that it must draw. The random walk checks this (`check_rest`).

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
shaders — is scenefx and wlroots. `src/shaders/` does not exist;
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
  itself stays external (the project roadmap (docs/roadmap.md)); shale's job is only making sure the
  name a wallpaper spawner targets is identity-stable, not port-stable.

## Module map

This reflects the actual tree (`ls src/ src/ipc/`), not the earlier
design sketch. The sketch called for a standalone `server.c` and `tree_scene.c`;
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
├── constraints.c            # Pointer constraint lifetime and activation
├── dnd.c                    # Drag icon and data-device drag state
├── drm_lease.c              # DRM lease protocol wiring
├── fx.c                     # blur policy, scene geometry and blur telemetry
├── geometry.h               # Inline integer and double clamp helpers
├── gestures.c               # Pointer gesture forwarding
├── history.c                # Focus history of the server
├── idle.c                   # Idle action timers and dim transitions
├── input.c                  # Input registration and keyboard policy
├── input_devices.c          # The settings of each input device (libinput)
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
├── tree_effects.c           # Border rules and Motif hint precedence
├── tree_floating.c          # Floating box fitting, default placement and outer-box apply
├── tree_layout.c            # Corner rect geometry for borders and rounded corners
├── tree_presel.c            # Preselection receptacle split and collapse
├── window_state.c           # Window minimized/maximized/fullscreen state requests
├── workspace_group.c        # Role and workspace group state plus migration
├── workspace_protocol.c     # Workspace protocol publication
├── xwayland.c               # X11 toplevel adapter and Xwayland lifetime
├── events/                  # state records, compared at the end of an event-loop turn
│   ├── compare.c
│   ├── events.h             # what these files share
│   ├── listen.c             # a socket in the runtime folder, also for ipc/server.c
│   ├── messages.c           # records as JSON
│   ├── records.c, records.h
│   ├── session.c            # the nested parts of the session object
│   └── stream.c             # the clients of the stream
├── config/                  # init.lua: load, staged items, apply
│   ├── lua_api.c            # config(), profile(), autostart(), idle() and the table of all calls
│   ├── lua_apply.c          # checks of the whole file, then the commit to the live stores
│   ├── lua_bind.c           # bind() and rule()
│   ├── lua_errors.c         # error reports, one item at a time
│   ├── lua_hooks.c          # on() and shale.get()
│   ├── lua_internal.h       # what these files share
│   ├── lua_load.c           # the Lua state, startup, reload and --check-config
│   ├── lua_modules.c        # require(), dofile() and plugin()
│   ├── lua_screen.c         # monitor(), role() and group()
│   └── lua_values.c         # checks of Lua values
└── ipc/
    ├── dispatch.c           # Command execution by subject
    ├── names.c              # Name/value tables for IPC enums
    ├── parse.c              # CLI token parsing by subject
    ├── query.c              # JSON queries and event serialization
    ├── selector.c           # Node/desktop/monitor selectors
    ├── server.c             # IPC socket transport
    ├── socket_path.h        # Default IPC socket location, shared with shalec
    ├── state.c              # State dump and restore
    ├── strbuf.c             # Growable string buffer and UTF-8 checks
    ├── strbuf.h             # Growable string buffer and JSON string writer
    ├── subscribe.c          # Subscriptions, event fanout and reports
    └── wire.h               # IPC wire limits and byte order

shalec/
├── main.c                   # Command-line IPC client
└── meson.build              # Client build and install target

contrib/                     # Session/portal integration and the reference config
```

Key bindings: `src/keybind.c`'s bind table is populated either directly over IPC
(`wm --bind`) or by the `bind()` of `config/lua_bind.c`, both funneling through the same
`shale_bindings_add()`/`_add_lua()` pair.

### Lua evaluation lifecycle

- A fresh LuaJIT `lua_State` is created for every load attempt (startup
  and every `SIGUSR1` reload). The state of an applied load stays in `server->lua_applied` with its
  items, for the functions that `bind()` and `on()` got (`config/lua_calls.c`, `config/lua_hooks.c`), and ends when the next load is applied. A failed
  attempt ends its own state and leaves the old one.
- `bind()`/`rule()`/`config()`/`config_for()` never touch the live
  config/rule/bind stores while the script is evaluating; they append to a
  `struct shale_lua_pending` staging list instead. Each API call runs in its own
  `lua_pcall` (`l_api`): an error in it is reported and only that item is skipped.
  After the script ends, `shale_lua_resolve_pending()` stages the last value of skipped
  items and does the checks that need the whole file. Then `shale_lua_apply_pending()` compares
  the items with `server->lua_applied`, those of the last load, and applies the differences: a line
  that did not change touches nothing, so an IPC value, a key chain, a held repeat and the idle time
  stay. The new items then take the place of `server->lua_applied`.
- Provenance: `shale_config_entry`/`shale_binding`/`shale_rule` each carry
  a `bool from_lua`. Anything set directly through `shalec` (IPC) is
  `from_lua == false`. A reload never removes it, and only a new or changed line of the file
  replaces it.
- Startup load order: `$XDG_CONFIG_HOME/shale/init.lua` (or
  `~/.config/shale/init.lua`) → `/etc/xdg/shale/init.lua` → a compiled-in
  default `init.lua` string in `config/lua_load.c`. Errors are logged and kept in
  `server->config_errors` (`wm -d`). The built-in string runs when no file exists, when the load hit
  the deadline or ran out of memory, and when it staged no bind; there is no meson `install()`
  target yet, so the `/etc/xdg` path only ever resolves on a system that
  ships one out of band.
- `SIGUSR1` reload only retries the user's own `init.lua` — no fallback to
  `/etc/xdg`, since that is strictly a first-load safety net. The built-in binds are added when the
  load staged none. `server->lua_applied` keeps the source of each module too; a
  reload runs it when the file does not load. A reload with errors emits one `config_reload_error`; an
  error in `init.lua` itself leaves the live state untouched.
- Crash isolation: every Lua evaluation runs inside `lua_pcall`, so a
  script error (or `error()` call) is a normal Lua error return, never a
  C-level panic into the compositor.

### Lua API

- `profile(name, opts)`: `animation_profile.c` now keeps a runtime,
  name-keyed store (`server->anim_profiles`) seeded from the six compiled-in
  definitions instead of a fixed enum table — every resolution path
  (toplevel animation, layer-shell open fade, `query -T --json`'s
  `effects.animation.profile`) looks a profile up by name through
  `shale_anim_profile_resolve_kind()`. `opts` has optional
  `open`/`show`/`hide`/`close`/`geometry` sub-tables; a field left out keeps
  whatever the merge base (this run's own earlier call for the same name,
  else the compiled built-in of that name, else compiled `default`) already had, so overriding
  a built-in only needs to restate the kinds that actually change.
- `monitor(identity, opts)` / `config_for(identity, key, value)`:
  `monitor_profile.c` holds an identity-keyed (`<MAKE>:<MODEL>:<SERIAL>`,
  docs/ipc.md §11) pending-profile store, entirely Lua-owned (wholesale
  cleared and rebuilt on every apply). `shale_monitor_profile_apply()` runs
  right after a fresh connect (`src/output.c`), regardless of port. A reload
  applies the changed fields to the monitors that are connected. `shale.monitors()` returns the
  currently connected identities as a plain string array.
- `autostart{...}`: staged like everything else during evaluation, but only
  ever copied into the persistent `server->autostart_commands` list from
  the very first Lua evaluation (`server->autostart_ran` gates this in
  `shale_lua_apply_pending()`) — main() calls `shale_autostart_run()` once, after
  `WAYLAND_DISPLAY` is set and the IPC socket is up, which is always before
  any `SIGUSR1` reload can occur.
- `idle{{timeout_ms = N, action = "dim" | "off" | "<command>"}, ...}`:
  `idle.c` re-arms a single `wl_event_source` timer sized to the gap
  between consecutive (ascending-sorted) entries, all measured from one
  shared last-activity instant. `shale_idle_notify_activity()` is called
  alongside every `wlr_idle_notifier_v1_notify_activity()` call site
  (`src/input.c`, `src/seat.c`). `"dim"` renders as a scene-wide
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
  and scratchpad. `idle_state` (docs/ipc.md §6) fires on every stage
  transition, including the return to `"active"`.
- `shale_spawn_command()` (`src/child.c`) is now the one fork/setsid/exec
  path shared by the `-s` startup command, scratchpad, `autostart{}`, and
  `idle{}`'s non-`"dim"` actions.
- `role(name, opts)` / `group(name, members)`: `workspace_group.c` holds two
  identity/name-keyed stores — monitor roles (identity → name, missing-monitor
  policy, optional fallback role) and workspace groups (name → per-role desktop
  mapping) — both Lua-owned, wholesale cleared and rebuilt on every apply
  alongside `monitor_profile.c`'s store. `shale_monitor_unbind_output()`
  branches to park/collapse/move_to_fallback handling for any role-bound
  monitor before falling through to the normal disconnect path;
  `server_new_output()` restores a collapsed role's desktops by identity on
  reconnect. A new `group` IPC subject (`docs/ipc.md` §13) provides full
  parity with the Lua API.

Reload semantic validation and rollback limits are tracked by TD-07 in
`docs/roadmap.md`; evaluation staging alone is not a full transaction.

## Repository layout

| Path | Contents |
|---|---|
| `Makefile` | Every build, test, lint and check target (`make help`). |
| `.githooks/` | `pre-push` runs `make check`; `make hooks` enables it. |
| `flake.nix` | Nix dev shell, package (`nix build`), app (`nix run`) and checks (`nix flake check`). `nix/module.nix` is the NixOS module and `nix/login-test.nix` its login test; `nix/home-module.nix` is the home-manager module. Both take `nix/options.nix` (from the generated `nix/config.json`), and `nix/lua.nix` writes `init.lua`. |
| `src/` | Compositor implementation, shared declarations and library build rules. |
| `shalec/` | Command-line IPC client and its Meson target. |
| `test/` | C fixtures, protocol clients, shell/Python drivers and Meson test registration. `contract/` holds shared-session fragments; `protocol/` holds client protocol XML. |
| `protocol/` | Repository copy of the layer-shell protocol XML. |
| `scripts/` | Build, launch, reference generation and documentation checks. |
| `contrib/` | Session and portal integration and the reference Lua configuration. |
| `subprojects/` | Tracked Meson wrap files for SceneFX, wlroots and wayland-protocols; downloaded source directories are ignored. |
| `docs/` | Reference docs (see the [index](README.md)) and known issues. |
| `.github/` | CI workflows and CODEOWNERS rules. |

`meson.build` defines dependencies, protocol generation, subdirectories,
reference generation and session installation. `flake.nix` and `flake.lock`
define and pin the Nix development environment. `README.md` is the entry point;
`CONTRIBUTING.md` gives commit rules; `LICENSE` gives the license terms.
`.clang-format`, `.clang-tidy` and `.editorconfig` hold tool settings.
`.gitignore` defines ignored build output and local files.

### Owner groups

`.github/CODEOWNERS` assigns all paths to `@0mega24`. The groups below describe
functional responsibility. A file can serve more than one subsystem; its group
identifies its main responsibility.

- **Window model:** `history.c`, `monitor.c`, `scratchpad.c`, `tree.c`,
  `window_state.c`, `workspace_protocol.c`.
- **Rendering/protocols:** `animation.c`, `drm_lease.c`, `fx.c`, `idle.c`,
  `layer.c`, `mirror.c`, `output.c`, `output_management.c`, `pacing.c`,
  `protocols.c`, `scene_effects.c`, `session_lock.c`, `surface.c`,
  `syncobj.c`, `xwayland.c`.
- **Input:** `constraints.c`, `dnd.c`, `gestures.c`, `input.c`, `input_devices.c`,
  `input_method.c`, `keybind.c`, `move_chord.c`, `seat.c`, `tablet.c`,
  `text_input.c`, `toplevel_drag.c`, `touch.c`, `transient_seat.c`.
- **Config/Lua:** `animation_profile.c`, `config.c`, `config/*`,
  `monitor_profile.c`, `rule.c`, `workspace_group.c`.
- **Modal UI:** `overview.c`, `overview_layout.c`,
  `overview_layout.h`.
- **Runtime/shared:** `child.c`, `log.c`, `log.h`, `main.c`,
  `session_environment.c`, `shale.h`.
- **IPC:** `src/ipc/*.c`, `src/ipc/*.h`, `src/ipc.h` and the state records in `src/events/`.
- **Client shalec:** `shalec/main.c` and `shalec/meson.build`.

### Tests and registration

`test/meson.build` builds fixtures and clients with `executable()` and
registers checks with `test(..., suite: ...)`. The top-level `meson.build`
also registers `reference_drift` in the unit suite. Most C unit fixtures link
`shale_lib`. Test registration depends on available libraries; inspect a
configured build with `meson test -C build --list`.

| Suite | Contents | Command |
|---|---|---|
| `unit` | Parser, selectors, tree, configuration, input, lifecycle and effects fixtures, plus reference drift. | `meson test -C build --suite shale:unit --print-errorlogs` |
| `contract` | IPC and Wayland clients, session packaging, CLI behavior and shell/Python session drivers. | `meson test -C build --suite shale:contract --print-errorlogs` |
| `render` | `blur_render` and `blur_render_large` pixel comparisons. | `meson test -C build --suite shale:render --print-errorlogs` |

Wayland client tests are registered in the `wayland-client` block; X11 tests
use XCB. Protocol XML generates client headers and C code in the build tree.
Meson supplies binary paths through test environment variables such as
`SHALE_BIN` and `SHALEC_BIN`. `test/contract_test.sh` sources the fragments of
`test/contract/` that a family names, in order. Other files in `test/` include manual TTY,
memory and performance tools; a file's presence does not register a test.
See [testing](testing.md) for renderer requirements and manual procedures.

### CI gates

`.github/workflows/ci.yml` runs on pushes, pull requests and manual dispatch.
Its build job configures Meson, checks C formatting, compiles, runs the unit
suite and runs the IPC verb, user surface and docs link checks. The separate
headless contract job runs only on manual dispatch. The workflow does not
select the render suite.

### Scripts and integration

| Script | Purpose |
|---|---|
| `scripts/separate-wlroots.sh` | Remove the names from the bundled wlroots that SceneFX defines too. |
| `scripts/patch-wlroots.sh` | Apply the one wlroots patch to the source of the wrap. |
| `scripts/check-removed.sh` | Fail when a name from `docs/removed.md` is still in the tree. |
| `scripts/bench.py` | Measure CPU per frame and wakeups at rest ([performance](performance.md)). |
| `scripts/check-docs.py` | Check that relative links in the docs resolve. |
| `scripts/gen-reference.py` | Generate `build/reference.html` and `contrib/reference-config.lua`; check reference drift. |
| `scripts/reference-page.html` | HTML template for reference generation. |
| `scripts/install-deps.sh` | Install development dependencies or print commands with `--dry-run`. |
| `scripts/sync-wayland-catalogue.py` | Write the features.md protocol table from the wayland-protocols.md inventory. |

`contrib/shale-session`, `contrib/shale-doctor`,
`contrib/wayland-sessions/shale.desktop.in` and
`contrib/systemd/shale-session.target` are the installed session files.
`contrib/xdg-desktop-portal/` holds the portal routes. `contrib/reference-config.lua` is the
generated reference configuration. See the
[contrib setup notes](../contrib/README.md). The desktop shell and user
configuration live in a separate shell config.

`docs/` holds the interface and design references listed in the
[index](README.md), and the known issues of the tools. Status and plans are
kept in `docs/roadmap.md`.

### Generated and ignored folders

Meson writes binaries, static libraries, generated protocol code and headers,
reference HTML, test logs and introspection data into the selected build
folder. `.gitignore` excludes `build/`, `build-*/` and `builddir/`; use these
ignored names for build folders. `build*` here describes build output, not a
tracked source subsystem.

`subprojects/*/` contains downloaded dependency sources or package caches and
is ignored. The three tracked `.wrap` files specify dependencies; generated
or downloaded dependency trees are not Shale source files. The ignore rules
also reserve an exception for `subprojects/packagefiles/`.

Local runtime state and tool caches include `.runtime/`, `.cache/`
and `__pycache__/`. They are ignored and are not part of the repository layout
above.
