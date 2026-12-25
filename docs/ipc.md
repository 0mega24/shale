# IPC specification

The commands of `shalec`, and what they answer. The commands follow bspwm. The [event stream](stream.md) has the socket, the
messages and the full state: a program can send the same words there with `do`, and does not need `shalec`.

A change of a verb, a flag or a JSON shape changes this page in the same pull request. `make docs-check` compares the
names here with the code.

## 1. shalec

`shalec node -f west` sends one command over the stream. `SHALE_STREAM` says where the socket is, else it is the one in
`$XDG_RUNTIME_DIR`.

| Exit status | Meaning |
|---|---|
| 0 | done. The output has the answer of a query, and is empty for most other commands |
| 1 | refused, with the reason as one line in the errors. Also when shale does not run or ends before the answer |
| 2 | wrong use of `shalec` itself, such as no word at all |

The text of an error is for people. Only the status is part of the contract.

## 2. Limits

A command has 1 to 64 words of valid UTF-8, and at most 65535 bytes as a line of the stream. An answer has any length. A
word or a list that is too long is an error: no value is cut.

| Value | Limit in bytes |
|---|---|
| workspace, monitor and scratchpad profile name; `monitor --mode`; `subspace -l` | 63 |
| selector | 255, 127 for each name in it, 11 parts between dots |
| `config` key | 127 |
| `config` value; `overview search`; `rule -a` pattern; `--bind` and `--unbind` combo; each argument of `--bind` | 255 |
| `rule -a` options, joined with spaces | 511 |
| `overview --filter`; `overview --mode`; `rule -r` | 31; 15; 15 |

At most 16 arguments for `--bind`.

## 3. Version

Each JSON answer has `version`, now **5**. It goes up when a field or a flag leaves or changes its meaning. A
new field does not raise it, so ignore fields that you do not know.

## 4. Selectors

For `node`, `subspace` and `monitor`, as in bspwm.

| Form | Meaning |
|---|---|
| `focused` | the focused node/subspace/monitor (default if omitted) |
| `last` | the previously focused one. A subspace that waits and a monitor without an output do not count, and the subspaces of one workspace count as one. Without an earlier one the command fails, as for a name that does not exist |
| `newest` | most recently created (node selectors only). A preselected space is as old as its cell |
| `biggest` | largest by area (node selectors only) |
| `next` / `prev` | adjacent in the natural ring order |
| `west` / `east` / `north` / `south` | directional, node selectors only |
| `<NAME>` | an explicit subspace or monitor name |
| `<NAME>.local` | scoped to the current monitor/subspace |
| `0x<ID>` | a subspace by its id (the `subspace` of a window in the event stream, in hex) on any monitor; reaches a guest subspace that shares its name after an unplug |
| `<MONITOR>/<NAME>` | a subspace name scoped to an explicit monitor; the monitor part may also be `focused`, `next`, `prev`, or an ordinal such as `^2` |
| `.<modifier>` | a filter, e.g. `.floating`, `.tiled`, `.hidden`, `.urgent`, `.leaf`, `.window` |
| `.[~\|!]<modifier>` | per-segment negation: prefix any dot-chained modifier with `~` or `!` (both accepted) to require it be false, e.g. `next.local.leaf.!hidden` or `focused.~tiled` |
| `.parent` | node selectors only: one step up, to the split that the node is in. It comes last, and each more goes one split higher: `focused.parent.parent` |

Each part after a dot is one more filter: `next.local.leaf.!hidden` is the next leaf on this subspace that is not hidden.
Without a word before it, a filter is for the focused one: `~floating` is the focused node, if it does not float.

The filters are `floating`, `tiled`, `hidden`, `urgent`, `leaf`, `window`, `sticky`, `locked` and `marked`. A window of the
scratchpad is in no tree, so no node selector finds it.

A split has no id: a window of it names it, as in `node 12.parent -F horizontal`. Only `-r`, `-F`, `-E`, `-B` and `query -T -n`
take one. On a window or an empty cell `-F`, `-E` and `-B` mean the split that it is in. `-r` is the share of the node itself in
the split above it. A node in no split gives `node is in no split`.

A monitor also has its connector (`HDMI-A-1`) and its identity, `<MAKE>:<MODEL>:<SERIAL>`, as selectors. The identity stays
the same on another port. A monitor without a usable EDID is `unknown:unknown:<connector>`, and one without a serial
`<MAKE>:<MODEL>:<connector>`: on another port these are new monitors.

## 5. Commands

### `node` — windows and the cells of the tree

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | focus a node, optionally by direction or selector. This shows a hidden window, as a click in a taskbar does; while the session is locked it stays hidden. While a layer surface holds the keyboard exclusively the answer is `ok` and the last request waits: when no layer holds it any more, the subspace of the window is shown and the window gets the focus. A new window that would get the focus counts as a request too. A later `subspace -f` or `monitor -f` takes its place |
| `-w`, `--to-workspace` | `SEL` | move the node to a workspace: `3`, or `desk/3` for its subspace on that monitor. The focused monitor stays with `-w`, `-m` and `-n`: when the focused window leaves it, the keyboard goes to the next window there, or to none. With `-f` after it the window keeps the keyboard, and its monitor is the focused one |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the node to a monitor |
| `-n`, `--to-node` | `SEL` | reinsert a tiled node beside a tiled target, on the target's subspace; refused when the target has no room for two windows of the minimum size (`layout.min_window_*`) |
| `-s`, `--swap` | `SEL` | swap two tiled nodes' positions in their trees; each window keeps its effects, layer and flags |
| `-g`, `--flag` | `FLAG[=on\|off\|toggle]` | set `hidden`, `sticky`, `locked`, `marked`, `urgent` |
| `-l`, `--layer` | `below\|normal\|above` | stacking layer |
| `-t`, `--state` | `tiled\|pseudo_tiled\|floating\|fullscreen\|maximized` | window state. A tiled window returns to its place after `fullscreen` or `floating`, and one that floated before floats there again. The other windows keep their size under a fullscreen window and fill the space of a floating one. `maximized` fills the monitor without the bars, with the border and `window_gap`, and again goes back; see below. A `pseudo_tiled` window has a tile, and in the middle of it the size that it floats with, cut to the tile. |
| `-p`, `--presel-dir` | `[~]DIR` | set/cancel the preselection direction on a tiled window or an empty leaf. The preselection ends when its window leaves the tree, a window, a void or a leaf takes its space (`-n`, `-s` or `-i` at the space, or a new window) or is put beside its window, and with `-C`. A window that takes the space leaves no empty leaf behind. The preselected space itself takes no `-p` or `-o`; a leaf from `-i` does |
| `-o`, `--presel-ratio` | `RATIO` | set the split ratio (0.0-1.0) of the preselection, on the same nodes as `-p` |
| `-r`, `--ratio` | `RATIO\|next\|prev` | set the share of the node in its split (0.0-1.0). In the layout `scroll` the share of a column is its width, and no other column changes. On a `canvas` it is the width of the window; `next` and `prev` take the next larger or smaller one of `scroll.widths`, and are refused in the other layouts. A layout of the config shows no split and refuses both. The others share the rest, in the proportion that they have. `12.parent` is the split that window 12 is in, beside its own neighbors |
| `-v`, `--move` | `DX DY\|DIR` | `DX DY` (pixels, -1000000 to 1000000) nudges a floating node. `DIR` (`west`/`east`/`north`/`south`) moves like a pointer drag: a tiled node drops onto the neighbour's facing edge, swaps when that order already holds, and at the monitor edge crosses to the adjacent monitor (an empty subspace takes it whole). In the layout `scroll`, `west` and `east` move it along the row: alone in its column it passes the next column, else it gets a column of its own. On a `canvas` the node goes to the next free place on that side, and to another monitor only on [one canvas over both](windows.md#one-canvas-over-several-monitors); a floating node moves `move_step` pixels |
| `-D`, `--drop` | `SEL north\|south\|east\|west` | drop a tiled node on that edge of a tiled target exactly as a drag does, and it goes beside the target. Rejected when the order already holds, no split fits, or a layout of the config has the target. For a drop on the middle use `-s` |
| `-z`, `--resize` | `SIDE DX DY` | resize a floating side, or move the edge of a tile on that side: only the two beside it change their size (`DX`, `DY`: pixels, -1000000 to 1000000). Between two columns of the layout `scroll` only the left one does, on a `canvas` only this window does and it pushes what is in its way, and in a [layout of the config](lua.md#layouts) all windows at that edge do. A boundary stops at the minimum size of the windows. Refused for a tile in `monocle`, which shows no boundary |
| `-F`, `--flip` | `horizontal\|vertical` | turn around the order of the children of a split, and of all splits below it. Each keeps its share |
| `-E`, `--equalize` | | give all children of a split the same share, and so in all splits below it. `.parent` up to the top split takes the whole subspace |
| `-B`, `--balance` | | give each leaf below a split the same room. With `layout.span` on each monitor of the workspace, for all its leaves |
| `-C`, `--circulate` | `forward\|backward` | rotate node order without changing splits |
| `-c`, `--close` | | send a close request to the client. A `locked` window refuses it with an error; `-k` still works |
| `-k`, `--kill` | | end the client of the window with `SIGKILL`. A Wayland client also loses its connection, so the window goes in any case. An error for an X11 window whose process cannot be reached |
| `-i`, `--insert-receptacle` | | insert an empty placeholder leaf at the selected position; refused without room for two |
| `--chord` | `[DIR]` | keyboard drag-and-drop for a tiled node: the next direction key (`h/j/k/l` or arrows) picks the drop target exactly as pointer travel would (the nearest tiled window that way, else the adjacent monitor), and the drag preview shows its middle; the following key picks the zone — a direction for that edge, `Space`/`Enter` for the centre swap. `BackSpace` re-picks the target, `Escape` cancels. With `DIR` the target is preselected and one key commits. The letters of the keys come from a shell, by [`move`](stream.md#objects) of the event stream |
| `--split` | `DIR COUNT` | make `COUNT` equal cells of the selected leaf along `DIR`. It stays, and the others are empty and wait for the next windows. In a split of that direction they are more children of it and share the space of the leaf. Otherwise they get a split of their own |

A window has one id from the moment that it opens until it closes: `query` and the [event stream](stream.md) give the same,
one in hex and one in decimal, and `node` takes both. An empty cell and a preselected space have an id too, in
`query -T`; a split has none.

A direction starts at the focused window and uses what is on the monitor. A window that overlaps the focused one on the
other axis comes before a diagonal one. It stays on the monitor, unless `navigation.cross_monitor` is set, or `layout.span` for
the monitors of the workspace. `.local` keeps it on the subspace, and `.tiled` leaves floating windows out.

A floating window can lie across outputs or partly outside of them. It belongs to the output of its centre, or while
that is on none, to one that shows a part of it. No command takes it off all outputs. When its
output goes and it comes to one of another size, its box is scaled and pulled into view. It gets its old box back at home,
unless it was moved.

A `sticky` window floats, and is on each subspace that its output shows. On another subspace it has the focus when the
user gives it, or when no other window is there: then `node -c` closes it, as any window with the focus. While it is
fullscreen it stays on its subspace. `sticky=off` leaves it on the subspace where it is, and a state with a tile ends
sticky.

A `maximized` window fills the monitor where it is, below the bars. A tile keeps its place, its column and its spot on a
canvas, and no other window moves. The other tiles on that monitor do not show meanwhile, and floating windows are above it.

- `-t maximized` again, `-t tiled`, `pseudo_tiled` or `floating`, or the focus on another tile on that monitor ends it. The focus on
  a floating window, another workspace or another monitor does not. What moves or resizes the window (`-v`, `-r`, `-z`, `-s`, `-D`,
  `--chord`, or a drag) ends it first.
- With `-w` and `-m` it goes along maximized. Under `fullscreen` it stays maximized, and shows so again after it.
- A floating window hides nothing, and keeps the box that it goes back to.
- A program can maximize its floating window at any time. For a tile shale does it only after a press or key in the window since it
  opened, so no program covers the others by itself. It can always end it.

A receptacle (`-i`, `--split`) is an empty cell for the next window. A void (`subspace --add-void`) stays empty until it is
focused or removed.

### `subspace` — the subspaces of a monitor

A command is for the subspace named before the flags, or for the focused one; after
`-f` it is for the one that it shows.

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a subspace. The other monitors show the rest of its workspace. One that nobody opened so far opens on the focused monitor |
| `-s`, `--swap` | `SEL` | swap the windows of two subspaces. The names, the order and the layout modes stay. Refused for two that show one row or one canvas, when no window would move |
| `-l`, `--layout` | `tiled\|monocle\|scroll\|canvas\|NAME\|next\|prev` | set the subspace's layout mode. `NAME` is that of a [`layout()`](lua.md#layouts) in the config. `next` and `prev` turn between `monocle` and the one of `layout.mode`. With `layout.span` for all subspaces of the workspace |
| `-v`, `--view` | `DX DY` | show another part of a [`canvas`](windows.md#the-canvas): so many widths of the view to the right and heights down, each from -1000 to 1000. Refused in the other layouts, under a fullscreen or a maximized window, and when the view is at its end |
| `--add-void` | `[NODE_SEL]` | add a persistent empty layout region to the subspace, splitting the selected node or the focused leaf of the subspace; refused without room for two |

### `monitor` — outputs

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a monitor |
| `-n`, `--rename` | `NAME` | rename the monitor |
| `--mode` | `WxH[@RATE[Hz]]` | set output mode; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `--scale` | `FACTOR` | set output scale |
| `--pos` | `X,Y` | set output position in the layout, each number from -1000000 to 1000000; its floating windows keep their place on it |
| `--transform` | `VALUE` | set `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, or `flipped-270` |
| `--vrr` | `off\|on\|fullscreen` | variable refresh rate: never (default), always, or only while a fullscreen window is on this monitor. See the notes below |
| `--enabled` | `true\|false` | enable or disable the physical output |
| `--primary` | | make this monitor primary: its EDID identity comes first in the list `monitor.primary`, and the rest stays, for when it is gone. The primary hosts the lock prompt and is what shells should treat as the main monitor |
| `--mirror` | `SRC_SEL\|off` | clone `SRC_SEL` onto this output. The mirror leaves the logical layout (its subspaces migrate as on disconnect, its layer surfaces are closed and its `wl_output` is withdrawn, so clients see one monitor) and shows the source's frames letterboxed to its own mode. `off` restores it as a normal monitor. While locked a mirror stays black until the source has presented its lock-covered frame |
| `--zoom` | `+\|-\|N\|off` | show a part of the monitor `N` times larger, up to [`zoom.max`](monitors.md#zoom), or half a level more or less |

- The settings of an output in one command are checked and applied together. The last enabled output cannot be disabled, and
  `--enabled false` goes with no other flag.
- A monitor that idle or an output-power client switched off is dark, not disabled: it keeps its subspaces, takes each
  change and stays dark, also with `--enabled true`. A new mode shows when it wakes, the rest at once. The
  [event stream](stream.md#objects) has `on` for it.
- With `--vrr fullscreen` the rate is fixed while the monitor is locked, has the Overview open or is a mirror, and for a
  window that only hangs over from another monitor. Without support, `on` and `fullscreen` fail with `<CONNECTOR> has no
  variable refresh rate`. When the monitor refuses the change, it keeps the rate that it has. The log says so once, and the
  next try comes with another setting or mode, or when a fullscreen window comes or goes.
- A tool of wlr-output-management that turns adaptive sync on or off sets `on` or `off`. One that only changes something
  else leaves `fullscreen` as it is.
- A disabled output and a mirror keep their name, subspaces and windows, and are found by name, connector or identity. When
  another monitor takes the name in the meantime, the name is of that one.
- A focus on a monitor without an output (a subspace that waits for its monitor) fails with `monitor has no output`, and so does one on its
  subspaces and windows.
- An output that lies over a larger one becomes a mirror of that region. `--pos` moves it away again.
- A mirror takes a new mode or scale and stays a mirror. When its source is disabled or unplugged, it is a monitor again.

### `workspace` — a workspace on all its monitors

| Flag | Args | Description |
|---|---|---|
| `-a`, `--activate` | `NAME` | show the workspace on each monitor that has a subspace of it. The focus stays on its monitor, also when that has none |

`workspace()` in the [configuration](monitors.md#workspaces-and-monitors) says which workspaces there are
and on which monitors. No command changes that.

### `query` — what the event stream does not have

Windows, monitors, subspaces, workspaces and the focus are in the [event stream](stream.md). A script that reads them once
uses `shalec watch --once`.

| Flag | Args | Description |
|---|---|---|
| `-T`, `--tree` | | dump the selected subtree as JSON |
| `--devices` | | dump the input devices as JSON: `name`, `type`, the `settings` in effect without their `input.` (only what the device has), and in `unsupported` what is set for this device or type and it lacks |
| `-m`, `-w`, `-n` | `SEL` | only what is on this monitor, workspace or node |
| `--effects` | | dump the effect settings as JSON |
| `--perf` | | dump live frame-commit timing as JSON: uptime, frame count, fps, avg/max `wlr_scene_output_commit` time in µs, the number of visible blur nodes, where the node and every scene ancestor are enabled (`blur_nodes_active`) and how many of them sample the preblurred background cache (`blur_nodes_cached`), how often an Overview card was built again for new content of its window (`card_rebuilds`) or got another texture (`card_textures`), how often shale let go of the EGL context so that the driver frees its copies of client pixels (`context_returns`, once in 16 MB), and for each output by connector (`monitors`) its `frames_rendered`, which stands still while nothing on that output changes, how many frames were refused (`commits_refused`, see [known issues](known-issues.md)) and how often the next one came a refresh late (`refreshes_missed`). A mirror has there the connector of its source (`mirror_of`), whether it shows the picture (`mirror_showing`), its own frames (`mirror_frames`) and the part of the source that it shows (`mirror_region`, `null` for all). `windows` has by the `id` of the [event stream](stream.md#objects) how often each window has sent new state (`commits`), without its subsurfaces: the window that keeps a monitor awake is the one that counts up |
| `--blur` | | dump blur render state as JSON: the folded global kernel (`folded_strength`, `passes`, fractional `radius`, `reach_px` sample reach), per-output background cache state (`background_cache` is true only while a visible node reads the cache) and counters (`frames`, `background_rebuilds`), and one entry per visible blur node (window or layer surface; the node and every scene ancestor enabled) with its `path` (`cached`, `cached:xray`, or `live:<reason>` — `animating`, `no-background-cache`, `cross-output`, `backdrop-in-reach`, `reduced-strength`, `layer-surface`), `blocked_by` for `backdrop-in-reach`, and `frames.live`/`frames.cached` counting frames whose damage reached the node and were re-blurred vs served from the cache. Path transitions are also logged at debug level (`shale -d`) as `blur: window 0x… (app) old -> new`. |

`-T` without `-n` has only the tiles. A floating or fullscreen window is not in it, and the place that it keeps in the tree
does not show in any query. `query -T -n <id>` has it.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | add a rule; pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | remove one rule by index, or all rules |
| `-l`, `--list` | | list active rules |

The pattern and the options are those of `rule()` ([rules](windows.md#rules)), as `key=value`. Effects and
the border also change windows that are open.

### `config` — settings

```
shalec config <KEY> [VALUE]           # get or set, at once
shalec config -m <SEL> <KEY> [VALUE]  # for one monitor
shalec config -w <SEL> <KEY> [VALUE]  # for one workspace
shalec config -i <DEVICE> <KEY> [VALUE] # an input.* key for an input device: its name, or type:TYPE
```

The keys are in the [configuration reference](settings.md). A value for a
workspace wins over one for the monitor, then the global one. One for the name of an input device wins over
one for its type, then the global one; the device does not have to be connected.

### `wm` — shale itself

| Flag | Args | Description |
|---|---|---|
| `-q`, `--quit` | | terminate the session |
| `--bind` | `COMBO [--repeat-delay MS] [--repeat-interval MS] -- CMD...` | register a hotkey binding, matched and run by shale itself |
| `--repeat-delay` | `MS` | with `--bind`: the binding's repeat delay; `0` disables its repeat |
| `--repeat-interval` | `MS` | with `--bind`: the binding's repeat interval |
| `--unbind` | `COMBO` | remove a binding |
| `--binds` | | all active bindings as JSON: `[{"keys":"super+q","command":"node -c"}, ...]`. `keys` is the `COMBO`, `command` has the arguments with a space between them. A bind with a repeat of its own has `repeat_delay_ms` and `repeat_interval_ms` too |

**A plain `shalec` command.** Shale runs `shalec node -f west` itself, with no shell, no process and no `shalec` on the `PATH`:
the key has done its work before the next one. The output is dropped and an error is in the log. With anything in it for a
shell (a quote, `$`, `|`, `;`, `*`, ...), and for `watch` or an option such as `--version`, the command is a process.

**Chains and tables.** A bind has up to eight chords. `;` between them makes a chain that runs once, and `:` a
key table that stays until Escape:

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

A chain ends after `bindings.chain_timeout_ms` without the next key. The press of a modifier alone, such as Shift for the next
key, is no key of the chain: it only starts the time again. `@` before a chord binds the release of the key, with the
modifiers that are down at that moment. `~` gives the key to the client too; without it the client gets neither the press
nor the release.

**Mouse, lid and tablet mode.** A chord can end with one of these in place of a key. When a bind takes the event, no
window gets it:

| Name | When |
|---|---|
| `button_left`, `button_right`, `button_middle`, `button_side`, `button_extra`, `button_forward`, `button_back`, `button_task` | The press; `@` and `~` work as for a key |
| `scroll_up`, `scroll_down`, `scroll_left`, `scroll_right` | Each step of a wheel, or 40 units of a finger scroll. The rest of that finger movement goes to no window either |
| `lid_open`, `lid_close`, `tablet_mode_on`, `tablet_mode_off` | The change, also in a locked session. They take no modifier and no chain |

```lua
bind("super+scroll_up", "shalec subspace -f prev")
bind("button_side", "shalec overview toggle")
bind("lid_close", "latticectl lock")
```

**Gestures.** `gesture("swipe:3:left", ...)` and `wm --bind swipe:3:left -- CMD...` are the same: a gesture is in the list of
binds. It runs once, when the fingers went 80 units or the pinch changed by a fifth; a shorter one runs nothing. A gesture
in a direction that is not bound goes to the window from its start, with all of its movement, and so does a hold. Gestures
also run in the overview, so the one that opens it can close it.

**Swipes that follow the fingers.** With `gestures.follow` (off by default) three fingers to the side pull the next or the
previous workspace of the monitor in, one to one:

- It goes on when the fingers let go after the half, or fast; else it comes back. One finger more or less is a release too.
- After the last workspace comes one that is not open yet, when there is one. Where none is, the windows give a little.
- The parts of the workspace on other monitors come in at the same time. Sticky windows and scratchpads stay.
- The focus, the bars and the event stream change once, at the end. A lock, the overview, an unplug or a command that
  changes the workspace ends the swipe where it began. A key or a click after the release finds the new workspace.
- `animation.workspace = "slide"` gives a key or a command [the same picture](monitors.md#a-change-of-the-workspace).
- In the layout `scroll` the fingers move the row of columns, when a column at that side is not whole in view. At the release the
  column that is nearest to where the row would come to rest gets the focus, so a fast or a long swipe passes several. When all
  columns at that side are in view, or a fullscreen or maximized window is in front, the swipe pulls the workspace.
- On a `canvas` with a window the fingers move the view, also up and down and at an angle. It stays where they let go.
- With the animation profile `none`, or one that gives `show` no time, the windows still follow the fingers, and are at their
  place at once at the release.
- A direction with a `gesture()` of its own runs that, and up and down go to the window, but on a canvas.

A button or scroll that no bind waits for does not end a chain. In the overview, in a drag, on the lock and while a window
has the shortcuts, buttons and scrolls work without binds.

A bind fires once for a press, unless `bindings.repeat_delay_ms` is above 0. `--repeat-delay` and `--repeat-interval` set the
repeat of one bind, and `--repeat-delay 0` turns it off. Any key release, Escape in a table and a lock end a repeat.

### `scratchpad` — windows on call

```
shalec scratchpad toggle [PROFILE|last]
shalec scratchpad hide [PROFILE]
shalec scratchpad cycle
shalec scratchpad move [PROFILE]
```

- A scratchpad window is in no tree. A rule with `state=scratch` puts a window there, and so does `move`.
- One shows at a time, above all other windows. It hides when another window gets the focus.
- Its dialogs hide with it and come back with it, on the monitor where it shows. The one that had the focus gets it again.
  One that opens while they are hidden waits with them and is urgent. `node -f` on a hidden dialog shows them all.
- `toggle` starts the command of the profile (`scratchpad.profile_<NAME>`, up to 16) when it has no window yet. Names match
  in any case.
- Each program gets its own profile, also when two start at once and the last one opens first. shale knows a window by its
  process, or by the `XDG_ACTIVATION_TOKEN` that the command has in its environment, as with `footclient`. A window that
  shows neither gets the oldest launch of the last 10 seconds.
- `move` makes the one in front a normal window of this subspace, and `toggle` then focuses it. With another window in
  front, `move` puts that one in, under the profile that it had, else its app id.
- `node -c` and `node -k` without a selector close and kill the one in front, as any focused window. They do so only as the
  first action: after another one they act on the tile behind it, as all other actions do.

### `overview` — all windows at a glance

```
shalec overview [toggle|open|close]
    [--mode workspaces|rows|switch]
    [--filter all-workspaces|current-workspace|current-app]
    [--reverse]
shalec overview select NODE
shalec overview search TEXT
```

| Mode | What it shows |
|---|---|
| `workspaces` | On each monitor its workspaces, each as a small copy of the monitor. The current one is in the middle |
| `rows` | On each monitor the windows of all its workspaces, in rows |
| `switch` | One row of windows in the middle. Each call goes on by one, and the release of `overview.switch_release_key` chooses |

A window that is hidden or minimized has a card too, and to take it shows it again. The windows of the scratchpad have
none. The Overview also opens without a window, and stays when the last one closes.

Without `--mode` it is [`overview.arrangement`](settings.md#scratchpad-bindings-session-and-idle).

A click takes a window, a middle click closes it, and a click beside all leaves the Overview. With small workspaces also:

- A click on a workspace beside its windows goes there.
- A window can be dragged to another workspace, on any monitor.
- The wheel and two fingers bring the next workspace to the middle when not all of them fit, and so does each key that
  moves the choice.
- Windows that cover each other, such as in `monocle` or a floating one, lie side by side.
- A row of columns in the layout `scroll` is there as a whole, scaled to fit.

The bar and all other layer surfaces in the layers `top` and `overlay` are above the Overview, and the pointer works on
them. A launcher that takes all keys gets them. The keys of the Overview:

| Key | What it does |
|---|---|
| Arrows, Ctrl+H/J/K/L, Tab, Shift+Tab | Move the choice |
| Enter | Takes the choice |
| Escape | Empties the search, or leaves when it is empty |
| A character | Goes to the end of the search, as `overview search` with the longer text |
| Backspace, Ctrl+Backspace | Takes the last character of the search away, or all of it |
| Another key with Super, Ctrl or Alt | Runs its bind, so the one that opened the Overview closes it with `toggle` |

In the mode `switch` nothing types: H/J/K/L move the choice without Ctrl too, and Space takes it. No window gets a key
while the Overview is open. From the moment that it closes keys and binds work as without it, while the pictures still
fade out: `toggle` opens it again. The pointer works when they are gone.

The settings are the
[`overview.*` keys](settings.md#scratchpad-bindings-session-and-idle).

`select` and `search` work while it is open. `select` moves the choice to the card of a window. `search` leaves only the
windows with this text in their title or app id, on top of `--filter`; with small workspaces the others stay in their
places, dark, and no key chooses them. The case of letters does not matter, in any
script: `ΌΣΟΣ` finds `όσος`. Accents do, and `ss` does not find `ß`. The choice stays when its window is found, or else goes
to the first card. An empty text ends the search, and so does the end of the Overview: the next one opens without it. A shell draws labels and a search
field from the [cards of the event stream](stream.md#objects).

### `lua` — functions of the config

```
shalec lua NAME [ARGS...]
```

Calls the function that `init.lua` or a plugin named with
[`command(NAME, function)`](lua.md#commands). The answer is the text that it returns. An error in it, a
call that takes more than 100 ms and an unknown `NAME` are errors. No `ARGS` has a limit of its own.

## 6. JSON

Each answer has `version` and `type` at its root.

### `query -T`

```json
{
  "version": 5,
  "type": "tree",
  "root": {
    "id": "0x1c",
    "type": "leaf",
    "client": {"app_id": "foot", "title": "foot"},
    "content_size": {"width": 956, "height": 1076},
    "state": "tiled",
    "flags": ["urgent"],
    "layer": "normal",
    "rectangle": {"x": 0, "y": 0, "width": 960, "height": 1080},
    "effects": {
      "opacity": 1.0,
      "corner": 8,
      "blur": true,
      "animation": {"profile": "default"}
    }
  }
}
```

Without a window, `root` is `null`. A split has `"type": "container"` with `split_type` and `children` in place of `client`,
and no `id`. `children` has two or more, from left to right or from top to bottom, and each has its `share` of the split,
for example `0.3333`. The shares of all are 1 together, unless a fullscreen window keeps its place there.
`content_size` is what the client drew last. At rest shale shows it in its own size inside the box less the borders: in the
centre when it is smaller, cut at the right and the bottom when it is larger.

### `query --effects`

```json
{
  "version": 5,
  "type": "effects",
  "renderer": "gles2",
  "opacity": {"enabled": true, "default": 0.82},
  "blur": {"enabled": true, "strength": 7},
  "corner": {"configured_radius": 8},
  "animation": {"enabled": true, "profile": "default"}
}
```
