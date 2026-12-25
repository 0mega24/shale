# Architecture

This page explains how shale is built, for contributors. Shale is one process that owns the windows, the input, the scene and
the socket. Everything else, such as a bar, a launcher or a wallpaper, is a separate program that talks to it through Wayland,
`shalec` or the event stream.

| Part | Provided by |
|---|---|
| Session, DRM, libinput, xkb, most Wayland protocols, Xwayland, the scene with its damage tracking and direct scanout | wlroots |
| Blur, rounded corners, borders, shadows | shale, `src/render/fx/` ([below](#our-effects-on-the-scene-of-wlroots)) |
| Window model, focus, rules, animations, config, IPC, event stream | shale |

## Folders

| Path | Contents |
|---|---|
| `src/` | The compositor. `main.c` starts it, and `shale.h` declares the server and includes the header of each folder, such as `window/window.h` |
| `src/input/` | Seat, keyboard, key bindings, gestures, touch, pen, drags, input methods |
| `src/output/` | Monitors and their roles, frames, mirrors, and what a recording receives |
| `src/window/` | Wayland and X11 windows, the split tree, floating windows, rules, the scratchpad |
| `src/shell/` | Layer surfaces, the lock, the Overview, idle, and the protocols that bars use |
| `src/render/` | Blur, borders, corners, opacity and animations |
| `src/base/` | Code that needs no window and no wlroots: logging, geometry, child processes, the session environment |
| `src/core/` | The window model from stage 6 ([below](#the-core-library)) |
| `src/config/` | `init.lua`: loading, checks, staged items, applying. `src/config/config_schema.c` has the table of settings |
| `src/events/` | State records and the [event stream](stream.md) ([below](#state-records)) |
| `src/ipc/` | The `shalec` commands: parser, selectors, queries ([IPC](ipc.md)) |
| `shalec/` | The command-line client |
| `test/` | Tests and their registration ([testing](testing.md)): `unit/`, `contract/` against a running shale, `clients/`, `support/`, and `tools/` for the tests of scripts |
| `protocol/` | Protocol XML files that the build needs |
| `scripts/` | Scripts that the Makefile, Meson and CI call. The header of each file says what it does |
| `contrib/` | The installed session files ([session](session-integration.md)), `init.lua` with its [examples](keys.md), the generated `reference-config.lua`, and plugins |
| `nix/` | NixOS and home-manager modules, their options and tests |
| `subprojects/` | Pinned versions of wlroots, wayland-protocols and yyjson. Only the wrap files are tracked |

`make includes` (part of `make quick`) enforces these boundaries: `src/core/` and `src/base/` include no wlroots, only `src/config/`
includes Lua, all other folders use `ipc/server.h` instead of `ipc/ipc.h`, and only `src/render/` and `src/output/` touch private
wlroots fields.

`meson.build` defines the build, `flake.nix` the Nix shell, package and checks, and the `Makefile` every command (`make help`).

## The core library

`src/core/` is the window model from [stage 6](roadmap.md#stages): monitors, workspaces, subspaces, windows and split trees. It uses
no wlroots, Wayland or Lua, so its tests need no session. The rest of shale has no objects of its own for monitors, workspaces and
subspaces: it stores their ids and asks core. A function that takes the model changes only the model; a function that takes the
server also updates what the user sees.

- `src/core/model.h` is the header for users of the library, and `src/core/internal.h` the header for its own files.
- Stored data lives in flat tables. A record refers to another record by a checked id, never by a pointer.
- `shale_arrangement_resolve()` calculates where everything is from the tables. No stored field says where a subspace is now, so
  unplugging a monitor changes one flag, and reconnecting it restores the previous arrangement.
- `shale_model_configure()` applies the config lines at startup and on each reload. It finds each subspace again by its key, so an
  unchanged config moves nothing. A monitor that no line lists stays blank until the user opens a workspace there. When only such
  monitors are connected, they get all subspaces.
- Limits: 65,536 rows per table, names of up to 63 bytes, identities of up to 255 bytes, and 4 monitors in the list of a subspace.
  A command that would exceed a limit is rejected.

## State records

`src/events/` holds the state that shale reports to other programs (`records.h`). There is one record for each monitor, workspace,
subspace, window, input device and tab, and for each card and thumbnail of the Overview. There is one record each for the focus,
the stacking order, the session, the open Overview and a keyboard move (`node --pick-place`). The terms are those of the
[style guide](STYLE_GUIDE.md#words). A window keeps its core id from map to unmap.

- Code that changes the content of a record calls `shale_events_changed()` for a monitor, workspace, subspace, card, thumbnail, the
  Overview, a keyboard move, the focus or the session, or `shale_events_changed_window()` for a window. When a subspace moves to
  another monitor, the compare step gives its windows the new monitor. A mark costs nothing more until the turn of the event loop
  ends.
- The Overview and its cards have records only while a stream client or a hook follows them. A new client receives the full state
  at the end of the turn, when these records exist.
- At the end of the turn, `compare.c` compares the marked kinds and the marked windows with their last records, once, and sends what
  changed: one patch to each client of the [stream](stream.md), and the list of `ext-workspace-v1`.
- Before that, it updates what follows a window: the state that its client and the bars see, popups, a keyboard move, the
  input-method popup, a drag, the focus of a transient seat and the idle inhibitors. No frame does this work, so a change that these
  follow needs a mark too.
- Each record stores the revision of the turn that last changed it. A patch contains every record newer than what the client has,
  plus the ids that the client knows and that are gone. There is no queue: for each client, `stream.c` keeps at most one unsent
  message, one command answer and the list of known ids. A command runs at once, and its answer gets the revision when the turn
  ends. Until the answer is sent, shale does not read from that client. `messages.c` writes the JSON.
- Finally, `end_turn()` calls the hooks of the config with what changed. Changes that the hooks make are compared and sent at once,
  as one more turn that calls no hook: two hooks that react to each other would otherwise never stop. Without a hook this costs
  one check of an empty list.
- The `on("exit")` functions run in `main()`, between the event loop and the first teardown step.
- With `SHALE_CHECK_MODEL=1`, shale compares everything after each turn. It aborts when something changed that nobody marked, or
  when a follower is not where it belongs. The log names the record and the field.
- A new field needs a line in the struct, a line in its field table, and a mark where it changes.

## Scene

`enum shale_fx_layer` in `render/render.h` defines the stacking order, from the background to the lock: layer-shell background, tab
rows, layer-shell bottom, the blur cache, tiled, floating, scratchpad, layer-shell top, fullscreen, popups, fades, layer-shell
overlay, shale's own indicators (drag icon, drop preview, input-method popup, idle dim), the Overview, the lock. While the Overview
is open, layer-shell top and overlay are above it (`shale_fx_raise_shell`). `shale_scene_restack` orders the windows of a layer
after each change of focus, state or layout.

The Overview shows only copies: of the buffers of each window, and of the wallpaper for each thumbnail. The windows stay in place
behind it, and none of them animates. The window that you select is shown first. Then the copies fly to where the windows are after
the change, so the last frame of the animation is the desktop itself.

A change is a write to the scene, not a repaint: the wlroots scene computes the damage, and shale's renderer draws it. A scene
in which nothing changes draws no frame. Even raising a node to the position it already has creates damage, and damage schedules
the next frame, so never make such a write in `output_frame`. A mirror has no scene: `mirror_stale` marks that it must draw. The
random walk checks this (`check_rest`).

A rejected output commit would leave the output without a next frame, so shale requests one. The debug log shows the render lock
count of the output: a capture that never ends shows up there.

**GPU reset.** A reset of the GPU destroys the GL context with all textures. `context.c` learns of it (`events.lost`) and tries once
per second to create a new renderer; programs keep running meanwhile. Only the wlroots renderer inside shale's renderer is replaced,
so no code holds a stale pointer. The allocator stays, because it does not use the context. Then each surface uploads its last
buffer again.

If the client has already destroyed that buffer, shale has no image for the surface. The scene would draw nothing there and still
hide what is below, including the black cover of a lock. So the surface is then treated as after a failed upload: no scene node
keeps its buffer, and shale asks the client for a new one.

- Xwayland frees a buffer after a second, and makes a new one when X copies the window onto itself. The program does not notice.
- A Wayland window, a wallpaper or a locker is made one pixel taller for 100 ms, because no protocol asks a client for a new
  frame. A fullscreen window is not, because a game could change its video mode.
- A locker receives `locked` only when the context still works after the monitor has shown the frame.

**Client shadows.** `xdg_surface.geometry` says which part of a buffer is the window. GTK draws its shadow around that part, and
Firefox draws the window in subsurfaces. `scene_effects.c` crops each content buffer to the window and multiplies the client's
opacity by shale's. Shale can round a buffer, but not a window: a subsurface that covers part of a corner can stay square there.

**Window bounds.** A window can extend past the edge of its subspace: a column that is partly in view, or a workspace that a swipe
pulls in. Only `shale_toplevel_find_limits` decides where its image ends. Each buffer, border, shadow and blur of the window is
then cropped as a scene node when the window is placed, not during a frame. So input, damage, frame callbacks, private windows and
recordings of a monitor need no special rule for it. The renderer still knows the full shape (`struct fx_sides`); otherwise a cut
window would get rounded corners at the cut.

**Close animations.** After an unmap the buffers belong to the client again. So shale copies the scene of the window first, on its
own close request and in an early unmap listener, and animates the copy.

### Our effects on the scene of wlroots

Shale draws its own effects: rounded corners, borders, shadows and blur are in `src/render/fx/`. wlroots still handles the hardware,
the protocols and X11, and its scene still computes the damage and the order of the windows. The two meet in `handover.c`, which
lists every private wlroots field that it needs. `test_fx.c` checks these fields; if one does not hold, shale logs it once and draws
plain windows. If these fields ever become a problem, only the scene code of wlroots moves into shale, and nothing else of wlroots.

At a fractional scale, a logical pixel can end inside a screen pixel, and one rule decides which side owns that pixel: what is drawn
and damaged is rounded outward, and what counts as covered is rounded inward (`fx_view_covered`). wlroots rounds covered areas
outward, which left pixels of the previous frame under the edges of windows. So shale's render pass clears the frame itself, before
the first window (`fx_view_open`). `test/contract/old_pixels.py` compares every pixel.

### Blur

Each output keeps one blurred image of its background, and a window that shows it costs little. Any other blur is live and keeps its
own image: only the part within reach of a change below it is drawn again (`blur_frame.c`). The kept blurs of windows and bars use
at most 128 MiB across all outputs together. The blur drawn longest ago is dropped first, and one that no output shows uses nothing.
The background images come on top of that ([numbers](performance.md#memory-of-the-blurs)). `backdrop_path()` in `blur_path.c`
decides for each window:

- A tile never covers another tile. It uses the cache and leaves out the little that its neighbors would add at the edge
  (`blur.tiled_backdrop = "wallpaper"`). In monocle the tiles lie on top of each other, so there, and with `"exact"`, the next rule
  applies.
- Any other window uses the cache when no node between the background and the window is within reach of the blur.
- A window that two outputs show blurs live: it has one path, but each output has its own cache.

The cache follows every change of the background, so it is active only while a visible window reads it. A window whose blur is
weaker than the strongest one keeps an image of its own. `query --blur` shows the path of each window and what blocks the cache.

### Animations

Shale computes opacity, scale and position for each frame; the renderer only draws them. The animation kinds are `open`, `show`,
`hide`, `close` and `geometry`. A layout change takes effect at once, and only the image moves. A window's animation comes from its
rule, otherwise from `animation.profile`; a layer surface uses `animation.layer.<namespace>`. A fullscreen window has no scale
track.

**Size changes** (`src/window/resize.c`):

- All clients of one layout change receive their new size at once, and the old image stays until every window that grows has drawn
  its new size. Then all boxes start in the same frame, with or without an animation.
- wlroots holds a commit that arrives early until then, including one that answers an older size. That commit gets its frame
  callback at once, because many programs draw the next size only after it.
- After 150 ms the other windows start without the late one, and nothing waits for that window again until it has answered. A
  client that keeps committing while it is held is held for at most 8 commits.
- The box crops the content, so text stays in place.
- A window whose box shrinks shows its new content from the start, so a video in it keeps playing. Its old image fills the freed
  space on the right and below (`old_picture`). That image is part of the window's scene, so it is hidden, closed and kept private
  together with the window.
- Next to its old image, a video would show twice. So content that is one image covers the box instead (`anim.covers`): its new
  content is scaled up from the center, by one factor, until the box reaches its size. The factor comes from the image that is
  there: browsers set their new geometry some frames before they draw it, and until then the box crops the old content.
- A browser's first frames at the new size can also show part of the old page, and nothing signals this. So the last old image lies
  over the new frames, scaled by the same rule. It covers them fully for a third of the animation, then fades until two thirds,
  but not while the client still shows the image that it was made from. Another change during the fade ends the fade, and the new
  content becomes the last image.
- This overlay is never fully opaque, or the client below it would get no frame callback. A surface that other surfaces hide is
  left out of it, because it would show through them. A translucent window gets no overlay.
- These windows cover their box: a window that leaves fullscreen or maximized, and a window whose client declares a photo, a video
  or a game (`wp_content_type_v1`).
- Only a window that opens or closes is scaled as a whole. Nothing waits for a move, for a window that opens, or under the pointer:
  a dragged edge follows the pointer and crops what the client has drawn. IPC, focus and input use the new boxes at once.

**Border colors** (`src/render/border_paint.c`). A color fade is a step of the same animation clock. A rotating gradient has a timer
of its own, with at most 30 steps per second. The timer stops when no pixel of the border is visible, and the next frame of any
monitor checks whether it should run again. A border that only changes its colors damages its own pixels, not the window inside
(`fx_rect_repaint`). With one color, or a gradient that does not rotate, none of this runs.

**Swipes that follow the fingers** (`src/render/swipe.c`, `src/render/workspace_change.c`). The fingers set the progress in place of
the clock, and on release the animation continues at the speed of the fingers. The windows of both workspaces get a sideways offset
(`slide`) on top of their position, in the scene only: a window that slides in is not visible to the stream, the focus or the input.
The swipe ends with the same call as `subspace -f`. In the columns layout only the tiles get the offset. On release the offset
becomes the starting point of the usual column animation, so the columns need no clock of their own for the fingers. On a canvas
the offset has two axes, and on release core moves the view by it, so nothing is left to animate.

**Workspace slides after a command** (`animation.workspace_change`) use the same code from the other end. The workspace changes
first, so the windows that leave are the hidden ones, drawn until the clock ends. `shale_workspace_change_before()` records where
each window is in the image, and `shale_workspace_change_after()` gives each window a path from there. So a second change midway
does not jump, and keeps the speed.

### X11 windows

Xwayland sends a click to the topmost X window at that point, so X must have the same stacking order as shale. The X restack of
wlroots itself is off, because it orders only windows that overlap inside a damaged region. `shale_xwayland_restack` compares the
scene with the X stack once after each event that changes the order or the visible windows, and moves only the windows that are out
of place.

X reads moves and restacks from the xwm socket, and clicks from the Wayland socket, in no fixed order. After each change shale sends
the xwm an event of its own; when that event comes back, X has applied the change. A press for an X11 window that arrives before
then waits in shale, together with the motions, buttons, scrolls and keys after it (`shale_xwayland_hold_press`). Shale itself never
waits. If X hangs, all held input is sent when the pointer or the keyboard leaves the window, or after 2 s. If the window or X goes
away, the held input is dropped.

wlroots and xcb wait for X without a time limit, for a reply or for room in the socket. So while Xwayland runs, a thread checks the
main thread every 2 s (`src/window/xwayland_watch.c`). It sees which call the main thread is in, and its processor time. After five
more checks that find the same wait for X, it shuts down the socket and ends Xwayland, and wlroots starts a new one for the next X11
program. The main thread does nothing for this. The thread calls no other part of shale; the main thread writes the log line and
counts `xwayland_hangs` in the [stream](stream.md#objects). It is the only thread that shale itself creates.

X has no cropping. A column or a tile that extends past the edge lies on the next monitor in X. So when the pointer enters an X11
window, shale stacks the windows that are not visible at the pointer below those that are.

A client that asks for no border gets none. Its corners and its shadow stay.

### Busy cursor plane on i915

On i915, the first commit after a page flip can be refused with "Device or resource busy" while no pointer shows on the monitor's
cursor plane. wlroots disables the plane again in each commit (`plane_disable` in `backend/drm/atomic.c`). The kernel counts a plane
without a CRTC as busy (`fake_commit`, `drm_atomic_helper_setup_commit`) until its commit worker wakes after the flip
(`drm_atomic_helper_wait_for_flip_done`). The compositor learns of the flip at that same moment, so a commit sent before the worker
runs is refused. No commit is sent while shale waits for a flip; wlroots refuses that itself, with a different error. This comes
from reading wlroots 0.20.3 and Linux 6.18 and 7.3, and is not proven on hardware. `vkms` almost never shows it, because it frees
the plane before the flip. A possible next step, if refreshes are missed: never disable the plane. A pointer buffer parked just
outside the left edge (`x = -width`) counts as visible for wlroots, so the plane keeps its CRTC, and the kernel clips it away. i915
accepts a pointer that is fully outside (`intel_check_cursor`). Other drivers were not read, and nothing was tried.

## Windows

**The tree.** Core holds the only tree of a subspace and makes every decision about it: where a window opens, what a close, a swap,
a drop, a keyboard move, a resize, a rotation or a preselection does, and every box. `src/window/tree_commands.c` calls core, and
then `shale_tree_relayout_monitor` (`tree_layout.c`) applies the result: it passes core the free area and the minimum sizes, and
gives each window its box, with gaps. It does this for hidden subspaces too, so their windows have the right box before they show.

**Splits.** A split has two or more children, side by side or one above the other. Each child has a share of the split's space. A
new window splits one cell in two; `--split` adds children to a split. When one child closes, the others share its space in
proportion, and moving an edge changes only the two sizes beside it. A split can sit inside a split of the same direction, after a
new window or when a split between them ends. The two are not merged, so when one of a pair closes, the other gets its space back.

**Columns.** The columns layout reads the same tree: the children of the top split are the columns, and inside a column the tiles
are arranged as in the tree layout. A subspace stores one column and the position of its left edge, and core scrolls the columns
from there as far as the most recently focused window needs. So a layout change, an unplug or a move loses nothing.

**Columns over several monitors.** With `layout.span`, the subspaces of a workspace are members of one span (`core/span.c`), and each
keeps its own tree. What the user sees is a list of parts, one for each monitor that shows the workspace, and `along` is the
position across them as if the monitors touched. Core places the columns along it and assigns each column the monitor that shows
most of it. So a window has a monitor of its own, and `shale_toplevel_place` names the subspace on that monitor: the area, the gaps
and the limits come from that subspace, and only the tree comes from the window's own subspace. Each member stores the first column
that its monitor shows, so each part finds its place again on its own.

**The canvas.** In the canvas layout, each tiled window has a spot of its own (`core/canvas.c`): its position and size on the
canvas, as fractions of the view. The subspace stores the origin of the view on the canvas, and core moves the view as far as the
most recently focused window needs, until the user pans the view. No two spots overlap. The tree stays alongside, and nothing on the
canvas reads its order, so each layout finds its own places again.

**One canvas over several monitors.** The parts and `along` are the same as for columns. The spots of all members lie on one canvas,
which has an id: two subspaces with the same id can compare their spots. Each member stores the origin of the view on its own
monitor. An unplug only calculates and stores nothing, so the canvas is whole again when the monitor reconnects.
`shale_canvas_join` runs with the commands: it gives canvases that come together one id and moves the spots of those that join,
and gives each canvas that separated an id of its own. A scale change moves no spot, so it can separate two canvases, and the next
command gives each its own id. When the user lines the monitors up again, `shale_model_take_monitors` joins the canvases at once,
after a command or a display tool. A reload sets the focus again, which joins them too.

**Layouts from the config.** For a `layout()` function, the tree provides the order of the windows, and `core/custom_layout.c` asks
a function pointer for their boxes in the middle of the calculation. Core knows no Lua: `config/lua_layout.c` runs the function,
checks the answer and keeps the last two answers of each subspace, so the same question costs no call. Core keeps the shares that a
resize set, by position. Without a valid answer, or with a box below the minimum size, the boxes of the tree apply.

**Parts.** A part of a tree, as the user sees it, is a `shale_node_ref`: a tiled window, an empty cell, a preselected space or a
split. Queries, selectors and commands name a part by its id. A window uses the id of the window, not that of its cell, so it keeps
its id through every move. The other parts use the id of their node. A preselected space is not a cell in core: the space and the
split that it creates have ids of their own, derived from the cell that holds the space. The top two bits of an id encode its
kind, so two parts never share an id. The id of a split stays inside shale: a client reaches a split from a window, with `.parent`.

**Tabs.** The windows of a tab row refer to the same cell in core, and each has its rank there. The most recently focused one
shows. The others get the same box and the mark `behind`, so they are off, like the tiles behind a maximized window. In monocle the
other cells are off too while a tab row shows. `window/tabs.c` takes the height of the row from the window and computes where each
tab is, for drawing, the pointer and the stream alike. The tabs have a scene layer of their own, between the shells' layers
`background` and `bottom`.

**Window state.** Only core stores the state of a window, and whether it is fullscreen, maximized, snapped to a half, minimized or
sticky. Fullscreen lies over the state, so when it ends, the window is tiled, pseudo-tiled or floating as before. Shale reads all of
them with `shale_toplevel_window`.

**Windows outside the tree.** A window that floats or goes fullscreen keeps its cell in core and returns to it. The cell is not a
part, so no query, selector, focus change or rotation finds it. The cell of a fullscreen window keeps its space, so the other
windows do not resize twice for every video. The cell of a floating window has no space.

**Maximize.** Like fullscreen, maximize sits beside the state, but a maximized tile stays a part of the tree, so focus moves on from
its position. Core reports which tiles are behind it (`behind`): they are off, as on a hidden workspace, and get no frame callbacks.
While the window grows, they stay in place below it, without input, and their held commits continue; once it fills the monitor,
they are off. On the way back they are visible from the first frame. Focusing one of them takes precedence, and the mark goes.
Firefox asks for maximize before it maps, and a tile that received it covered the others. So a tile is maximized only after a press
or a key in it; every request still gets an answer.

**Scratchpad.** Scratchpad windows are in a list of their own and never in a tree, so a toggle moves no tile. A window that shale
starts with a command takes a moment to map. Until then the spawn is pending; otherwise each press of the key would start another
one. The oldest pending spawn receives the next window, because `sh -c` and `setsid` hide the pid.

**Touch.** A client that bound `wl_touch` receives every contact as touch. Any other client receives the first contact as a pointer.
A contact stays with its surface until it ends. A move or resize that a client starts from an emulated press follows the finger or
the pen that holds it, and ends with the last such press. A client that has `wl_touch` or tablet-v2 asks with the serial of its own
press. Shale then ends that press for the client, with a touch cancel or a proximity-out, and continues it as an emulated press.
Shale refuses while another press is held. Shale ends a touch drag when its client loses its contacts in this way or through a
cancel of the device: wlroots would keep such a drag, and then no window would get the keyboard or a touch.

## Monitors that disconnect and reconnect

A connector is the port that the cable is in; make, model and serial identify the monitor. Shale remembers a monitor by that
identity (`unknown:unknown:<connector>` when it has none), because the monitor can come back on another connector. The config's
`monitor()` and `config_for()` entries are stored by identity and apply when that monitor is connected, on any connector.

**VT switch.** wlroots destroys the outputs when the session moves to the background and creates new ones when it returns. That is
not an unplug: the monitors keep their subspaces and get their new outputs by identity, after every backend has scanned again.
Only a monitor that is still missing then counts as unplugged.

**Where a subspace is.** Core decides, and nothing else moves a subspace. `src/window/placement.c` passes the `workspace()` lines to
core (`server->lines`). In the rest of shale a subspace is a core id, and every question about it goes to core:

- A subspace goes to the first connected monitor in its list. With none, it waits.
- A subspace whose list starts with `any` has no monitor until someone opens it (`shale_subspace_monitor` returns 0).
- The parts of the shown workspace that are on one monitor sit side by side, each with its own tree. An empty part takes no space.
- A line keeps its subspace across a reload when its workspace and the text of its first monitor are unchanged (`key`).
- A monitor on which nobody has opened anything shows the first workspace whose home is there, and a guest only when there is
  none.

Nothing records where a subspace was. So any sequence of unplugs and reconnects, in any order, ends in the same place, and no step
has to undo anything. Core keeps a monitor for good, with its id, name, box and what it showed last. Its output is looked up
(`shale_monitor_output`), and a disconnected monitor has none. The home of a subspace is the monitor that it returns to
(`shale_subspace_find_home`). With `SHALE_CHECK_MODEL=1`, each turn compares the focus and what is drawn with core
(`shale_model_check`).

**Only unlisted monitors.** While no other monitor is connected, each list acts as if it ended with `any`. Otherwise nobody would see
the windows of a laptop with a closed lid.

**Blank monitors.** A monitor that no line names is blank: `shale_monitor_subspace` returns 0. A tile dropped there, or on a monitor
without a tile, names the monitor and no subspace. The first window there takes a hidden workspace without windows
(`shale_placement_open_blank`).

**Floating windows.** Core stores one box for each, together with the size of the monitor on which the user or the client set it
(`shale_window_set_box`). On a monitor of another size the window keeps its size and the relative position of its center, and is
pulled into view. The stored box does not change, so back on its home monitor the window has exactly that box again. Core receives
each box that the user or the client chooses at once (`shale_placement_set_box`); `toplevel->box` is only what is drawn. A client
that answers with a rounded size changes nothing in core (`toplevel->rounded`), so a terminal does not shrink with each reconnect.

A sticky window belongs to one subspace in core. While its monitor shows another subspace, `shale_toplevel_subspace` returns that
one, so every part of the shell sees the window there, and core keeps the old subspace until the window stops being sticky. When
two subspaces share the monitor, it is the one whose home is there, also after a reconnect. While the window has the focus, that
subspace is the focused one, and it keeps the window when `sticky` is turned off.

**Last output.** When the last output goes away, each subspace waits for its home, with all its windows. The next output is handled
like any other.

An output that goes away leaves the scene first, before its lock cover, its mirrors and its subspaces go (`output_destroy`). wlroots
releases what a surface holds on an output only through the output's destroy signal, and it misses a surface that enters while that
signal runs: wlroots then aborts.

Tests connect and unplug outputs with signals, on the headless backend only: SIGUSR2 adds an output, and SIGHUP removes the newest
one.

## Focus rules

Core decides the focus. `shale_arrangement_resolve` calculates the focused window, subspace and monitor (`model.now`) after each
change, and nothing else chooses them. The focused window has priority: while a connected monitor shows it, it keeps the focus, and
its monitor is the focused monitor. Only when it is no longer on screen does the focused monitor pick a window. The seat follows in
one function, `shale_refocus`, which gives the keyboard to the window that core names. A layer surface that has the keyboard keeps
it, and so does an X11 menu. `shale_model_check` compares both after each command.

In the table, "the window of a subspace" is the window that a switch to that subspace focuses: the one that last had the focus,
tiled or floating, otherwise none. A fullscreen window in front of that window gets the focus instead.

| Event | Keyboard focus goes to | Focused monitor |
| --- | --- | --- |
| A window closes | Its parent, if it is on screen. Otherwise the window of its subspace. Otherwise, if another subspace shows beside it on the monitor, the window of that subspace. Otherwise none | Unchanged |
| A window goes fullscreen in front of the focused window | The fullscreen window | Unchanged |
| A window is minimized | As for a window that closes | Unchanged |
| A minimized window shows again (`minimized=off`) | Unchanged; if no window has the focus, that window | Unchanged |
| A scratchpad window shows | That window. When it hides, the window that had the focus before. It hides when the focus moves to a window outside its family | Unchanged: the scratchpad shows on the focused monitor |
| A switch to a subspace (IPC, protocol, Overview) | The window of the subspace | The monitor that has the subspace |
| A switch to a monitor (`monitor -f`, a click on its empty area) | The window of its subspace. An empty monitor clears the focus, also while the Overview is open or a window is being dragged or resized | That monitor |
| `workspace --show` | The window of the subspace on the focused monitor | Unchanged |
| A shown subspace moves or is swapped (`subspace -s`, a reload) | Unchanged while the focused window is on screen, otherwise the window of the subspace on the focused monitor | The monitor that now shows the focused window |
| A window moves (`node -w`, `-m`, `-n`, `-v`) | Unchanged while the focused window is on the focused monitor, otherwise the window of the subspace there | Unchanged. It follows the focused window when that window floats and `-v` moves it |
| A bar asks for the focused window to go fullscreen on another monitor. The window stays on its own monitor, whatever output the bar names | Unchanged | That monitor |
| A monitor is unplugged | The same rules apply. A fullscreen window that now covers the monitor gets the focus. A visible scratchpad window moves to the next monitor. With no output left: none | The monitor that shows the focused window; if the focused monitor left, the destination monitor |
| A monitor reconnects | The same rules apply | The reconnected monitor, if the focused window moved to it or no other monitor has an output |
| A new window without a rule | The new window, if the focused subspace is visible. Under a fullscreen window it waits: nobody sees it, so what a person types would go to it blind. A dialog of the fullscreen window, or a window that opens fullscreen, is in front and gets the focus | Unchanged: the window opens on the focused monitor, not on the monitor of the pointer |
| A new window with a rule for another subspace | Unchanged. With `go_to_window`: that subspace, then the window | Unchanged. With `go_to_window`: the monitor of that subspace |
| A layer surface asks for the keyboard | The layer surface. The window gets the keyboard back when no layer surface holds it any more or, after a switch in the meantime, the window of the subspace | Unchanged. A surface without an output goes to the focused monitor |
| A window asks for activation (xdg-activation, `_NET_ACTIVE_WINDOW`) | The window, and its subspace shows. While an exclusive layer surface has the keyboard, or without recent input, the window is only marked urgent | The monitor of the window |
| Unlock | The window that had the focus when the session locked. Events behind the lock move the focus by the rules above, but no window can request the focus, and `node -f` does nothing | Unchanged |
| The pointer moves | Unchanged. With `focus_follows_pointer`: the window that the pointer enters. An empty area changes nothing | Unchanged, or the monitor of the entered window |
| A click on a window | That window, and its subspace shows | The monitor of the window |
| A window is dragged to another monitor or subspace | The dragged window | The monitor that now holds it |

- **Minimized windows.** An explicit request (`node -f`, a click in a taskbar, an accepted activation) shows a minimized window
  first, unless the session is locked or the window has no monitor. Shale itself never picks a minimized window.
- **Exclusive layer surfaces.** While one holds the keyboard, the most recent request waits until no layer surface holds it. A
  scratchpad toggle and a new window that would get the focus count as requests too. This lets a window picker choose a window
  before its own surface is gone.
- **Menus.** A popup with a grab receives all keys from wlroots. It closes when the focus moves to another surface or to none, and
  stays open when its own window gets the focus.
- **Held buttons.** The surface that received the press keeps the pointer until the release, except during drag and drop and in a
  menu that opened after the press.

The pointer follows the focus in one step, `shale_pointer_follow`, which runs when the current event is done: one command can focus
several windows on the way, and only the result counts. A focus change by pointer, touch or pen moves no pointer. Focus by pointer
needs a motion that starts outside the window and ends inside it, both looked up in the current scene. So a window that a layout
change or an unlock put under the pointer does not take the focus at the next small motion, and the three pointer settings together
cannot form a loop.

When windows move or resize under a still pointer, the pointer is also updated in one step, `shale_pointer_schedule_lookup`, however
many windows moved. An unlock does the same, so the window under a resting pointer gets the pointer back at once. This moves no
focus. The lookup waits, and the last window keeps the pointer, while a button is held and while the window that will be under the
pointer is still moving or has not drawn its new size: a pointer that stays inside a window gets no leave event, which would also
end a pointer lock. A waiting lookup runs before a press, because the click is meant for the window on screen.

A window with an active pointer lock or confinement keeps the pointer when shale moves the window away from under it and the focus
moves along: by a swap, by a new layout, or to another monitor with `node -m -f`. The pointer goes to the same place in the window,
or to its center. The pointer stays where it is when the focus moves to another window or when the window hides. So `node -m`
without `-f` ends the lock, and the pointer is free on the old monitor.

A window that had a pointer lock when the session locked gets the pointer back by the same rule, so a game does not turn with the
motion made at the lock screen.

When no X11 window has the focus, an empty window of shale's own has the X focus. Without it, with `PointerRoot`, which wlroots sets,
X would tell the window under its pointer that it has the focus, and a game would grab the pointer again.

## Configuration

Each load of `init.lua` gets a new Lua state. The calls in the file (`bind`, `rule`, `config` and so on) write to a list of staged
items (`struct shale_lua_pending`), never to the live stores. Each call runs in its own `pcall`, so an error in a call skips only
that item. After the script, shale compares the list with the one from the last load (`server->lua_applied`) and applies only the
differences. So an unchanged line touches nothing, and an error in `init.lua` itself leaves the running session intact. Each config
entry, binding and rule records whether it is `from_lua`: a reload never removes what `shalec` set.

The Lua state of the applied load stays, for the functions of `bind()` and `on()`. They run inside shale: the next key sees what the
function did. A count hook stops a runaway loop, and calls that would block are rejected. The JIT is off, because LuaJIT calls no
hook in compiled code.

`plugin()` is `require()` with a time limit and a module number of its own. Each staged item stores the number of the module that set
it, so after an error exactly the items of that plugin are dropped. Its limit of 500 ms counts within the limit of the whole load:
without it, a loop in a plugin would cost the whole config. The [configuration reference](configuration.md) describes what a user
sees of all this.

## Startup, child processes and shutdown

- `shale_spawn_command` starts a program (a key binding starts its own, because of key repeat). Both kinds are watched, and every
  exit path reaps them. With `SHALE_SESSION`, shale imports its environment into D-Bus and systemd before the first program starts
  ([session](session-integration.md)).
- At shutdown the outputs go before the scene: `output_destroy` walks the scene, so the reverse order is a use after free.
- Each wlroots global asserts that nothing listens to it any more, so the listeners are removed before `wl_display_destroy()`.
- Memory: shale's functions have no way to report a failed allocation, so the `shale_x*alloc` helpers log and abort.

A new binary needs a new login. To keep the session across a restart, a parent process would have to hold the seat, the listening
socket and Xwayland, every toolkit would have to reconnect, and a restart under a lock would have to start locked. That is not
planned.
