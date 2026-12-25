# IPC specification

This page specifies the `shalec` commands, their selectors and their output, for anyone who writes scripts, key bindings
or a desktop shell. The syntax and the selectors are modeled on bspwm's `bspc`. The socket, its messages and the full state
are in [the event stream](stream.md); a program can send the same arguments there in a `do` message, without `shalec`.

A change to a verb, a flag or a JSON shape updates this page in the same pull request. `make docs-check` compares the names
here with the code.

## 1. shalec

Each `shalec` call, such as `shalec node -f west`, sends one command over the event stream. The socket is the one in
`SHALE_STREAM`, or else the one in `$XDG_RUNTIME_DIR`.

| Exit status | Meaning |
|---|---|
| 0 | Done. The output holds the answer to a query, and is empty for most other commands |
| 1 | Refused, with the reason as one line on standard error. Also returned when shale is not running or exits before it answers |
| 2 | Wrong use of `shalec` itself, such as no arguments at all |

Error messages are written for people and may change. Only the exit status is a stable interface.

A command that specifies no action (`shalec node focused`) or has a surplus argument is refused. A refused command changes
nothing, with one exception: when a command has several flags, the flags before the refused one stay applied.

## 2. Limits

A command has 1 to 64 arguments of valid UTF-8, and at most 65535 bytes as a line of the stream. An answer can have any
length. A value or a list that is too long is an error; shale never truncates a value.

| Value | Limit in bytes |
|---|---|
| Name of a workspace, a monitor or a scratchpad; `monitor --mode`; `subspace -l` | 63 |
| Selector | 255 in total, 127 for each name in it, at most 11 parts between dots |
| `config` key | 127 |
| `config` value; `overview search`; `rule -a` pattern; `--bind` and `--unbind` combo; each argument of `--bind` | 255 |
| `rule -a` options, joined with spaces | 511 |
| `overview --filter`; `overview --style`; `rule -r` | 31; 15; 15 |

`--bind` takes at most 16 arguments.

## 3. Version

The JSON objects from `query -T`, `--effects`, `--perf` and `--blur` have a `version` field, currently **6**. `query --devices`,
`query --layer-surfaces` and `wm --binds` return arrays without one. The version increases when a field or a flag is removed or changes its
meaning. A new field does not raise it, so ignore fields that you do not know.

## 4. Selectors

A selector picks the target of a `node`, `subspace` or `monitor` command, as in bspwm. A node is a cell of the split tree (a
window or an empty cell) or a split.

| Form | Meaning |
|---|---|
| `focused` | The focused node, subspace or monitor. This is the default when the selector is omitted |
| `last` | The previously focused one (see the notes below the table) |
| `newest` | The most recently created node (node selectors only). A preselected space is as old as its cell |
| `biggest` | The largest node by area (node selectors only) |
| `next` / `prev` | The adjacent one in ring order |
| `west` / `east` / `north` / `south` | The node or the monitor on that side |
| `<NAME>` | A subspace or a monitor by name |
| `<NAME>.local` | Limited to the current monitor or subspace |
| `0x<ID>` | A subspace by its ID in hex (the `subspace` field of a window in the event stream), on any monitor. After an unplug, when two subspaces share a name, it still selects the right one |
| `<MONITOR>/<NAME>` | A subspace name on a given monitor. The monitor part can also be `focused`, `next`, `prev` or an ordinal such as `^2` |
| `.<modifier>` | A filter, such as `.floating`, `.tiled`, `.minimized`, `.urgent`, `.cell` or `.window` |
| `.[~\|!]<modifier>` | A negated filter: `~` or `!` (both are accepted) before any modifier requires it to be false, as in `next.local.cell.!minimized` or `focused.~tiled` |
| `.parent` | Node selectors only: one level up, to the split that the node is in. It comes last, and each repetition goes one split higher: `focused.parent.parent` |

Notes on `last`:

- A subspace that waits for its monitor and a monitor that is not in use are skipped.
- The subspaces of one workspace count as one.
- Without an earlier one, the command fails as it does for a name that does not exist.

Each part after a dot adds a filter: `next.local.cell.!minimized` is the next cell on this subspace that is not minimized.
A filter with no word before it applies to the focused node: `~floating` is the focused node, if it does not float.

The filters are `floating`, `tiled`, `minimized`, `urgent`, `cell`, `window`, `sticky`, `protected` and `marked`. A
scratchpad window is in no tree, so only its numeric ID selects it, or no selector while it has the focus.

A split has no ID of its own. Select it through a window in it, as in `node 12.parent -F horizontal`. Only `-r`, `-F`, `-E`,
`-B` and `query -T -n` accept a split. On a window or an empty cell, `-F`, `-E` and `-B` apply to the split that it is in,
while `-r` sets the node's own share in the split above it. A node that is in no split returns `the node is not in a split`.

A monitor can also be selected by its connector (`HDMI-A-1`) or by its identity, `<MAKE>:<MODEL>:<SERIAL>`. The identity stays
the same on any connector. A monitor without a usable EDID has the identity `unknown:unknown:<connector>`, and one without a
serial number `<MAKE>:<MODEL>:<connector>`; on another connector, these count as new monitors.

## 5. Commands

### `node` — windows and the cells of the tree

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | Focus a node, optionally by direction or selector. This restores a minimized window, as a click in a taskbar does; while the session is locked, the window stays minimized. While a bar or a menu takes all keys, the answer is `ok` and the last request waits. When no surface takes all keys any more, shale shows the window's subspace and focuses the window. A new window that would get the focus also counts as a request. A later `subspace -f` or `monitor -f` replaces the waiting request |
| `-w`, `--to-workspace` | `SEL` | Move the node to a workspace: `3`, or `desk/3` for that workspace's subspace on monitor `desk`. With `-w`, `-m` and `-n` the focused monitor stays the same: when the focused window leaves it, the keyboard focus goes to the next window there, or to none. With `-f` after the flag, the window keeps the keyboard focus and its new monitor becomes the focused one |
| `-m`, `--to-monitor` | `MONITOR_SEL` | Move the node to a monitor |
| `--tab` | `SEL` | Put a tiled node into the [tab row](windows.md#tabs) of a tiled target, right after it. The target can be a single window. Refused unless `tabs.enabled` is set there |
| `--untab` | | Take the window out of its tab row and place it beside the others. Refused while the window is fullscreen |
| `--tab-show` | `next\|prev` | Show another tab of the row and focus it. After the last tab comes the first |
| `--tab-order` | `N\|next\|prev` | Move the tab to another position in its row, counted from 0. An `N` past the end selects the last position |
| `-n`, `--to-node` | `SEL` | Move a tiled node beside a tiled target, on the target's subspace. Refused when the target has no room for two windows of the minimum size (`layout.min_window_*`) |
| `-s`, `--swap` | `SEL` | Swap the positions of two tiled nodes in their trees. Each window keeps its effects, level and flags |
| `-g`, `--flag` | `FLAG[=on\|off\|toggle]` | Set `minimized`, `sticky`, `protected`, `marked` or `urgent` |
| `-l`, `--level` | `below\|normal\|above` | Set the stacking order among the tiles, or among the floating windows: below the others, between them or above them. A floating window is always in front of the tiles |
| `-t`, `--state` | `tiled\|pseudo_tiled\|floating\|fullscreen\|maximized` | Set the window state. After `fullscreen` or `floating`, a tiled window returns to its tile, and a window that floated before floats at its old place again. Under a fullscreen window the other windows keep their size; they fill the space that a newly floating window leaves. `maximized` fills the monitor except the bars, keeping the border and `outer_gap`, and the window again returns to its place afterwards; see below. A `pseudo_tiled` window has a tile and sits in its middle at its floating size, clipped to the tile |
| `-p`, `--preselect` | `[~]DIR` | Reserve space for the next window on that side of a tiled window or a slot; `~` cancels it. See [preselection](#preselection) below |
| `-o`, `--preselect-ratio` | `RATIO` | Set the split ratio (0.0-1.0) of the preselection, on the same nodes as `-p` |
| `-r`, `--ratio` | `RATIO\|next\|prev` | Set the node's share in its split (0.0-1.0). The other children share the rest in their current proportions. `12.parent` is the split that window 12 is in, relative to its own siblings. In the columns layout a column's share is its width, and no other column changes. On a canvas the share is the window's width. `next` and `prev` select the next larger or smaller width from `columns.widths`, and are refused in the other layouts. A Lua layout ([`layout()`](lua.md#layouts)) shows no split and refuses both forms |
| `-v`, `--move` | `DX DY\|DIR` | Move a node. See [moving with `-v`](#moving-with--v) below |
| `--place` | `X,Y,WIDTHxHEIGHT` | Give a floating window an exact box, including its borders, in one step. Each part is in pixels or `%`, as in the rule options `size` and `position`: measured from the top left of the subspace without the bars, with a negative `X` or `Y` counted from the right or the bottom. `0,0,50%x100%` is the left half and `100%,0,50%x100%` the right half. The box may lie partly outside the monitor. With [`canvas.free_placement`](windows.md#canvas-layout) this also works for a window on a canvas, which goes to the nearest free place and is at most as large as the view |
| `-D`, `--drop` | `SEL north\|south\|east\|west` | Drop a tiled node on that edge of a tiled target, exactly as a drag does, so that it goes beside the target. Refused when it is already there, when no split fits, or when the target is in a Lua layout. To drop on the middle, use `-s` |
| `-z`, `--resize` | `SIDE DX DY` | `SIDE` is `west`, `east`, `north` or `south`; `left`, `right`, `top` and `bottom` mean the same. Resize a floating window on that side, or move the tile edge on that side so that only the two tiles at that edge change size (`DX`, `DY`: pixels, -1000000 to 1000000). Between two columns of the columns layout only the left column changes. On a canvas only this window changes, and it pushes what is in its way. In a [Lua layout](lua.md#layouts) all windows at that edge change. An edge stops at the minimum window size. Refused for a tile in `monocle`, which shows no edge |
| `-F`, `--flip` | `horizontal\|vertical` | Reverse the order of the children in the split and in all splits below it that have this direction, as `split` in [`query -T`](#query--t) names it: `horizontal` reverses top and bottom, `vertical` left and right. A preselection of that direction turns to the other side. Each child keeps its share |
| `-E`, `--equalize` | | Give all children of a split the same share, and do the same in all splits below it. `.parent` up to the top split covers the whole subspace |
| `-B`, `--balance` | | Give every cell below a split the same area. With `layout.span` this covers all monitors of the workspace |
| `-C`, `--circulate` | `forward\|backward` | Rotate the order of the windows on the node's subspace without changing the splits |
| `-c`, `--close` | | Ask the application to close the window. A `protected` window refuses with an error; `-k` still works |
| `-k`, `--kill` | | Kill the window's client with `SIGKILL`. A Wayland client also loses its connection, so the window always goes away. Returns an error for an X11 window whose process cannot be reached |
| `-i`, `--insert-slot` | | Put a slot beside the node, or at the selected place. Refused without room for two |
| `--pick-place` | `[DIR]` | Move a tiled node to another place with two keys. See [pick-place](#pick-place) below |
| `--split` | `DIR COUNT` | Divide the selected cell into `COUNT` equal cells along `DIR`. The window stays in one of them and the others are slots. In a split of that direction they become more children of that split; otherwise they get a split of their own |
| `--override` | `OPTION=VALUE` | Set a [`rule()`](windows.md#rules) option for this window alone, at once: `opacity`, `corner`, the `blur` options, `dim_unfocused`, `border` and its colors, `private`, `idle_inhibit`, `activation` and `animation`. It overrides all rules, lasts until the window closes, and appears in the window's `overrides` in the event stream. Other options are set by other `node` flags, and the error names the right one |
| `--clear-override` | `[OPTION]` | Remove one override, or all of them without an `OPTION`, so that the rules apply again |

A window keeps one ID from the moment it opens until it closes. `query` and the [event stream](stream.md) report the same ID,
one in hex and one in decimal, and `node` accepts both. An empty cell and a preselected space also have an ID, shown by
`query -T`; a split has none.

A direction starts at the focused window and considers what is on the same monitor. A window that overlaps the focused one on
the other axis comes before a diagonal one. The search stays on the monitor, unless `navigation.cross_monitor` is set, or
`layout.span` for the monitors of the workspace. `.local` keeps it on the subspace, and `.tiled` leaves floating windows out.

#### Preselection

`-p` reserves a space on one side of a tiled window or a slot. The preselection ends:

- when its window leaves the tree;
- when a window, a slot or a spacer takes the space (`-n`, `-s` or `-i` aimed at the space, or a new window) or moves next to
  its window;
- with `-C`.

A window that takes the space leaves no empty cell behind. The preselected space itself accepts no `-p` or `-o`; a slot from
`-i` does.

#### Moving with `-v`

- `DX DY` (pixels, -1000000 to 1000000) nudges a floating node, and with
  [`canvas.free_placement`](windows.md#canvas-layout) also a node on a canvas. That node goes to the free place nearest to where it
  would land, so it can pass a window that is in the way.
- `DIR` (`west`, `east`, `north` or `south`) moves the node as a mouse drag does. A tiled node moves to the near edge of its
  neighbor, swaps with the neighbor when it is already there, and at the monitor edge crosses to the adjacent monitor. An empty
  subspace there takes it as a whole.
- In the columns layout, `west` and `east` move the node between columns. A node alone in its column passes the next column;
  otherwise it gets a column of its own.
- On a canvas the node moves to the next free place on that side. It moves to another monitor only on
  [a canvas that spans several monitors](windows.md#one-canvas-over-several-monitors).
- A floating node moves by `move_step` pixels.

#### Pick-place

`--pick-place` moves a tiled node with two keys:

1. The first key (`h`, `j`, `k`, `l` or an arrow) selects the target: the nearest tiled window on that side, or else the next
   monitor. The drag preview highlights its middle.
2. The second key selects the place there: a direction for that edge, `Space` or `Enter` to swap with the target, or `t` to join
   the target's [tab row](windows.md#tabs) when tabs are enabled.

`BackSpace` goes back to the first key, and `Escape` cancels. With `DIR`, the target is already selected and one key is left.
Shale draws no key letters; a desktop shell draws them from [`pick_place`](stream.md#objects) in the event stream.

#### Floating, sticky and maximized windows

A floating window can lie across monitors or partly outside them. It belongs to the monitor that contains its center, or, while
its center is on no monitor, to one that shows a part of it. No command moves it off all monitors. When its monitor is unplugged
and the window moves to a monitor of another size, its box is scaled and pulled into view. When its monitor is reconnected, it
gets its old box back, unless it was moved in the meantime.

A `sticky` window floats and appears on every subspace that its monitor shows. On another subspace it has the focus when the
user gives it the focus, or when no other window is there; then `node -c` closes it, as it closes any focused window. While it
is fullscreen it stays on its own subspace. `sticky=off` leaves it on the subspace where it is, and a state with a tile ends
sticky.

A `maximized` window fills its monitor below the bars. A tile keeps its place in the tree, its column and its spot on a canvas,
and no other window moves. Meanwhile the other tiles on that monitor are hidden, and floating windows stay above it.

- These end it: `-t maximized` again; `-t tiled`, `pseudo_tiled` or `floating`; focusing another tile on that monitor.
  Focusing a floating window, another workspace or another monitor does not end it.
- These end it first and then act: `-v`, `-r`, `-z`, `-s`, `-D`, `--pick-place` and a mouse drag.
- With `-w` and `-m` the window stays maximized. Under `fullscreen` it stays maximized, and shows so again afterwards.
- A maximized floating window hides nothing, and keeps the box that it returns to.
- An application can maximize its floating window at any time. A tile is maximized at the application's request only after a
  click or key press in the window since it opened, so no application can cover the others on its own. An application can
  always end it.

A slot (`-i`, `--split`) is an empty cell that the next window fills. A spacer (`subspace --add-spacer`) stays empty until it
is focused or removed.

### `subspace` — the subspaces of a monitor

A subspace is the part of a workspace on one monitor. A command applies to the subspace named before the flags, or to the
focused one; after `-f`, it applies to the subspace that `-f` shows.

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | Focus a subspace. The other monitors show the rest of its workspace. A subspace that has never been opened opens on the focused monitor |
| `-s`, `--swap` | `SEL` | Swap the windows of two subspaces. The names, the order and the layouts stay. Refused for two subspaces that share their columns or one canvas, where no window would move |
| `-l`, `--layout` | `tree\|monocle\|columns\|canvas\|NAME\|next\|prev` | Set the subspace's layout. `NAME` is the name of a [`layout()`](lua.md#layouts) in the config. `next` and `prev` switch between `monocle` and the layout in `layout.default`, or `tree` when that is `monocle`. With `layout.span`, this applies to all subspaces of the workspace |
| `-v`, `--pan` | `DX DY` | Show another part of a [`canvas`](windows.md#canvas-layout): `DX` view widths to the right and `DY` view heights down, each from -1000 to 1000. Refused in the other layouts, under a fullscreen or a maximized window, and when the view is at its end |
| `--add-spacer` | `[NODE_SEL]` | Put a spacer beside the selected node, or beside the subspace's focused node. Refused without room for two |

### `monitor` — the monitors

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | Focus a monitor |
| `-n`, `--rename` | `NAME` | Rename the monitor |
| `--mode` | `WxH[@RATE[Hz]]` | Set the mode. Selects the nearest advertised rate within 0.5 Hz, or else tries a custom mode |
| `--scale` | `FACTOR` | Set the scale |
| `--position` | `X,Y` | Set the monitor's position in the layout, each number from -1000000 to 1000000. Its floating windows keep their place on it |
| `--transform` | `VALUE` | Set `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, or `flipped-270` |
| `--vrr` | `off\|on\|fullscreen` | Variable refresh rate: never (default), always, or only while a fullscreen window is on this monitor. See the notes below |
| `--enabled` | `true\|false` | Turn the monitor on or off |
| `--awake` | `true\|false` | `false` turns the monitor's power off now, until the next key, button, touch or pointer movement. `true` turns it on again. `shalec monitor all --awake false` applies to all monitors; `all` accepts no other flag |
| `--primary` | | Make this monitor the primary one: its EDID identity moves to the front of the `monitor.primary` list, and the rest of the list stays for when it is gone. The primary monitor shows the lock prompt, and a desktop shell should treat it as the main one |
| `--mirror` | `SRC_SEL\|off` | Show the image of `SRC_SEL` on this monitor. The mirror leaves the layout: its subspaces move to other monitors as after an unplug, its bars close, and applications see one monitor. It shows the whole image, with black bars when the aspect ratios differ. `off` makes it a normal monitor again. While the session is locked, a mirror stays black until its source shows the lock |
| `--zoom` | `+\|-\|N\|off` | Magnify part of the monitor `N` times, up to [`zoom.max`](monitors.md#zoom), or by half a level more or less |

- All monitor settings in one command are checked and applied together. The last enabled monitor cannot be turned off, and
  `--enabled false` accepts no other flag.
- A monitor put to sleep by `--awake false`, `idle()` or a program such as wlopm is asleep, not disabled. It keeps its
  subspaces, accepts every change and stays asleep, even with `--enabled true`. A new mode takes effect when it wakes; other
  changes apply at once. The [event stream](stream.md#objects) reports this as `awake`.
- With `--vrr fullscreen` the refresh rate stays fixed while the monitor is locked, has the Overview open or is a mirror, and
  for a window that only overlaps it from another monitor.
- Without VRR support, `on` and `fullscreen` fail with `<CONNECTOR> has no variable refresh rate`. When the monitor rejects the
  change, it keeps its current rate. The log reports this once, and shale tries again with the next change of setting or mode,
  or when a fullscreen window appears or goes away.
- A wlr-output-management tool that turns adaptive sync on or off sets `on` or `off`. One that only changes something else
  leaves `fullscreen` as it is.
- A disabled monitor and a mirror keep their name, subspaces and windows, and can still be selected by name, connector or
  identity. If another monitor takes the name in the meantime, the name selects that monitor.
- Focusing a monitor that is not in use (a subspace waits for it) fails with `the monitor is not in use`. So does focusing its
  subspaces and windows.
- A monitor placed over a larger one becomes a mirror of that region. `--position` moves it away again; `--mirror off` does
  not. A monitor whose whole image is mirrored by another cannot become a mirror itself: it is placed beside the others.
- A mirror accepts a new mode, scale or position and stays a mirror. When its source is disabled or unplugged, it becomes a
  normal monitor again.
- A monitor that was a mirror or disabled returns to its previous position, or to the one it was given since. A monitor that
  was never placed goes beside the others. The position in the config wins when the monitor is enabled again, and it is the
  only position kept after an unplug.

### `workspace` — a workspace on all its monitors

| Flag | Args | Description |
|---|---|---|
| `-a`, `--show` | `NAME` | Show the workspace on each monitor that has a subspace of it. The focus stays on the focused monitor, even when that monitor has none |
| `-f`, `--focus` | `NAME` | Go to the workspace: show it and focus it. Equivalent to `subspace -f NAME` |
| `-f`, `--focus` | `next\|prev\|last` | Go to the next or previous workspace in config order, or back to the last one, and show it on all its monitors. `subspace -f next` changes only one monitor. `-a` accepts these words too |
| `--close` | `[NAME]` | Ask the applications to close all windows of the workspace, on all its monitors, including minimized ones. Without a name, the focused workspace. Protected and sticky windows stay. Refused when no window can close |
| `--minimize` | `[NAME]` | Minimize all windows of the workspace, on all its monitors. Without a name, the focused workspace. Protected, sticky and already minimized windows stay as they are. Refused when no window can be minimized |

`workspace()` in the [configuration](monitors.md#workspaces-and-monitors) defines which workspaces exist and on which
monitors. No command changes that.

### `query` — what the event stream does not have

Windows, monitors, subspaces, workspaces and the focus are in the [event stream](stream.md). A script that needs them once
runs `shalec watch --once`.

| Flag | Args | Description |
|---|---|---|
| `-T`, `--tree` | | The selected part of the tree as JSON |
| `--devices` | | The input devices as JSON: `name`, `identity`, `type`; `settings` with the values in effect, without their `input.` or `keyboard.` prefix (only those the device supports); and `unsupported` with what is set for this device or type but not supported by it. A touchscreen and a drawing tablet also have `map`: the `{"x","y","width","height"}` area in the layout that the next stroke uses with `input.map_size`, or else `null` |
| `--layer-surfaces` | | The bars, wallpapers, menus and other layer surfaces as JSON, oldest first: `namespace`, `layer` (`background`, `bottom`, `top`, `overlay`), `monitor` and `box`. With `-m`, only those of one monitor. [`animation.layer.<namespace>`](settings.md) uses the namespace |
| `-m`, `-w`, `-n` | `SEL` | Only what is on this monitor, workspace or node |
| `--effects` | | The effect settings as JSON |
| `--perf` | | Frame timing as JSON; see [`query --perf`](#query---perf) below |
| `--blur` | | The blur state as JSON; see [`query --blur`](#query---blur) below |

`-T` without `-n` contains only the tiles. A floating or fullscreen window is not in it, and the place that such a window keeps
in the tree shows in no query. `query -T -n <ID>` includes it.

#### `query --perf`

- Uptime, frame count, fps, and the average and maximum `wlr_scene_output_commit` time in µs.
- `blur_nodes_active`: the number of visible blur nodes, where the node and every scene ancestor are enabled.
  `blur_nodes_cached`: how many of them sample the preblurred background cache.
- `card_rebuilds`: how often an Overview card was rebuilt for new content of its window. `card_textures`: how often a card got
  another texture.
- `context_returns`: how often shale released the EGL context so that the driver frees its copies of client pixels (once
  per 16 MB).
- `monitors`, by connector:
  - `frames_rendered`, which stays still while nothing on that monitor changes;
  - `commits_refused`, the number of failed frame commits (see [known issues](known-issues.md));
  - `refreshes_missed`, how often the frame after a failed commit showed later than the next refresh.
  - A mirror also has `mirror_of` (its source's connector), `mirror_showing` (whether it shows the image), `mirror_frames` (its
    own frames) and `mirror_region` (the part of the source it shows, `null` for all of it).
- `windows`, keyed by the `id` from the [event stream](stream.md#objects): `commits`, how often each window has sent new state,
  not counting its subsurfaces. The window that keeps a monitor busy is the one whose count goes up.

#### `query --blur`

- The folded global kernel: `folded_strength`, `passes`, the fractional `radius`, and `reach_px`, the sample reach.
- The background cache state of each monitor. `background_cache` is true only while a visible node reads the cache.
- The counters `frames` and `background_rebuilds`.
- One entry per visible blur node (a window or a layer surface, where the node and every scene ancestor are enabled), with:
  - `path`: `cached`, `cached:xray`, or `live:<reason>`, where the reason is `animating`, `no-background-cache`,
    `cross-output`, `backdrop-in-reach`, `reduced-strength` or `layer-surface`;
  - `blocked_by`, for `backdrop-in-reach`;
  - `frames.live` and `frames.cached`: the frames whose damage reached the node, re-blurred or served from the cache.

Changes of `path` are also logged at debug level (`shale -d`) as `blur: window 0x… (app) old -> new`.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | Add a rule; the pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | Remove one rule by index, or all rules |
| `-l`, `--list` | | List the active rules |

The pattern and the options are those of [`rule()`](windows.md#rules), written as `key=value`. Effects and the border also
change windows that are already open.

### `config` — settings

```
shalec config <KEY> [VALUE]           # get or set, at once
shalec config -m <SEL> <KEY> [VALUE]  # for one monitor
shalec config -w <SEL> <KEY> [VALUE]  # for one workspace
shalec config -i <DEVICE> <KEY> [VALUE] # for an input device: its identity, its name, or type:TYPE
```

The settings are listed in the [configuration reference](settings.md). Its **Also for** column says which of them accept `-m`
and `-w`; any other setting is refused with these flags. A value for a workspace wins over one for the monitor, which wins over
the global one. For an [input device](settings.md#keyboard-and-input-devices), a value for its identity wins over one for its
name, then its type, then the global one. The device does not have to be connected.

### `wm` — shale itself

| Flag | Args | Description |
|---|---|---|
| `-q`, `--quit` | | End the session |
| `--bind` | `COMBO [--label TEXT] [--while-locked] [--repeat-delay MS] [--repeat-interval MS] -- CMD...` | Add a key binding, which shale runs itself |
| `--label` | `TEXT` | With `--bind`: a description of the binding for people, 1 to 127 bytes, such as `Terminal`. A shell panel that lists key bindings shows it |
| `--while-locked` | | With `--bind`: the binding also runs [while the session is locked](#key-bindings-that-work-while-the-session-is-locked) |
| `--repeat-delay` | `MS` | With `--bind`: the time before the first repeat; `0` turns repeat off |
| `--repeat-interval` | `MS` | With `--bind`: the time between two repeats |
| `--unbind` | `COMBO` | Remove a key binding |
| `--binds` | | All active key bindings as JSON: `[{"keys":"super+q","command":"node -c"}, ...]`. `keys` is the `COMBO`; `command` holds the arguments separated by spaces. A binding with a label also has `label`, one that runs under the lock `while_locked`, and one with its own repeat `repeat_delay_ms` and `repeat_interval_ms` |
| `--stay-awake` | `on\|off\|toggle` | Keep the session awake, as a window playing a video does: no `idle()` stage runs, and no idle program such as `swayidle` is told about idle time. It lasts until `off`, also across a reload, but not while the session is locked. The [session](stream.md) has `stay_awake` for this and `held_awake` for anything that keeps it awake |
| `-i` | `DEVICE` | Before `--map-position`: only this [input device](settings.md#keyboard-and-input-devices), as in `config -i` |
| `--map-position` | `pointer\|window\|config` | Move the area of the monitor that a drawing tablet or a touchscreen covers ([`input.map_size`](settings.md#a-tablet-for-another-monitor)) around the pointer or the focused window, or back to `input.map_position`. The area stays on its monitor. Without `-i`: every device that has such an area on that monitor. Refused when no area moves |
| `--keyboard-layout` | `next\|prev\|NAME` | Switch to another layout of `keyboard.layout`. `NAME` is its name in the [session](stream.md), such as `German`, or its code in the setting, such as `de`. All keyboards with these layouts change, except virtual ones |

**A plain `shalec` command.** For a binding such as `shalec node -f west`, shale runs the command itself: no shell, no process,
and no `shalec` on the `PATH`. The key's action is complete before the next key is handled. The output is discarded. A command
that can never work, such as one with an unknown flag, appears in the errors of [`config`](stream.md) in the event stream, so a
shell can show it. A command that fails only this time, such as when there is no window on that side, appears only in the log.
A command that contains anything for a shell (a quote, `$`, `|`, `;`, `*`, ...), and `watch` or an option such as `--version`,
runs as a process.

**Chains and tables.** A key binding has up to eight chords. `;` between them makes a chain that runs once, and `:` a key
table that stays active until Escape:

```lua
-- super+w, then s; swap monitor 2/subspace 2 with monitor 1/subspace 3.
bind("super+w;s", "shalec subspace ^2/2 -s ^1/3")

-- super+w, then h/j/k/l; remain in this table for more h/j/k/l presses.
-- Escape leaves the table.
bind("super+w:h", "shalec node -f west")
bind("super+w:j", "shalec node -f south")
bind("super+w:k", "shalec node -f north")
bind("super+w:l", "shalec node -f east")
```

A chain ends after `bindings.chain_timeout_ms` without the next key. Pressing a modifier alone, such as Shift for the next key,
does not count as a key of the chain; it only restarts the timer. `@` before a chord binds the key's release, with the
modifiers held at that moment. `~` passes the key to the client as well; without it, the client receives neither the press nor
the release.

**Mouse, lid and tablet mode.** A chord can end with one of these names in place of a key. When a binding handles the event,
no window receives it:

| Name | When |
|---|---|
| `button_left`, `button_right`, `button_middle`, `button_side`, `button_extra`, `button_forward`, `button_back`, `button_task` | On press; `@` and `~` work as for a key |
| `scroll_up`, `scroll_down`, `scroll_left`, `scroll_right` | On each wheel step, or every 40 units of a finger scroll. The rest of that finger movement goes to no window either |
| `lid_open`, `lid_close`, `tablet_mode_on`, `tablet_mode_off` | On the change, also in a locked session. They take no modifier and no chain |

```lua
bind("super+scroll_up", "shalec subspace -f prev")
bind("button_side", "shalec overview toggle")
bind("lid_close", "latticectl lock")
```

**Gestures.** `gesture("swipe:3:left", ...)` and `wm --bind swipe:3:left -- CMD...` are equivalent: a gesture is listed among
the key bindings. It runs once, after the fingers have moved 80 units or a pinch has changed the scale by a fifth; a shorter
gesture runs nothing. A gesture in a direction that is not bound goes to the window from its start, with all of its movement,
and so does a hold. Gestures also run in the Overview, so the gesture that opens it can close it.

**Swipes that follow the fingers.** With `gestures.follow_fingers` (off by default), a three-finger swipe to the side pulls the
monitor's next or previous workspace in, following the fingers one to one:

- The switch completes when the fingers lift past the halfway point, or after a fast swipe; otherwise the workspace springs
  back. Adding or lifting a finger counts as a release.
- After the last workspace comes one that is not open yet, if there is one. If there is none, the windows move slightly and
  spring back.
- The workspace's parts on other monitors slide in at the same time. Sticky windows and scratchpads stay in place.
- The focus, the bars and the event stream change once, at the end. A lock, the Overview, an unplug or a command that changes
  the workspace cancels the swipe and returns to the start. A key or a click after the release reaches the new workspace.
- `animation.workspace_change = "slide"` gives a key or a command [the same animation](monitors.md#workspace-change-animation).
- In the columns layout the fingers scroll the columns while a column on that side is not fully in view. On release, the column
  nearest to where they would come to rest gets the focus, so a fast or long swipe passes several. When all columns on that side
  are in view, or a fullscreen or maximized window is in front, the swipe pulls in the workspace.
- On a canvas with a window, the fingers pan the view, also vertically and diagonally. It stays where the fingers lift.
- With the animation `none`, or one that gives `show` no time, the windows still follow the fingers and reach their place at
  once on release.
- A direction that has a `gesture()` of its own runs that gesture. Vertical swipes go to the window, except on a canvas.

A button or scroll that no binding waits for does not end a chain. In the Overview, during a drag, on the lock screen and while a
window has inhibited shortcuts, buttons and scrolling work without bindings.

A binding fires once per press, unless `bindings.repeat_delay_ms` is above 0. `--repeat-delay` and `--repeat-interval` set the
repeat of one binding, and `--repeat-delay 0` turns it off. Any key release, Escape in a key table, and the lock stop a repeat.

#### Key bindings that work while the session is locked

While the session is locked, the lock program receives every key and no key binding runs. A binding with
`while_locked = true` runs anyway, for volume, brightness and media keys:

```lua
bind("XF86AudioRaiseVolume", "wpctl set-volume @DEFAULT_SINK@ 5%+", {while_locked = true})
bind("XF86AudioPlay", "playerctl play-pause", {while_locked = true})
```

- It must be one key with its modifiers, optionally with `@` or `~`. A chain, a key table, a button, a scroll and a gesture are
  refused. Lid and tablet-mode bindings need no flag: they always run.
- The lock program does not receive this key, unless the binding has `~`. So never set this on a key that can be part of a
  password.
- The lock stays as it is: no window appears, and no window receives a key. A window that the command opens is there after the
  unlock.
- Anyone at the locked machine can run the command. Never set this on a command that unlocks, shows something private or opens
  an application.

### `scratchpad` — windows shown on demand

A scratchpad is a window that one key shows above all others and hides again, such as a drop-down terminal.

```
shalec scratchpad toggle [NAME|last]
shalec scratchpad hide [NAME]
shalec scratchpad cycle
shalec scratchpad move [NAME]
```

- A scratchpad window is in no tree. The first window of a program that `toggle` started is one when it opens within 10
  seconds, unless it is a dialog or a rule gives it another `state`. `move` or a rule with `state=scratchpad` makes any other
  window one. A program that opens a splash window first needs that rule for its main window.
- One scratchpad shows at a time, above all other windows. It hides when another window gets the focus.
- Its dialogs hide and return with it, on the monitor where it shows, and the dialog that had the focus gets it again. A dialog
  that opens while they are hidden stays hidden with them and is marked urgent. `node -f` on a hidden dialog shows them all.
- `toggle` starts the command of that name (`scratchpad.command.NAME`, up to 16) when the scratchpad has no window yet. Names
  are case-insensitive.
- Each window gets the name of the command that started it, even when two start at once and the second opens first. Shale
  identifies the window by its process, or by the `XDG_ACTIVATION_TOKEN` in the command's environment, as with `footclient`. A
  window that has neither needs the rule, and gets the oldest launch of the last 10 seconds.
- `move` turns the scratchpad in front into a normal window on this subspace, and `toggle` then focuses it. When another window
  is in front, `move` makes that window a scratchpad, under the name it had before, or else its app ID.
- `node` selects a scratchpad window by its `id` from the event stream, and without a selector selects the one in front, as for
  any focused window. `-f` shows it, `-c` and `-k` close it, `-g` sets `protected`, `marked` and `urgent`, `-w` and `-m` move it
  out to a workspace or a monitor, and `--place` gives it a box that it keeps as a scratchpad. `--override` and `--clear-override`
  work as on any window. The other flags return an error that explains why they do nothing.
- Without a selector, `-p`, `-o`, `-r`, `-F`, `-E`, `-B`, `-C`, `-i` and `--split` apply to the tile behind it.

### `overview` — all windows at a glance

The Overview shows the windows of all workspaces at once, with live previews. A thumbnail is a workspace in it, and a card is a
window in it.

```
shalec overview [toggle|open|close]
    [--style workspaces|windows|switcher]
    [--filter all-workspaces|current-workspace|current-app]
    [--reverse]
shalec overview select NODE
shalec overview search TEXT
```

| Style | What it shows |
|---|---|
| `workspaces` | On each monitor, its workspaces as thumbnails, each a small copy of the monitor. The current one is in the middle |
| `windows` | On each monitor, the windows of all its workspaces, in rows |
| `switcher` | One row of windows in the middle of the focused monitor, ordered by last use. The first `open` selects the window used before the focused one, and each further `open` moves on by one, or backwards with `--reverse`. `toggle` closes it. Releasing `overview.switcher_release_key` switches to the selected window, so a quick press and release returns to the previous window |

A minimized window also has a card, and selecting it restores the window. Scratchpad windows have no card. The Overview also
opens with no windows, and stays open when the last window closes.

Without `--style`, the style is [`overview.style`](settings.md#scratchpad-bindings-session-and-idle).

Clicking a card switches to its window, middle-clicking closes it, and clicking outside all cards leaves the Overview. In the
`workspaces` style you can also:

- click a thumbnail outside its windows to go to that workspace;
- drag a window to another workspace, on any monitor;
- use the wheel or two fingers to bring the next workspace to the middle when not all of them fit. Each key that moves the
  selection does the same;
- see windows that overlap, such as in `monocle` or floating ones, laid out side by side;
- see all columns of the columns layout, scaled to fit.

The bar and everything else in the `top` and `overlay` layers stays above the Overview, and the pointer works on them. A
launcher that takes all keys receives them. The Overview's keys:

| Key | What it does |
|---|---|
| Arrows, Ctrl+H/J/K/L, Tab, Shift+Tab | Move the selection |
| Enter | Switches to the selected window |
| Escape | Clears the search, or leaves the Overview when the search is empty |
| A character | Adds the character to the search, as `overview search` with the longer text |
| Backspace, Ctrl+Backspace | Deletes the last character of the search, or all of it |
| Another key with Super, Ctrl or Alt | Runs its key binding, so the binding that opened the Overview closes it with `toggle` |

In the `switcher` style nothing is typed: H/J/K/L move the selection without Ctrl too, and Space switches to the selected
window. No window receives keys while the Overview is open. As soon as it starts to close, keys and key bindings work as usual
while the previews fade out, and `toggle` opens it again. The pointer works once they are gone.

The settings are the [`overview.*` keys](settings.md#scratchpad-bindings-session-and-idle).

`select` and `search` work while the Overview is open. `select` moves the selection to a window's card. `search` keeps only the
windows whose title or app ID contains the text, on top of `--filter`. In the `workspaces` style, the other windows stay in
place, dimmed, and no key selects them. Search ignores case in every script (`ΌΣΟΣ` matches `όσος`), but accents matter, and
`ss` does not match `ß`. The selection stays when its window still matches, and otherwise moves to the first card. An empty text
ends the search, and so does closing the Overview: the next one opens without it. A desktop shell draws labels and a search
field from the [cards in the event stream](stream.md#objects).

### `lua` — functions of the config

```
shalec lua NAME [ARGS...]
```

Calls a function that `init.lua` or a Lua plugin registered with [`command(NAME, function)`](lua.md#commands). The answer is
the text that the function returns. An error in the function, a call that takes more than 100 ms, and an unknown `NAME` are
errors. `ARGS` have no limit of their own.

## 6. JSON

Each object below has `version` and `type` at its root.

### `query -T`

```json
{
  "version": 6,
  "type": "tree",
  "root": {
    "id": "0x1c",
    "type": "cell",
    "window": {"app_id": "foot", "title": "foot"},
    "content_size": {"width": 956, "height": 1076},
    "state": "tiled",
    "fullscreen": false,
    "maximized": false,
    "flags": ["urgent"],
    "level": "normal",
    "box": {"x": 0, "y": 0, "width": 960, "height": 1080},
    "effects": {
      "opacity": 1.0,
      "corner": 8,
      "blur": true,
      "animation": {"profile": "default"}
    }
  }
}
```

A cell with [tabs](windows.md#tabs) lists them in `"tabs"` by ID, from left to right, as `["0x1c", "0x1d"]`. Its other fields
describe the tab that shows, or, while that tab is fullscreen, the newest other tab.

Without a window, `root` is `null`. A split has `"type": "split"`, with `split` and `children` in place of `window`, and no
`id`. `split` is the direction of the cut, as in bspwm: with `horizontal` the children are stacked top to bottom, with
`vertical` side by side. `children` has two or more entries, from left to right or top to bottom, and each has its `share` of
the split, such as `0.3333`. The shares add up to 1, unless a fullscreen window keeps its place there.

`content_size` is the size of the client's last buffer. At rest, shale shows it at its own size inside the box minus the
borders: centered when it is smaller, clipped at the right and bottom when it is larger.

### `query --effects`

```json
{
  "version": 6,
  "type": "effects",
  "renderer": "gles2",
  "opacity": {"enabled": true, "default": 0.82},
  "blur": {"enabled": true, "strength": 7},
  "corner": {"configured_radius": 8},
  "animation": {"enabled": true, "profile": "default"}
}
```
