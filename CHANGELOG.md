# Changelog

All notable changes to shale are in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html); before 1.0,
a minor version can change the IPC and config contracts.

Groups come from the Conventional Commit types: `feat` is Added, `fix` is Fixed,
`perf`, `refactor`, `build`, `ci` and `test` are Changed, removals are Removed,
and fixes to a security boundary are Security.

## [Unreleased]

First release line. History from 2026-07-05 to 2026-11-12 (414 commits, no earlier tag).

### Added

- The config that shale has by itself is `contrib/init.lua`, installed in `share/shale` to copy, with keys for a terminal, a launcher,
  close, fullscreen, floating, focus, move, ten workspaces, the Overview, reload and quit. `share/shale` has the plugins and the
  file with every setting too.
- Examples to add to a config, in `contrib/examples` and installed in `share/shale/examples`: other monitors, workspaces, columns and the canvas,
  places for floating windows, zoom, media keys, a laptop, private windows, border states, three looks, scratchpads and plugins.
  `docs/keys.md` has all keys of the first config and of each example. In the first config each key has a label, Quit takes
  Super+Shift+E twice, and Kill is on Super+Ctrl+Q.
- The configuration in Nix: `programs.shale` for NixOS and home-manager writes a checked `init.lua` from typed options.
- BSP window tree from a tinywl base: split, rotate, flip, equalize, balance, circulate,
  preselection with visual feedback, slots, spacers, count split and monocle.
- Floating windows with pointer-modifier move and resize, live swap during tiled drag,
  and keyboard move chords with drag-and-drop semantics.
- Per-monitor desktop rings: create, remove, focus, reorder, move and swap desktops across monitors.
- Multi-monitor support: one monitor per output, output management protocol, fractional scale,
  eight transforms, mirroring and region mirroring, underscan insets and a primary monitor.
- Monitor identity profiles keyed by EDID, and hybrid workspace groups with monitor roles.
- Named scratchpad windows outside the tree, with rule capture, promotion and demotion.
- Protected windows: a command or a taskbar does not close them, a kill does.
- Window rules for floating, fullscreen, layer, flags, desktop, monitor, center, size, position, borders, effects,
  idle inhibition and activation.
- `shalec` IPC client with bspwm-style commands, selectors, JSON queries, a state dump,
  and an event stream.
- LuaJIT configuration (`init.lua`) with native bindings, chords, chains and modal bindings,
  rules, profiles, autostart and idle policy. Reload with SIGUSR1; a reload starts the programs that are new in `autostart()`.
- Effects of its own renderer: blur with a background cache, rounded corners, shadows, opacity and
  dimming without the focus. Automatic blur behind layer surfaces.
- Window and layer animations with easing profiles; idle dim and power-off fades.
- Overview: each workspace as a small copy of its monitor, all windows in rows, or a window switcher, with live previews.
  Drag a window to another workspace, search, and use the bar above it.
- `hdr` for a monitor: PQ and BT.2020 with 10 bit. The desktop keeps its colors, with `sdr_brightness` for its white, and a
  window with HDR has its real light. A fullscreen one goes to the monitor as it is. Pictures and recordings are as without HDR,
  and a night light works.
- `layout.span`, for one workspace or for all: a new window takes an empty monitor of the workspace, the focus goes over to its
  next monitor, and a balance or a layout is for all of them.
- The layout `columns` (`layout.default`, `subspace -l columns`): the windows of a subspace are columns side by side, wider than the
  monitor, a new window makes no other one smaller, and the view follows the focus. `node -r next` and `prev` step the width of a column.
- With `layout.span` the layout `columns` goes over all monitors of a workspace, if they have the same top and height: the focus, a
  move and three fingers go along all columns, and each monitor shows its part. When a monitor goes or shows another workspace, the
  others keep what they show. In the event stream the `monitor` of a window can then be another one than that of its `subspace`.
- The layout `canvas` (`layout.default`, `subspace -l canvas`): the windows of a subspace lie on a plane without an end, and it shows a part
  of it. A new window touches the focused one and moves no other. The view follows the focus, and three fingers (`gestures.follow_fingers`), a
  drag to the edge or `subspace -v DX DY` move it in each direction. `canvas.width` and `canvas.height` are the size of a new window.
- With `layout.span` the layout `canvas` is one plane over all monitors of a workspace, if they have the same top and height. It goes on
  at the next monitor, the view moves on all of them at once, and a window that you put on a monitor stays on it in the other layouts.
- `subspace -s` for two monitors that share their columns or one canvas is refused when it would move no window.
- `layout(NAME, function(area, windows) ... end)` in `init.lua`: a Lua function gives the tiled windows their boxes, for `layout.default`
  and `subspace -l NAME`. `even_columns`, `master_stack` and `centered_master` are in `contrib/plugins`.
- Tabs: several windows in one cell, below a flat row. By drag, click, command and the key `t` of `node --pick-place`, in each
  layout. A shell can write on the row or draw it alone. Off by default: `tabs.enabled`.
- `floating.snap`: a floating window that is dragged to an edge of the monitor fills that half, and dragged away it has its old
  size again. Off by default.
- `shalec node -t maximized` lets a window fill its monitor inside the gaps and below the bars, in each layout, and again brings it
  back to its place. `super+m` in the config that shale has by itself, and `state = "maximized"` in a rule. The maximize button of a
  program also works on its tile when the user pressed something in that window.
- `gestures.follow_fingers`: three fingers on a touchpad pull the next workspace in. Columns that go on at that side move first.
- `animation.workspace_change`: a key or a command slides or fades the old and the new workspace as one picture, on all monitors at once. A
  second key goes on from what is seen. Off by default.
- Zoom: a screen shows a part of itself up to 8 times larger, and the part follows the pointer, at once or smoothly.
- Borders with a gradient of up to 8 colors, for the focused, the other and the urgent windows, and by rule. They can fade to
  their next colors (`border.fade_ms`), show that a window is marked, protected, sticky or floating (`sticky_border_color` and so
  on), and turn slowly around the focused window (`border.turn_ms`). All of it is off until it is set.
- Seven more states of a window for its border, each with a color of its own that is off until it is set: it is being recorded
  (`recording_border_color`), it is private, it has the keys of the bindings, it is maximized, it keeps the session awake, it gets the
  focus with its monitor (`monitor_focused_border_color`), or its program does not answer (`unresponsive_border_color`). The event
  stream and Lua have `recording`, `keyboard_grabbed`, `keeps_awake`, `monitor_focused` and `unresponsive`.
- `dim_unfocused.fade_ms`: the dimming of a window without the focus comes and goes slowly. Off until it is set.
- `tilt`: turns the picture of a monitor by up to 5 degrees, for a tube that stands crooked.
- The plugin `restore` in `contrib/plugins`: after a login the programs of the last session start again, and their windows go to
  their old places.
- `on("exit", function() ... end)` in `init.lua`: runs once at a normal end of shale, before the windows go.
- `parent` of a window in the event stream: the window that a dialog belongs to.
- Wayland protocols: including session lock, screencopy,
  image-copy capture, DMA-BUF export, security context, xdg-activation, foreign toplevel,
  ext-workspace, tablet, pointer constraints, input methods, DRM lease, tearing control,
  explicit sync and color management. See `docs/wayland-protocols.md`.
- Xwayland support, including popups, override-redirect windows and window requests.
- Screen capture portal support, a `shale-session` launcher and a wayland-sessions entry.
- `--help` and `--version` for `shale` and `shalec`; logging at info level with
  timestamps and a rotated log file (`-l FILE`).
- Generated configuration and IPC reference.
- `make` targets for build, run, test, lint, check and sanitizer runs; a pre-push hook;
  a Nix flake with package, app and checks.
- The plugin `swallow`: a program that is started from a terminal takes the place of the terminal, which comes back when the program closes.
- A window has the `pid` of its process in the event stream, in `shale.get` and in the hooks.
- `label` for `bind()`, `gesture()` and `wm --bind`: what a key does, in words for people. `wm --binds` and `chain` in the event stream
  have it, so a panel says `Terminal` and not the command.
- `while_locked` for `bind()` and `--while-locked` for `wm --bind`: a key such as the volume runs its bind while the session is locked.
  No other bind does, and the lock program gets every other key.
- `input()` gives one keyboard its own `layout`, `variant`, `options`, `model` and `rules`. It takes the `identity` of a device too, which
  is in `query --devices`: one line reaches all devices of a keyboard, and two of one model differ by their serial number.
- `lid_closed`, `tablet_mode` and `on_battery` in the session of the event stream. A stage of `idle()` with `power = "battery"` or
  `"plugged_in"` counts only then. Shale hears of the battery from udev, and no longer looks for it every 10 s. This needs libudev.
- `input.enabled` turns a touchpad or another input device off, and `input.disable_with_mouse` while a mouse is there. The event stream
  has the devices, and `on("device", ...)` runs when one comes, goes or is turned off.
- `input.monitor`, for `input()`: the monitor that a touch screen or a tablet belongs to. With several monitors a touch screen that
  names none did nothing; the log says so now.
- A pen or a touch screen for another monitor: `input.map_keep_shape` keeps a circle a circle on a monitor of another shape.
  `input.map_size` and `input.map_position` give it a part of the monitor, with `actual` one as large as the device really is.
  `wm --map-position pointer|window|config` moves the part, which shows for a moment, and `query --devices` has it as `map`.
- `wm --keyboard-layout next|prev|NAME` changes the layout of the keyboards. `keyboard` in the session of the event stream has the
  layout, the ones to choose from, Caps Lock and Num Lock.
- `wm --stay-awake on|off|toggle` holds the session awake until it is let go. `held_awake` and `stay_awake` in the session of the event
  stream say that something, or this command, holds it.
- The errors of `config` in the event stream, which a shell shows, have also a bind whose command can never work, and a line for
  a monitor or a mirror that a new monitor refuses. Before, they were only in the log.
- `shalec monitor --awake false` turns a monitor off now, and `shalec monitor all --awake false` all of them. The next input wakes them,
  but not the release of the key that did it.
- For shells and plugins: the event stream has the `mode` of a monitor with its `refresh_rate`, its `window_area` (what the bars leave
  free), the `instance` of an X11 window, and `scratchpad` and `scratchpad_monitor` of a window. `shalec query --layer-surfaces` lists
  the bars and other layer surfaces, `shale.query` gives Lua the answer of `shalec query` as a table, and
  `shalec node --place X,Y,WIDTHxHEIGHT` puts a floating window at an exact box.
- `shalec workspace -f next`, `prev` and `last` change the workspace on all its monitors. `shalec workspace --close` and `--minimize`
  do it for all windows of a workspace; protected and sticky ones stay.
- `shalec node ID` takes a scratchpad window too: show it, close it, protect it, send it to a workspace, or give it a place of its own
  with `--place`. What it cannot do says why. Without an ID the one in front is meant, and no longer the tile behind it.
- `shalec node --override OPTION=VALUE` sets a rule option for one window alone, such as `opacity=0.8` or `private=hide`. It wins over the
  rules until `--clear-override`, and the event stream has it in `overrides`.
- `canvas.free_placement`: a window on a canvas stays where you drop it, with room around it, and goes to an edge only within 8 pixels.
  `shalec node -v DX DY` and `--place` move a tiled window there too, to the free place nearest to where it would land. Off by default.
- The event stream says when the lock program died: `lock_program` of the session is `gone`. docs/lua.md has a hook that starts it again.

### Changed

- **Breaking:** many settings, rule options, flags and fields of the JSON have a new name, one word for each thing. An old one gives an
  error with the new one. [removed.md](docs/removed.md) has the table.
- The color for a flag nearest to the end of a border is now that of protected, then sticky, marked and floating. Before, floating was
  the last one, then sticky, protected and marked. So a sticky window that floats has the color for sticky at the end.
- An unknown name of an animation is an error, in a setting, in a rule and over IPC. Before, the `default` animation ran.
- `shalec workspace -f NAME` goes to a workspace, and the number keys of the first config use it.
- Rendering moved to wlroots 0.20 (pinned to 0.20.3, with one patch) and a renderer of its own for the effects. A border is
  equally wide on all sides at each scale, and a small change under a blur draws only what is around it.
- A release build has its own wlroots in the binary.
- The old blur pipeline was removed.
- Performance: cached background blur for tiled windows, exact backdrop sampling under monocle,
  hashed config store, and one subscription write per event batch.
- IPC and state reads go through the monitor graph; monitors and desktops are heap-allocated.
- Test coverage: unit suites, headless contracts for IPC, multi-monitor, Xwayland, lock and
  capture, wire tests for each Wayland protocol, and a pixel test for blur damage.
- CI runs the `make` gates. The source tree is formatted with clang-format.
- Project history and the desktop setup moved to separate repositories.
- `node -v DIR` moves a tile over the one beside it, not over a nearer one that only touches its corner. So does a drag.
- A floating window that waits on a monitor of another size keeps the place of its middle there, not of its corner. The
  same when its monitor gets another scale or mode.
- A window that goes fullscreen is in front of the other windows, also when it floats.
- All windows of a layout change get their new size in the same frame, once each one that grows has drawn it, after 150 ms at most.
- Content is never stretched. While a window shrinks, its old picture fills the part that its new content leaves free.

### Removed

- `wm --load-state` (`-l`). It could not restore the tree and repeated `init.lua`. `wm --dump-state` stays.
- `shale-hkd` and sxhkdrc support. The built-in Lua binding core replaces them.
- The external rules command.
- SceneFX and the legacy blur pipeline.
- The letters of `node --pick-place`. A shell draws them, from `pick_place` in the event stream: the window that moves, the step, and
  the box of each key that works. The preview of the place stays.

### Fixed

- A window that has one size, a least or a largest one floats with a size that it takes, also in the scratchpad, when it comes out of the scratchpad
  or the tiles, or when a rule gives another `size`. Before, a small dialog could float in a large empty box.
- A Wayland window that asks for an extremely large least size no longer ends shale.
- Plugin `restore`: a window that opens before the plugin begins, in the first moment after the login, goes to its old place too.
- Two monitors with one canvas stay one also when a window closes while no monitor is connected. Before, with a workspace line such as
  `{ "laptop", "any" }` whose first monitor was never here, the windows of the other half were hidden and without focus after the
  first monitor came back, until the next command.
- In the open Overview Tab with Super, Ctrl or Alt runs its bind, so `super+Tab` closes the Overview that it opened. Before, it moved the
  selection. It still does so without a bind, and in the style `switcher`.
- The Overview in the style `switcher` is on the focused monitor alone, not across the edge between two monitors. Its windows are in the order of
  the last use, so a press and a release go back to the window before, and `current-workspace` takes only the workspace of that monitor.
- A program that draws its content in a surface of its own inside its shadow redraws only what changed. Before, its whole window was drawn for a blinking cursor.
- The event stream has the new place of a window out of view when a swipe or a drag to the edge moves a canvas, or a swipe moves a row.
- With `layout.span` a minimized window that is maximized shows and has the focus when you pick it, also when its monitor shows another
  workspace and another window was maximized there after it.
- While a panel has the keyboard, the focused monitor goes along when a row takes the focused window to the next monitor.
- On a canvas a window that gets the focus below a fullscreen window stays where it is, when it is in view. Before, the canvas went to
  the fullscreen one first, and over two monitors the window changed the monitor with each focus.
- A tile that you drop on another canvas lies over no window when two canvases become one at that moment.
- A floating window whose monitor is away is seen when it goes to fullscreen in a workspace over several monitors. It had the focus and
  was not drawn.
- A pseudo-tiled window in columns or on a canvas is out of view when nothing of the window itself is in view, not only when its cell is not.
- With `layout.span` `monitor -f` goes to a monitor also when the row has a fullscreen window on another one. Before, the row could take the
  window with the focus below that one, and the focus stayed there.
- With `layout.span` a new window goes to the monitor of a canvas that shows no window, also when windows of its subspace are out of view
  or on the next monitor.
- Two canvases that become one, as when a monitor comes back, move no window by a pixel.
- A canvas that had half of its monitor while another one was away does not come back a pixel off.
- A window that you put beside another one on a canvas touches it also when two canvases become one at that moment.
- `subspace -v` is refused for a part of a canvas that no monitor shows.
- With very many tiles in a small space each tile keeps a pixel. The last one could get none.
- A recording shows what moves behind a private window (`private = "hide"`). A video or a browser that was all behind it stood still.
- A picture of the monitor shows no window that is gone from below a private one (`private = "hide"`): hidden, closed or on another workspace.
- An urgent window that gets the focus only because its workspace shows keeps its mark until the first key, click or pointer move in it.
- What a program calls opaque but has not drawn is black. Before, pixels of the frame before stayed there.
- When shale itself gives the focus to a window of a row or a canvas over several monitors, as after `node -t floating`, all its windows
  and the focused monitor go along. Before, the windows stayed where they were and the event stream had other monitors for them.
- A window of such a row or canvas that leaves fullscreen comes back on its monitor, with the focus. Before, it could come back on the
  next monitor, below a fullscreen window there.
- A row over several monitors stands where it was after `outer_gap` changed and changed back. It went 1 px to the left when the focused
  column ended where two monitors meet.
- `node -r` with the width that a window of a canvas has already is no error.
- A window that is hidden while it changes its size does not keep its program waiting.
- A bar or a panel gets its size once, and again when it changes. Each other one that opened sent it again, a Qt shell drew all of its
  windows for that, and it could stand still for a second when the Overview opened.
- A menu in a row of columns no longer shows on the next monitor for a moment when its row stops and its program answers late.
- In HDR no wrong dots can stay at round corners and window edges after HDR starts, a new mode or a reset of the GPU.
- A window that a rule floats no longer takes a tile for a moment when it opens, which moved a row of columns.
- A row of columns and a canvas are at the same pixel again when their monitor goes and comes back.
- After another layout and back, a row of columns and a canvas show the same part again.
- `subspace -s` with a subspace whose row goes over another monitor shows the windows there. They had the focus and were not drawn.
- `node -z` on a window of another monitor no longer keeps the row under the focus from coming in view at the next `node -f`.
- A tap in the Overview does what a click does. A tap or a pen on a bar that takes the keyboard on demand gives it the keyboard.
- A pen press that goes on over another window keeps its coordinates, and a drag by finger starts at the finger.
- A window that is moved away from under a confined pointer lets it go. Before, the pointer stood still.
- Another button does not end the move of a window. A button that is pressed on the lock screen is released there too.
- A reload keeps the keyboard layout that you chose.
- A dialog that turns modal takes the keyboard from its own window only, and never brings a workspace. Elsewhere it is urgent.
- A second seat of a remote desktop keeps the pointer in a press, and has the keyboard again after the Overview.
- The switch row of the Overview opens with any number of windows.
- A bar that starts while no monitor is there stays on the first one that comes.
- A bind to a program that does not exist says so in the log.
- The session locks at once while another console is shown, and the lock screen can choose the shape of the pointer.
- After a swap or a circulate the next window opens beside the window with the focus. Before, it opened beside the one
  that had taken its old place, and `next`, `prev` and monocle counted from there.
- A preselected space that you chose is still chosen after a swap of two subspaces, and a new one is not chosen because
  an older one of the same window was. A split of a space that is too small for it leaves the space as it was.
- `shalec config -w WORKSPACE KEY VALUE` changes each monitor that shows the workspace at once, not only one.
- A window that leaves the scratchpad while it still comes in is drawn in its new place. Before, it stayed where the scratchpad had it.
- A focus does not draw a window again because another one between them is hidden.
- A tile ends at the edge of its monitor, with its shadow, also while it moves or grows. Before, the monitor beside it showed a part of
  it for a moment, and its shadow always.
- A command that focuses a window, a subspace or a monitor right after a swipe is not undone when the swipe comes to its end.
- A game gets the motion of a device that tells places, as the mouse of a VM, VNC or Moonlight: before, its camera stood still.
- A recording of a hidden window goes on after another window closed in the open Overview. Before, it could stop until a monitor drew.
- While the Overview is open or a window is dragged, a window that is no longer on the focused monitor does not keep the focus.
- After a reset of the GPU (a crash of its driver, some resumes) shale makes a new renderer, and all windows show again.
  Before, the monitors stood still for good.
- A real monitor takes a mode larger than its present one, and lights up again after `--enabled false`: by a command,
  a reload, a display tool or a plug-in.
- A pseudo-tiled window is pseudo-tiled again after fullscreen, and the event stream says so meanwhile. A fullscreen tile
  stays a tile when a drag of its tab is cancelled.
- A floating terminal does not get smaller with each unplug and replug. Its box is exactly the one from before.
- A box that a floating window gets while no monitor is connected counts from the monitor that it belongs to.
- A monitor keeps its name and `config_for()` settings of `init.lua` when it refuses the mode from there.
- Focus: focus after close, popup clicks, border clicks, pointer hits on monitors,
  floating focus and Qt X11 modal dialog activation loops.
- Rendering: window frames, borders and clipping, rounded corner order, live blur damage,
  floating geometry during resize and drag.
- Monitors: desktop and floating-window migration on unplug, and desktops kept across VT switches.
- Xwayland: child ownership, Wine popup lifetime and palettes, overlay pixels and input,
  startup without a startup command.
- xdg-shell: fullscreen requests, pending close, nonmodal dialogs in the tree and popup constraints.
- Input: unshifted keysym matching, Num Lock in chords, touch mapping and delivery, cursor shapes,
  idle activity from all seat input.
- IPC: event emission from the real tree sites, bspwm flag letters and `!` negation,
  a 1 MiB frame cap and UTF-8 validation.
- Child processes are reaped on every quit path.
- Lua: a reload builds each `animation()` from the built-in, so a field that `init.lua` no longer
  sets returns to its built-in value.
- At a scale that does not divide the monitor, its last row and column keep nothing of a window that was there.
- A zoomed monitor draws only when something changes, also while a program records it.
- Two monitors with the same EDID: the focus stays where it was when one is plugged in while a text console shows.
- shale stopped with the zoom or a region mirror of a turned monitor, and with a window that turns its own buffer.
- The open Overview follows a window that a command sends to another workspace, and a monitor that changes.
- A picture beside a private window has no old strips at a small zoom.
- The fade before a monitor turns off reaches over its last row and column too, at a scale that is not whole.
- At a scale that is not whole, a monitor at rest draws no frames while it is recorded and a window with a blur is on the monitor beside it,
  or hangs over its edge below a fullscreen window.
- A monitor that cannot light up, for example after a reset of the GPU while it was dark, does so with the new renderer or with a later input.
- A picture shows no line of a private window under a half-transparent border at a scale that is not whole.
- A recording shows a new `blur.*` setting also behind a window with `private = "hide"`. It kept the old blur until something moved there.
- Under a lock no frame draws a window: at a scale that is not whole, the last row and column could show one for a moment.
- The idle dim and the dark of the Overview reach over the last row and column of a scaled monitor.
- At a scale that does not divide the monitor, its windows keep their blur when the monitor beside it has one too.
- An X11 window whose least size is larger than the monitor where it waits has its box from before when its own is back.
- A window that is a tile for a moment and floats again has the size that its client draws, as a terminal with its cells.
- The cards of the open Overview move to their new places. Now and then they jumped there.
- The border of a floating window and of one in the scratchpad fits what its client drew, as a terminal with its cells, also after a small resize. The edges that a resize does not move stay where they are.
- A floating window stays on a monitor when a command moves it or its client makes it smaller, and one that shows only a corner belongs to a monitor with that corner. The focus went out of sight with it.
- A floating window that is a tile for a while floats again where it was, in the size that it had. It came back in the middle of the monitor.
- A window whose client cancels the drag of it, as of a browser tab, floats later where it would have before the drag.
- A floating window made smaller than its client can be has the size that the client draws, also after the first such resize.
- `restore` plugin: a reload of the config in the first seconds of a login no longer means that no program starts.
- The border of a floating terminal no longer trembles while the user makes it larger by an edge: it moves with each whole cell.
- A move with the keys ends when its window closes, leaves the tree or goes away with its monitor. When its target does, the
  mode is back at the choice of a target, and the preview follows a target that gets another box.
- Escape ends a chain and a key table also while Caps Lock or Num Lock is on.
- The press of a modifier alone, such as Shift for `shift+h`, no longer ends a chain of binds. The window gets it, and the
  time for the next key starts again.
- Around a fullscreen Wayland window that draws smaller than its monitor it is black. The windows behind it showed there.
  With `blur_xray` it is black also after an animation: the blurred wallpaper could lie over the black.
- A mirror is a monitor again when its source is disabled, or is unplugged while both are dark. It stayed black, and no monitor
  was left. A new mode, scale or place of a mirror, also from a display tool, no longer makes it half a monitor.
- `--position`, `position` of `monitor()` and a display tool take a place of at most 1000000 px, and `offset_dx`, `offset_dy`, `move_step` and
  `layout.min_window_*` have limits too. A monitor at a place that is too far away was gone.
- A second shale starts also when the first one hangs, and the start and a restart of Xwayland wait at most 5 s for the
  session bus.
- The programs that shale starts no longer have its log file open.
- Lua: `io.output` with a pipe is an error in a call, as `io.input` is, and a `dofile` that breaks in a call is in the list of config errors.
- The event stream and the answers of `shalec` show a broken title with the same text.
- A menu that was moved to stay on the monitor goes back to its place when its window moves away from the edge.
- A window that its program hides and shows again starts from nothing: it is not still minimized, a dialog does not slide in from its old place,
  its menus show also when it was a column out of view, and it has no effect of the rule for its old name.
- A minimized window that `node -g hidden=off` shows can be minimized again, and its program knows that it is seen.
- Two scratchpads that start at once keep their own names, also when the last one opens first. Before, the first window got the first name.
- An X11 window in the scratchpad that asks for another place keeps the one that shale shows, so its menus open there.
- A window that closes, or a workspace that goes or comes in the middle of a fade, goes on from what is seen. It was at full opacity for a moment.
- `node -k` ends a window whose process is gone or in a container. Before, it stayed, unseen and with the focus.
- `config_for()`, `shalec config -m` and `-w` refuse a setting that shale reads only for all of it, such as `zoom.max`. Before, they took it
  and it did nothing. The settings in docs/settings.md say for what each can be set.
- `node SEL -C` and `node SEL -i` act on the workspace of that node, not on the one with the focus. A flag or a level for an empty cell is refused.
- `input.tablet_monitor` takes the name and the identity of a monitor too, not only its connector.
- `shalec rule -a` refuses an option that shale does not know and a value that does not fit, as `rule()` does.

### Security

- A sandboxed program does not see the list of all windows (`ext_foreign_toplevel_list_v1`).
- Session lock keeps outputs covered and input confined until unlock, also when the locker dies.
- Privileged globals are hidden from sandboxed clients through security-context.
- Activation tokens need recent input; capture is revoked while locked.
- At a scale that is not whole, no pixel of what was there before stays at the edge of a window. After a switch it could
  show the color of the last window, in a recording also that of a window with `private = "hide"`.
