# Architecture

Shale is one process: it owns the windows, the input, the scene and the socket. Everything else, a bar,
a launcher, a wallpaper, is a program that talks to it through Wayland, `shalec` or the event stream.

| Part | From |
|---|---|
| Session, DRM, libinput, xkb, most Wayland protocols, Xwayland, the scene with its damage and direct scanout | wlroots |
| Blur, rounded corners, borders, shadows | shale, `src/render/fx/` ([below](#our-effects-on-the-scene-of-wlroots)) |
| Window model, focus, rules, animations, config, IPC, event stream | shale |

## Folders

| Path | Contents |
|---|---|
| `src/` | The compositor. `main.c` starts it, `shale.h` declares the server and includes the header of each folder, such as `window/window.h` |
| `src/input/` | Seat, keyboard, binds, gestures, touch, pen, drags, input methods |
| `src/output/` | Monitors and their roles, frames, mirrors, what a recording gets |
| `src/window/` | Wayland and X11 windows, the split tree, floating windows, rules, the scratchpad |
| `src/shell/` | Layer surfaces, the lock, the Overview, idle, the protocols that a bar uses |
| `src/render/` | Blur, borders, corners, opacity and animations |
| `src/base/` | What needs no window and no wlroots: log, geometry, child processes, the session environment |
| `src/core/` | The window model of stage 6 ([below](#the-core-library)) |
| `src/config/` | `init.lua`: load, checks, staged items, apply. `src/config/config_schema.c` has the key table |
| `src/events/` | State records and the [event stream](stream.md) ([below](#state-records)) |
| `src/ipc/` | The commands of `shalec`: parser, selectors, queries ([ipc](ipc.md)) |
| `shalec/` | The client |
| `test/` | Tests and their registration ([testing](testing.md)): `unit/`, `contract/` with a real shale, `clients/`, `support/`, and `tools/` for the scripts |
| `protocol/` | Protocol XML that the build needs |
| `scripts/` | What the Makefile, Meson and CI call. The head of each file says what it does |
| `contrib/` | The installed session files ([session](session-integration.md)), `init.lua` with the [examples](keys.md) that go with it, the generated `reference-config.lua`, and plugins |
| `nix/` | NixOS and home-manager modules, their options and tests |
| `subprojects/` | Pins of wlroots, wayland-protocols and yyjson. Only the wraps are tracked |

`make includes` (in `make quick`) holds these borders: `src/core/` and `src/base/` include no wlroots, only
`src/config/` includes Lua, the others use `ipc/server.h` and not `ipc/ipc.h`, and only `src/render/` and
`src/output/` touch private fields of wlroots.

`meson.build` defines the build, `flake.nix` the Nix shell, package and checks, and the `Makefile` each
command (`make help`).

## The core library

`src/core/` is the window model of [stage 6](roadmap.md#stages): monitors, workspaces, subspaces,
windows and split trees. It has no wlroots, wayland or Lua, so its tests need no session.
The rest of shale has no objects of its own for monitors, workspaces and subspaces: it keeps their ids and asks core. A
function that takes the model only changes the model, and one that takes the server also does what the user sees.

- `src/core/model.h` is the header for users of the library, `src/core/internal.h` for its own files.
- Flat tables hold what is stored. A record names another one by a checked id, never by a pointer.
- `shale_arrangement_resolve()` calculates where everything is from the tables. No stored fact says
  where a subspace is now, so an unplug changes one flag, and a replug gives the old picture back.
- `shale_model_configure()` takes the config lines, at the start and on a reload. A subspace is found again
  by its key, so a config that did not change moves nothing. A monitor that no line lists is blank until
  the user opens a workspace there. When only such monitors are connected, they get all subspaces.
- Limits: 65,536 rows for each table, names of 63 bytes, identities of 255 bytes, 4 monitors in the
  list of a subspace. A command that would pass a limit is refused.

## State records

`src/events/` holds what shale tells others about its state: one record for each monitor, workspace,
subspace, window, card and thumbnail of the Overview, and one for the focus, the stack, the session, the open Overview
and a move with the keys (`records.h`), in the words of the [roadmap](roadmap.md#words). A window has the id of core, from its map to its unmap.

- Code that changes something in a record calls `shale_events_changed()` for a monitor, a workspace, a subspace,
  a card, a thumbnail, the Overview, a move, the focus or the session, or `shale_events_changed_window()`. When a subspace goes
  to another monitor, the compare step gives its windows the new monitor. A mark costs nothing more until the turn of the event loop
  ends.
- The Overview and its cards have records only while a client of the stream or a hook follows them. A new client
  gets the full state at the end of the turn, when these are there.
- Then `compare.c` compares the marked kinds and the marked windows with their last records, once, and
  sends what changed: one patch to each client of the [stream](stream.md), and the list of `ext-workspace-v1`.
- Before that it brings along what follows a window: the state that its client and the bars see, popups, a move with the keys,
  the input-method popup, a drag, the focus of a transient seat and the idle inhibitors. No frame does this
  work, so a change that these follow needs a mark too.
- Each record has the revision of the turn that changed it last. A patch is all records that are newer than
  what the client has, plus the ids that it knows and that are gone. There is no queue: `stream.c` keeps at
  most one unsent message, one answer to a command and the list of known ids for each client. A command runs at
  once, and its answer gets the revision when the turn ends. Until the answer is out, shale does not read from
  that client. `messages.c` writes the JSON.
- Last, `end_turn()` calls the hooks of the config with what changed. Their own changes are compared and sent at
  once, as one more turn that calls no hook: two hooks that answer each other would never end. Without a hook
  this costs one look at an empty list.
- The functions of `on("exit")` run in `main()`, between the event loop and the first thing that shale takes down.
- With `SHALE_CHECK_MODEL=1` it compares everything after each turn, and aborts when something changed
  that nobody marked, or when a follower is not where it belongs. The log names the record and the field.
- A new field needs a line in the struct, a line in its field table, and a mark where it changes.

## Scene

`enum shale_fx_layer` in `render/render.h` is the stacking order, from the background to the lock: layer-shell
background, the rows of tabs, layer-shell bottom, the blur cache, tiled, floating, scratchpad, layer-shell top, fullscreen, popups,
fades, layer-shell overlay, shale's own marks (drag icon, drop preview, input-method popup, idle dim), the Overview,
the lock. While the Overview is open, layer-shell top and overlay are above it (`shale_fx_raise_shell`). `shale_scene_restack` puts the
windows of a layer in order after each change of focus, state or layout.

The Overview is pictures alone: copies of the buffers of each window, and of the wallpaper for each small workspace. The
windows stay in their places behind them, and none of them animates. The window that you take is shown first, and then the
pictures fly to where the windows are after it, so the last picture is the desktop.

A change is a write to the scene, not a repaint: the scene of wlroots finds the damage, and our renderer draws. A scene in which nothing
changes draws no frame. Even a raise to the place that a node already has makes damage, and the damage makes
the next frame, so do no such write in `output_frame`. A mirror has no scene: `mirror_stale` says that it must
draw. The random walk checks this (`check_rest`).

A rejected output commit would leave the output without a next frame, so shale asks for one. The debug log has
the render lock count of the output: a capture that never ends shows there.

**A reset of the GPU** takes the GL context with all textures. `context.c` hears of it (`events.lost`), and tries each
second until there is a new renderer: programs run on meanwhile. Only the renderer of wlroots inside ours is new, so
nobody holds an old pointer, and the allocator stays: it does not use the context. Then each surface loads its last
buffer again.

Where the client destroyed that buffer, shale has no picture. The scene would draw nothing there and still hide what is
below, the black cover of a lock too. So the surface is then as after a failed upload: no scene keeps its buffer. And
shale asks for a new one. Xwayland frees a buffer after a second, and makes a new one when X copies the window onto
itself: the program does not notice. A Wayland window, a wallpaper or a locker is one pixel taller for 100 ms, as no
protocol asks for a frame; a fullscreen window is not, for a game could change its mode. A locker hears `locked` only
when the context still works after the monitor showed the frame.

**Client shadows.** `xdg_surface.geometry` says which part of a buffer is the window; GTK draws its shadow around
it, and Firefox draws the window in subsurfaces. `scene_effects.c` crops each content buffer to the window and
multiplies the opacity of the client with that of shale. Shale can round a buffer, but not a window: a
subsurface that covers part of a corner can stay square there.

**Limits of a window.** A window can hang over the edge of its subspace: a column that is partly in view, or a workspace that a swipe pulls.
`shale_toplevel_find_limits` alone says where its picture ends. Each buffer, border, shadow and blur of it is then cropped as a
node of the scene, when the window gets its place and not in a frame. So input, damage, frame callbacks, private windows
and recordings of a monitor need no rule for it. The renderer still knows the whole form (`struct fx_sides`), or a cut window would
get round corners at the cut.

**Close animations.** After an unmap the buffers belong to the client. Shale copies the scene of the window
first, on its own close request and on an early unmap listener, and animates the copy.

### Our effects on the scene of wlroots

Shale draws its own effects: round corners, borders, shadows and blur are in `src/render/fx/`. wlroots stays for the
hardware, the protocols and X11, and its scene still finds the damage and the order of the windows. The two meet in
`handover.c`, which lists each private field of wlroots that it needs; `test_fx.c` checks them, and when one does not hold,
shale logs it once and draws plain windows. If these fields ever become a problem, only the scene code of wlroots moves into
shale, and nothing else of wlroots.

At a scale that is not whole a logical pixel ends inside a pixel of the screen, and one rule says who gets that one: what is
drawn and what is damaged is rounded to the outside, what counts as covered to the inside (`fx_view_covered`). wlroots
rounds what is covered to the outside, so it left pixels of the last frame below the edges of windows. So our pass clears the
frame itself, before the first window (`fx_view_open`). `test/contract/old_pixels.py` compares each pixel.

### Blur

Each output keeps one blurred picture of its background, and a window that shows it costs little. Any other blur is
live and keeps its own picture: only the part within reach of a change below it is drawn again (`blur_frame.c`). The kept
blurs of windows and bars take 128 MiB at most on all outputs together, the one drawn longest ago goes first, and one that no
output shows takes nothing. The pictures of the background come on top ([numbers](performance.md#memory-of-the-blurs)).
`backdrop_path()` in `blur_path.c` decides for each window:

- A tile never covers another tile. It takes the cache, and the little that its neighbours would add at the
  edge is left out (`blur.tiled_backdrop = "wallpaper"`). In a monocle the tiles lie on each other, so there,
  and with `"exact"`, the next rule holds.
- Any other window takes the cache when no node between the background and the window is within reach.
- A window that two outputs show blurs live: it has one path, but each output has its own cache.

The cache follows each change of the background, so it is on only while a visible window reads it. A window with a
weaker blur than the strongest one keeps a picture of its own. `query --blur` shows the path of each
window and what blocks the cache.

### Animations

Shale computes opacity, scale and position for each frame; the renderer only draws them. A kind is `open`, `show`,
`hide`, `close` or `geometry`. A layout change is real at once, and only the picture moves. The
animation of a window comes from its rule, else from `animation.profile`; a layer surface has
`animation.layer.<namespace>`. A fullscreen window has no scale track.

**A change of size** (`src/window/resize.c`). All clients of one layout change get their new size at once, and the picture stands
until each window that grows has drawn it. Then all boxes start in the same frame, with the animation or without. A commit that comes
early is held in wlroots until then, also one that answers an older size: that one gets its frame callback at once, because many
programs draw the next size only after it. After 150 ms the others start without the late one, which nobody waits for again
until it has answered, and a client that goes on to commit while it is held is not held longer than 8 commits. The box cuts the
content, so text stands still. A window whose box gets smaller has its new content from the start, so a video in it plays on, and its
old picture fills what is free on the right and below (`old_picture`). That is a part of the scene of the window, so it is hidden,
closed and private with it. Beside its old picture a film would show twice, so what is one picture covers the box instead
(`anim.covers`): its new content is drawn larger, by one factor and from the middle, until the box has its size. The factor comes from the
picture that is there: browsers have their new geometry some frames before it, and until then the box cuts the old one. Their first pictures
in the new size can also be a part of the old page, and nothing tells that. So the last picture lies over the new ones, drawn by the same rule:
all of it for a third of the animation, then it fades until two thirds, but not while the client still has the picture that it was made of. Another
change in the fade ends it, and the new content becomes the last picture. It is never quite opaque, or the client below it would get no frame. A surface that others hide is not in it, as it would show through them. A
window that is see-through has none. What covers its box is a window that leaves
fullscreen or maximized, and one whose client says that it shows a photo, a video or a game (`wp_content_type_v1`). Only a window that
comes or goes is drawn smaller as a whole. Nothing waits for a move, for a window
that opens, or under the pointer: a dragged edge is where the pointer is, and it cuts what the client has. IPC, focus and
input have the new boxes at once.

**The colors of a border** (`src/render/border_paint.c`). A fade is a step of the same clock. A gradient that turns has a timer
of its own, in at most 30 steps in a second, which ends when no pixel of the border is seen; the next frame of any monitor looks if it should run
again. A border that only gets other colors damages its own pixels, not the window inside (`fx_rect_repaint`). With one
color, or a gradient that stands still, nothing of this runs.

**Swipes that follow the fingers** (`src/render/swipe.c`, `src/render/workspace_change.c`). The fingers give a progress in place
of the clock, and the release goes on with their speed. The windows of both workspaces get a distance to the side (`slide`)
on top of their place, in the scene alone: a window that comes in is not visible for the stream, the focus or the input. The
end is the same call as `subspace -f`. In the layout `columns` only the tiles get the distance. At the release that becomes the
place where the usual animation of the columns begins, so there the fingers need no clock of their own. On a canvas the distance has
two axes, and at the release core moves the view by it, so nothing is left to animate.

**A workspace that slides after a command** (`animation.workspace_change`) is the same code from the other end. The workspace changes first,
so the windows that leave are the hidden ones, drawn until the clock ends. `shale_workspace_change_before()` keeps where each window
is in the picture, and `shale_workspace_change_after()` gives each one a way from there. So a second change in the middle has no
jump, and takes the speed along.

### X11 windows

Xwayland sends a click to the top X window at that point, so X must have the same order. wlroots' own X
restack is off, because it orders only windows that overlap inside a damaged region.
`shale_xwayland_restack` compares the scene with the X stack once after each event that changes the order or
the visible windows, and moves only the windows that are out of place.

X reads moves and restacks from the socket of the xwm, and clicks from the Wayland socket, in no fixed
order. After each change shale sends the xwm an event of its own; when it comes back, X has done
the change. A press for an X11 window that comes before that waits in shale, with the motions,
buttons, scrolls and keys after it (`shale_xwayland_hold_press`). Shale itself never waits. If X
hangs, all of it goes out when the pointer or the keyboard leaves the window, or after 2 s. If the window
or X goes away, it is dropped.

wlroots and xcb wait for X without a limit, for an answer or for room in the socket. So a thread looks at the main one
every 2 s while an Xwayland runs (`src/window/xwayland_watch.c`). It sees the call that the main thread stands in, and its
processor time. After five more looks at the same wait for X it shuts the socket and ends Xwayland, and wlroots starts a new
one for the next X11 program. The main thread does nothing for this. The thread calls nothing of the rest of shale, and
the main thread writes the log line and counts `xwayland_hangs` in the [stream](stream.md#objects). It is the only thread of
shale itself.

X knows no crop. A column or a tile that hangs over the edge lies in X on the next monitor, so shale puts the windows that do not show at
the pointer below those that do, when the pointer enters an X11 window.

A client that asks for no border gets none. Its corners and its shadow stay.

## Windows

**The tree.** Core has the only tree of a subspace and makes each decision about it: where a window opens, what a close,
a swap, a drop, a move by keyboard, a resize, a rotation or a preselection does, and each box. `src/window/tree_commands.c` calls
core, and then `shale_tree_relayout_monitor` (`tree_layout.c`) applies the answer: it gives core the free area and the
minimum sizes, and gives each window its box, with gaps. It does that for hidden subspaces too, so
their windows have the right box before they show.

**Splits.** A split has two or more children, side by side or one above the other. Each has a share of its space. A new
window splits one cell in two; `--split` adds children to a split. When one closes, the others share its space in
proportion, and an edge that moves changes only the two sizes beside it. A split can lie in one of the same direction,
after a new window or when a split between them ends: the two are not joined, so when one of a pair closes, the other gets
its space back.

**The columns.** The layout `columns` reads the same tree: the children of the top split are the columns, and inside a column the tiles
are as ever. A subspace keeps one column and the place of its left side, and core moves the columns from there as far as the
window with the newest focus needs. So a change of the layout, an unplug or a move loses nothing.

**Columns over several monitors.** With `layout.span` the subspaces of a workspace are members of one span (`core/span.c`), and each keeps
its own tree. What the user sees is a list of parts, one for each monitor that shows the workspace, and `along` is the way over them as if
they touched. Core places the columns along it and gives each the monitor with most of it. So a window has a monitor of its own, and
`shale_toplevel_place` names the subspace there: take the area, the gaps and the limits from that one, and from the subspace of the window
only its tree. Each member keeps the first column that its monitor shows, so each part finds its place again by itself.

**The canvas.** With the layout `canvas` each tiled window has a spot of its own (`core/canvas.c`): its place and size on a plane, as
shares of the view. The subspace keeps where the plane begins, and core moves it as far as the window with the newest focus needs,
until the user moves the view. No two spots overlap. The tree stays beside it and nothing on the canvas reads its order, so each
layout finds its own places again.

**One canvas over several monitors.** The parts and `along` are those of the columns. The spots of all members are on one plane, which has an
id: two subspaces with the same id can compare their spots. Each member keeps where the plane begins on its own monitor. An unplug only
calculates and stores nothing, so the plane is whole again when the monitor is back. `shale_canvas_join` runs with the commands: it gives
canvases that come together one id and moves the spots of the ones that come, and canvases that parted get an id each.
A scale changes no spot, so it can part two canvases, and the next command gives each an id. When the user makes the monitors fit again,
`shale_model_take_monitors` joins them at once, after a command or a display tool. A reload gives the focus again, which joins them too.

**A layout of the config.** For a `layout()` the tree has the order of the windows, and `core/custom_layout.c` asks a function pointer
for their boxes, in the middle of the calculation. Core knows no Lua: `config/lua_layout.c` runs the function, checks the answer and
keeps the last two of each subspace, so that the same question costs no call. Core keeps the shares that a resize made, by place.
Without a good answer, or with a box below the minimum size, the boxes of the tree stay.

**Parts.** What the user sees of a tree is a `shale_node_ref`: a tiled window, an empty cell, a preselected space or a split.
Queries, selectors and commands name one by its id. A window has the id of the window, not that of its cell, so it keeps
it on each move. The others have the id of their node. A preselected space is no cell in core: the space and the split
that it makes have ids of their own, made from the cell that keeps the space. The top two bits of an id tell its kind, so
two parts never have the same one. The id of a split stays inside shale: a client names one from a window, with `.parent`.

**Tabs.** The windows of a row name the same cell in core, and each has its rank there. The one with the newest focus shows. The others get
the same box and the mark `behind`, so they are off, as the tiles below a maximized one. In monocle the other cells are off too
while a row shows. `window/tabs.c` takes the height of the row from the window and says where each field is, for the picture, the pointer and the stream alike. The fields have a layer of the
scene between the layers `background` and `bottom` of the shells.

**State of a window.** Only core has its state, and whether it is fullscreen, maximized, snapped to a half, minimized or sticky. Fullscreen lies over the
state, so when it ends, the window is tiled, pseudo-tiled or floating as before. Shale reads all of them with
`shale_toplevel_window`.

**Place of a window out of the tree.** A window that floats or goes fullscreen keeps its cell in core and returns into it.
It is no part there, so no query, selector, focus or rotation finds one. The cell of a fullscreen window has its
space: the others do not redraw twice for each video. The cell of a floating window has none.

**Maximize.** It lies beside the state, as fullscreen, but a maximized tile stays a part of the tree, so the focus goes
on from its place. Core says which tiles are behind it (`behind`): they are off, as on a hidden workspace, and get no
frames. While it grows they stand at their places below it, without input, and their held commits go on; when it fills the monitor
they are off. On the way back they are there from the first frame. A newer focus on one of them wins, and then the mark goes. Firefox asks for maximize before it maps, and a tile
that got it covered the others. So a tile gets it only after a press or key in it; each request gets its answer.

**Scratchpad.** Its windows are in a list of their own and never in a tree, so a toggle moves no tile. A window
that shale starts by a command takes a moment to map. Until then the spawn is pending, or each press of the key
would start one more. The oldest pending one gets the next window: `sh -c` and `setsid` hide the pid.

**Touch.** A client that bound `wl_touch` gets every contact as touch. Any other client gets the first contact as
a pointer. A contact stays with its surface until it ends. A move or resize that a client starts from an
emulated press follows the finger or the pen that holds it, and ends with the last such press. A client that has
`wl_touch` or tablet-v2 asks with the serial of its own press. Shale then ends that press for the client, with a
touch cancel or a proximity out, and it goes on as an emulated press. Shale refuses while another press is held.
A touch drag ends when its client loses its contacts in this way or by a cancel of the device: wlroots keeps such
a drag, and then no window gets the keyboard or a touch.

## Unplug and replug

A connector is where the cable is; make, model and serial name the monitor. Shale remembers a monitor by that identity
(`unknown:unknown:<connector>` when it has none), because the connector can be another one.
`monitor()` and `config_for()` of the config are stored by identity and apply when the monitor is plugged in, on any
connector.

**VT switch.** wlroots destroys the outputs when the session goes to the background and makes new ones when it
returns. That is no unplug: the monitors keep their subspaces and get their new outputs by identity, after
every backend has looked again. Only a monitor that is still absent then counts as unplugged.

**Where a subspace is.** Core decides, and nothing else moves a subspace.
`src/window/placement.c` gives core the `workspace()` lines (`server->lines`). A subspace is an id of core in the rest of
shale, and each question about it goes to core:

- A subspace goes to the first monitor of its list that is here. With none it waits.
- One whose list starts with `any` has no monitor until somebody opens it (`shale_subspace_monitor` gives 0).
- The parts of the shown workspace that are on one monitor are side by side, each with its own tree.
  An empty one takes no space.
- A line keeps its subspace in a reload when its workspace and the text of its first monitor are the same (`key`).
- A monitor on which nobody opened anything shows the first workspace that is at home there, and a guest only
  without one.

Nothing keeps a history of where a subspace was. So each unplug and replug, in any order, ends at the same place,
and no step has to return something. Core keeps a monitor for good, with its id, name, box and what it showed last.
Its output is looked up (`shale_monitor_output`), and one that is away has none. The home of a subspace is the monitor that
it goes back to (`shale_subspace_find_home`). With `SHALE_CHECK_MODEL=1` each turn compares the focus, and what is
drawn, with core (`shale_model_check`).

**Only monitors that no line names.** While no other one is here, each list acts as if it ends with `any`: else nobody
would see the windows of a laptop with a closed lid.

**Blank monitors.** A monitor that no line names is blank: `shale_monitor_subspace` gives 0. A tile that is dropped
there, or on a monitor without a tile, names the monitor and no subspace. The first window there takes a hidden workspace without windows (`shale_placement_open_blank`).

**Floating windows.** Core has one box for each, stored with the size of the monitor where the user or the client gave
it (`shale_window_set_box`). On a monitor of another size the window keeps its size and the relative place of its middle,
and is pulled into view. The stored box stays as it is, so at home the window has exactly that one again. Core gets
each box that the user or the client chooses at once (`shale_placement_set_box`), and `toplevel->box` is only what is drawn.
A client that answers with a rounded size changes nothing in core (`toplevel->rounded`): a terminal does not get smaller with
each replug.

A sticky window belongs to one subspace in core. While its monitor shows another one, `shale_toplevel_subspace` gives that
one, so each part of the shell sees it there, and core keeps the old subspace until the window stops being sticky.
When two subspaces share the monitor, it is the one at home there, also after a replug. With the focus on the window, that
one is the focused subspace, and it keeps the window when `sticky` goes off.

**Last output.** When the last output goes away, each subspace waits for its home, with every window. The next output
decides as each other one.

An output that goes away leaves the scene first, before its lock cover, its mirrors and its subspaces go
(`output_destroy`). wlroots drops what a surface holds on an output only through the destroy signal of the
output, and a surface that enters while that signal runs is not reached: wlroots then aborts.

Tests plug and unplug with signals, only on the headless backend: SIGUSR2 adds an output, SIGHUP removes the
newest one.

## Focus rules

Core decides the focus. `shale_arrangement_resolve` calculates the focused window, subspace and monitor (`model.now`)
after each change, and nothing else chooses one. The focused window is the authority: while a live monitor shows it, it
keeps the focus and its monitor is the focused one. Only when it is not on screen any more does the focused monitor pick
a window. The seat follows in one function, `shale_refocus`: it gives the keyboard to the window that core names. A layer
surface that has the keyboard keeps it, and so does an X11 menu. `shale_model_check` compares both after each command.

"The window of a subspace" below is the one that a switch to it focuses: the one that had the focus last, tiled or
floating, else none. A fullscreen window in front of that window gets the focus instead.

| Event | Keyboard focus goes to | Focused monitor |
| --- | --- | --- |
| A window closes | Its parent, when that is on screen. Else the window of its subspace. Else, when a sibling shows beside it on the monitor, the window of that one. Else none | Unchanged |
| A window goes fullscreen in front of the focused one | The fullscreen window | Unchanged |
| A window is minimized | As for one that closes | Unchanged |
| A minimized window shows again (`minimized=off`) | Unchanged, but when no window has the focus: that window | Unchanged |
| A scratchpad window shows | That window. When it hides: the window that had the focus before. It hides when the focus goes to a window outside its family | Unchanged: it shows on the focused one |
| Switch to a subspace (IPC, protocol, Overview) | The window of the subspace | The one that has the subspace |
| Switch to a monitor (`monitor -f`, a click on its empty area) | The window of its subspace. An empty monitor clears the focus, also while the Overview is open or a window is dragged or resized | That one |
| `workspace --show` | The window of the subspace on the focused monitor | Unchanged |
| A shown subspace moves or is swapped (`subspace -s`, a reload) | Unchanged while the focused window is on screen, else the window of the subspace on the focused monitor | The one that now shows the focused window |
| A window moves (`node -w`, `-m`, `-n`, `-v`) | Unchanged while the focused window is on the focused monitor, else the window of the subspace there | Unchanged. It goes along with the focused window when that floats and `-v` moves it |
| A bar asks for the focused window in fullscreen on another monitor. The window itself stays on its monitor, whatever output it names | Unchanged | That one |
| A monitor is unplugged | The same rule. A fullscreen window that now covers it gets the focus. A scratchpad window that shows goes along to the next monitor. With no output left: none | The one that shows the focused window, else the destination when the focused monitor left |
| A monitor returns | The same rule | The returning one, when the focused window moved to it or no other has an output |
| A new window without a rule | The new window, when the focused subspace is visible. Under a fullscreen window it waits: nobody sees it, so what a person types would go to it blind. A dialog of the fullscreen window, or a window that opens fullscreen, is in front and gets it | Unchanged: it opens on the focused monitor, not on that of the pointer |
| A new window with a rule for another subspace | Unchanged. With `go_to_window`: that subspace, then the window | Unchanged. With `go_to_window`: that of the subspace |
| A layer surface asks for the keyboard | The layer surface. The window gets it back when no layer surface holds it any more, or, after a switch in that time, the window of the subspace | Unchanged. A surface without an output goes to the focused monitor |
| A window asks for activation (xdg-activation, `_NET_ACTIVE_WINDOW`) | The window, and its subspace shows. While an exclusive layer surface has the keyboard, or without a recent input, it is only marked urgent | That of the window |
| Unlock | The window that had it at the lock. What happens behind the lock moves the focus by the rules above, but no window can ask for it, and `node -f` does nothing | Unchanged |
| The pointer moves | Unchanged. With `focus_follows_pointer`: the window that it enters. An empty area changes nothing | Unchanged, or that of the entered window |
| A click on a window | That window, and its subspace shows | That of the window |
| A window is dragged to another monitor or subspace | The dragged window | The one that now holds it |

- **Minimized windows.** An explicit request (`node -f`, a click in a taskbar, an accepted activation) shows a minimized
  window first, unless the session is locked or the window has no monitor. Shale itself never picks one.
- **Exclusive layer surfaces.** While one holds the keyboard, the last request waits until no layer holds it. A
  scratchpad toggle and a new window that would get the focus count as requests too. A window picker can so choose a
  window before its own surface is gone.
- **Menus.** A popup with a grab gets all keys from wlroots. It closes when the focus goes to another surface or to
  none, and stays open when its own window gets the focus.
- **A held button.** The surface that got the press keeps the pointer until the release, except in a drag and drop
  and in a menu that opened after the press.

The pointer follows the focus in one step, `shale_pointer_follow`, which runs when the current event
is done: one command can focus several windows on the way, and only the result counts. A focus change by
pointer, touch or pen moves no pointer. Focus by pointer needs a motion that starts outside the window and ends
in it, both looked up in the current scene. So a window that a layout change or an unlock put under the pointer
does not take the focus at the next small motion, and the three pointer keys together make no loop.

A window that moves or changes its size under a still pointer gets the pointer in one step too,
`shale_pointer_schedule_lookup`, however many windows moved. An unlock does the same, so the window under a resting pointer
has it back at once. It moves no focus. The lookup waits, and the last window keeps
the pointer, while a button is held, and while the window that will be under the pointer still moves or has not
drawn its new size: a pointer that stays inside a window gets no leave, which would also end a pointer lock. A
lookup that waits runs before a press, because the click is for the window on screen.

A window with an active pointer lock or confinement keeps the pointer when shale moves the window away from under it and
the focus goes along: by a swap, by a new layout, or to another monitor with `node -m -f`. The pointer goes to the same
place in the window, or to its middle. It stays when the focus goes to another window or when the window hides. So
`node -m` without `-f` ends the lock, and the pointer is free on the old monitor.

A window that had a pointer lock when the session was locked gets the pointer back by the same rule, so a game does
not turn by the motion made at the lock screen.

When no X11 window has the focus, an empty window of shale has the X focus. With `PointerRoot`, which wlroots sets, X tells
the window under its pointer that it has the focus, and a game takes the pointer again.

## Configuration

Each load of `init.lua` gets a new Lua state. The calls of the file (`bind`, `rule`, `config` and so on) write to a
list of staged items (`struct shale_lua_pending`), never to the live stores, and each call runs in its own `pcall`, so
an error costs one item. After the script, shale compares the list with that of the last load
(`server->lua_applied`) and applies only the differences. So a line that did not change touches nothing, and an error
in `init.lua` itself leaves the session whole. Each config entry, bind and rule says if it is `from_lua`: a reload never
removes what `shalec` set.

The state of the applied load stays, for the functions of `bind()` and `on()`. They run inside shale: the next key sees
what the function did. A count hook ends a loop, and what would wait is refused. The JIT is off, because LuaJIT
calls no hook in compiled code.

`plugin()` is `require()` with a time limit and a module number of its own. Each staged item has the number of the module
that set it, so after an error exactly those of the plugin go. Its limit of 500 ms is inside that of the load: without
it, a loop in a plugin would cost the whole config. What a user sees of all this is in the
[configuration reference](configuration.md).

## Start, children and shutdown

- `shale_spawn_command` starts a program (a bind starts its own, for the key repeat). Both are watched, and every
  way out reaps them. With `SHALE_SESSION`, shale imports its environment into D-Bus and
  systemd before the first one ([session](session-integration.md)).
- At the end the outputs go before the scene: `output_destroy` walks the scene, and the other order is a
  use after free.
- Each wlroots global asserts that nobody listens to it any more, so the listeners go before `wl_display_destroy()`.
- Memory: shale has no way to report a failed allocation through its functions, so the `shale_x*alloc` helpers log
  and abort.

A new binary needs a new login. To keep the session, a parent process would have to hold the seat, the listening
socket and Xwayland, each toolkit would have to reconnect, and a restart under a lock would have to start locked. That
is not planned.
