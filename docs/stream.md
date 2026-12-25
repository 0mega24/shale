# The event stream

The event stream is a Unix socket that sends shale's full state as JSON, then every change, and accepts every command. This
page is for authors of bars, desktop shells and scripts. Terms follow the [glossary](STYLE_GUIDE.md#words); how the stream
works inside is in [architecture](architecture.md#state-records).

The full state covers the monitors, workspaces, subspaces and windows, the focus, the stacking order, the session, the open
Overview and a [pick-place move](ipc.md#node--windows-and-the-cells-of-the-tree) in progress (`node --pick-place`).

## Socket

The socket is `$XDG_RUNTIME_DIR/shale-stream`, mode 0600, and `SHALE_STREAM` in the session's environment holds its path. A
second shale in the same runtime directory, such as a nested `make run`, uses `shale-stream-<pid>` and leaves the first socket
alone. A stale socket left behind by a crash is replaced.

## Messages

`shalec watch` prints the full state and then each change until shale exits. `shalec watch --once` prints only the `full`
message, for a script that reads the state once. It exits with 1 when shale refused it or the connection broke.

Each line is one JSON object in valid UTF-8. An invalid byte or a truncated character in a title becomes one U+FFFD, and a text
is cut at 2048 bytes. Below is a complete exchange on one monitor, which `test/contract/stream_example.py` replays. Long lines
are wrapped here.

```
shale:  {"type":"hello","protocol":3,"version":"0.1.0"}
client: {"type":"watch"}
shale:  {"type":"full","revision":1,"monitors":{"65536":{"id":65536,"identity":"unknown:unknown:HEADLESS-1",
         "connector":"HEADLESS-1","name":"main","stack":[],"in_use":true,"mirror_of":null,"awake":true,"primary":true,
         "box":{"x":0,"y":0,"width":1280,"height":720},"area":{"x":0,"y":0,"width":1280,"height":720},
         "window_area":{"x":0,"y":0,"width":1280,"height":720},"mode":{"width":1280,"height":720,"refresh_rate":null},
         "scale":1.0,"transform":"normal",
         "vrr":{"supported":false,"setting":"off","active":false},"zoom":1.0}},
         "workspaces":{"65536":{"id":65536,"name":"1","order":0},"65537":{"id":65537,"name":"2","order":1}},
         "subspaces":{"65546":{"id":65546,"name":"1","workspace":65536,"monitor":65536,"order":0,"layout":"tree","shown":true},
         "65547":{"id":65547,"name":"2","workspace":65537,"monitor":65536,"order":1,"layout":"tree","shown":false}},
         "windows":{},"tabs":{},"cards":{},"thumbnails":{},"focus":{"window":null,"monitor":65536,"subspace":65546},
         "stack":{"windows":[]},"overview":null,"pick_place":null,
         "session":{"locked":false,"lock_program":"none","xwayland_hangs":0,"idle":null,"held_awake":false,"stay_awake":false,"keyboard":null,"lid_closed":false,"tablet_mode":false,"on_battery":false,"chain":null,"config":{"loads":1,"errors":[],"error_count":0}},
         "devices":{}}
# an editor opens
shale:  {"type":"patch","revision":2,"monitors":{"65536":{"id":65536,"identity":"unknown:unknown:HEADLESS-1",
         "connector":"HEADLESS-1","name":"main","stack":[65536],"in_use":true,"mirror_of":null,"awake":true,"primary":true,
         "box":{"x":0,"y":0,"width":1280,"height":720},"area":{"x":0,"y":0,"width":1280,"height":720},
         "window_area":{"x":0,"y":0,"width":1280,"height":720},"mode":{"width":1280,"height":720,"refresh_rate":null},
         "scale":1.0,"transform":"normal",
         "vrr":{"supported":false,"setting":"off","active":false},"zoom":1.0}},
         "windows":{"65536":{"id":65536,"title":"","app_id":"editor","instance":"",
         "identifier":"f7175e0cdb855a1c793a22cec5b55574","subspace":65546,"monitor":65536,"parent":null,"scratchpad":null,"scratchpad_monitor":null,
         "state":"tiled",
         "fullscreen":false,"maximized":false,"visible":true,
         "box":{"x":0,"y":0,"width":1280,"height":720},"level":"normal","flags":[],"overrides":{},"private":false,"recording":false,"keyboard_grabbed":false,"keeps_awake":false,
         "monitor_focused":false,"unresponsive":false,"pid":4242}},
         "focus":{"window":65536,"monitor":65536,"subspace":65546},"stack":{"windows":[65536]}}
client: {"type":"do","id":"a","args":["node","65536","-t","fullscreen"]}
shale:  {"type":"patch","revision":3,"windows":{"65536":{"id":65536,"title":"","app_id":"editor","instance":"",
         "identifier":"f7175e0cdb855a1c793a22cec5b55574","subspace":65546,"monitor":65536,"parent":null,"scratchpad":null,"scratchpad_monitor":null,
         "state":"tiled",
         "fullscreen":true,"maximized":false,"visible":true,
         "box":{"x":0,"y":0,"width":1280,"height":720},"level":"normal","flags":[],"overrides":{},"private":false,"recording":false,"keyboard_grabbed":false,"keeps_awake":false,
         "monitor_focused":false,"unresponsive":false,"pid":4242}}}
shale:  {"type":"done","id":"a","ok":true,"output":"","revision":3}
client: {"type":"do","id":"b","args":["node","99","-f"]}
shale:  {"type":"done","id":"b","ok":false,"error":"no matching node to focus","revision":3}
# the editor closes
shale:  {"type":"patch","revision":4,"monitors":{"65536":{"id":65536,"identity":"unknown:unknown:HEADLESS-1",
         "connector":"HEADLESS-1","name":"main","stack":[],"in_use":true,"mirror_of":null,"awake":true,"primary":true,
         "box":{"x":0,"y":0,"width":1280,"height":720},"area":{"x":0,"y":0,"width":1280,"height":720},
         "window_area":{"x":0,"y":0,"width":1280,"height":720},"mode":{"width":1280,"height":720,"refresh_rate":null},
         "scale":1.0,"transform":"normal",
         "vrr":{"supported":false,"setting":"off","active":false},"zoom":1.0}},
         "windows":{"65536":null},"focus":{"window":null,"monitor":65536,"subspace":65546},"stack":{"windows":[]}}
```

- There is one map for each kind of object, keyed by ID. A patch contains whole objects, and `null` for an object that is gone,
  so a client only sets and deletes keys. The focus, the stack, the session, the Overview and `pick_place` are single objects,
  and a patch replaces each of them as a whole.
- A field that refers to another object holds its ID, or `null` for none.
- A window keeps its ID from the moment it opens until it closes, also as a scratchpad, and `shalec` commands accept the same
  ID. A window that hides itself and comes back is a new window. IDs have no order, and shale reuses an ID for a new window only
  after more than 16,000 others.
- `revision` increases by one for each cycle of shale's event loop that changed something. When none of the changes belongs in
  the stream, shale sends no patch, so a client sees gaps. A patch can repeat an object that looks unchanged.

## Commands

A `do` message runs a command, and shale answers with `done`. `args` holds the `shalec` arguments, 1 to 64 of them
([IPC](ipc.md)). A client that sends no `watch` receives the answers and no state.

- A number selects a window by its `id`, or an empty cell by the ID from `query -T`. A split is selected as `.parent` of a
  window in it ([selectors](ipc.md#4-selectors)). A [scratchpad](ipc.md#scratchpad--windows-shown-on-demand) window accepts
  some `node` flags, and the others return the reason.
- `id` is any JSON value that the client chooses, and the answer returns it. It is `null` when the client left it out.
- `revision` is the state after the command, and the patches up to it arrive before the answer. For a client that reads slowly,
  it can be a newer state: the one of the latest patch. It never goes back. What an application does in response to the
  command, such as closing its window, comes later.
- A command that fails returns `ok: false` and an `error`, and the connection stays open. `output` is the text that `shalec`
  prints, of any length.
- Shale runs a client's commands one after another. It accepts the next one when the client has read enough for the last answer
  to be sent, so a client that only writes will block. Read the answer to the last command before you close the connection:
  shale drops commands that are still waiting.

## Objects

A box is `{"x","y","width","height"}` in logical pixels of the whole layout.

| Monitor | Description |
|---|---|
| `identity` | Make, model and serial number. Shale recognizes the monitor by it |
| `connector`, `name` | The port, such as `DP-1`, and the name for commands |
| `in_use` | `false` for a monitor that is unplugged, disabled or a mirror while a subspace waits for it. It keeps its last values. Without such a subspace, the monitor leaves the stream |
| `mirror_of` | The monitor whose image this one shows, or `null`. A mirror is in the stream only while a subspace waits for it, and is not `in_use` |
| `awake` | `false` while the monitor is asleep, through `idle()`, `shalec monitor --awake false` or a program such as wlopm. It is still `in_use` then, with its subspaces and windows. Also `false` for a monitor that is not `in_use`. It changes at the end of the fade to black, and at the start of the fade back |
| `stack` | The IDs of the windows that the monitor shows, front first, in the order in which a click finds them. With each window's box, a client can tell which window is at a point. A window that starts to hide leaves the list at once. Popups, bars and X11 menus are not in it |
| `primary` | The first monitor in use from the `monitor.primary` list, or else the top-left one. A monitor that is asleep stays the primary |
| `box`, `area` | The whole monitor, and the part without the underscan |
| `window_area` | The part of `area` that the bars leave free, before the gaps |
| `mode` | What the monitor displays: `width` and `height` in physical pixels, before `scale` and `transform`, and `refresh_rate` in Hz, such as `59.951`, or `null` when unknown. With `vrr` active, the rate can be lower |
| `scale`, `transform` | Such as `1.25`, and `normal`, `90`, `flipped-90` |
| `vrr` | Variable refresh rate: whether it is `supported`, the `setting` (`off`, `on`, `fullscreen`), and whether it is `active` now |
| `zoom` | The magnification, `1.0` for none. While the zoom animates, the level it is moving to. The boxes do not change with it |

| Workspace | Description |
|---|---|
| `name` | The name in `workspace()` |
| `order` | Its position in the config, from 0 |

| Subspace | Description |
|---|---|
| `name` | The name of its workspace, for commands |
| `workspace` | The workspace it belongs to. Each workspace has at least one subspace, even when none of the monitors in its lists is connected. A workspace with only `each("external")` gets its subspace with the first external monitor |
| `monitor` | `null` while the subspace is parked |
| `order` | Its position on its monitor, from 0 |
| `layout` | `tree`, `monocle`, `columns`, `canvas`, or the name of a [`layout()`](lua.md#layouts). While that Lua layout has not returned an arrangement, the windows are placed as in `tree` and the name stays |
| `shown` | The monitor shows this subspace now. A monitor in use shows one subspace, several of one workspace side by side, or none when it is blank |

| Window | Description |
|---|---|
| `title`, `app_id` | For an X11 window, `app_id` is its class |
| `instance` | For an X11 window, the first part of `WM_CLASS`, which an application uses to name one of its windows. Empty for a Wayland window |
| `identifier` | The window's handle in `ext-foreign-toplevel-list-v1`, as `grim -T` accepts it. It stays the same until the window closes. Empty for a window that a rule made a scratchpad, until it first leaves the scratchpad |
| `subspace`, `monitor` | Where the window is. Both are `null` for a scratchpad window, even while it shows; `scratchpad_monitor` says where. `monitor` is `null` while no monitor is available for the window. With [columns that span several monitors](#columns-over-several-monitors), the monitor can differ from the subspace's |
| `parent` | The dialog's parent window, or `null`. When the parent closes, the parent's parent takes its place |
| `state` | `tiled`, `pseudo_tiled`, `floating` or `scratchpad`. A fullscreen or maximized window reports the state it returns to |
| `scratchpad` | The name of the scratchpad that holds the window, or `null` |
| `scratchpad_monitor` | The monitor that this scratchpad shows on now, or `null` while it is hidden |
| `fullscreen`, `maximized` | Both can be `true`: the window is then maximized again after fullscreen |
| `visible` | On a monitor now, also while its hide animation runs. Another window can still cover it. A tile on a monitor filled by a maximized window is not visible. In the columns and canvas layouts, a window out of view is not visible, and its box then lies beside the subspace |
| `box` | Where the window belongs, including its borders. An animation does not change it. While its subspace is hidden, this is the box it will have when the subspace shows |
| `level` | `below`, `normal` or `above` |
| `flags` | A list with any of `minimized`, `sticky`, `protected`, `marked`, `urgent`, `borderless` |
| `overrides` | The options that `node --override` set for this window alone, such as `{"opacity": "0.8"}`, with the command's values as strings. Empty for none |
| `private` | `true` while the rule option `private` keeps the window out of supported captures of the monitor; `"hide"` and `"black"` both report `true`. See [private windows](windows.md#private-windows) for the exceptions. It arrives in the same patch as a title change that makes the window private. A bar that shows the title would put it into captures, so show the application instead |
| `recording` | `true` while an application [records](windows.md#states-in-the-border) the window, alone or with its monitor. It marks the window being recorded, not the application that records |
| `keyboard_grabbed` | `true` while the window also receives the keys of key bindings, because its application asked for them |
| `keeps_awake` | `true` while the window keeps the session awake, through its application or the rule option `idle_inhibit` |
| `monitor_focused` | `true` for the window that gets the focus when the user switches to its monitor. On the focused monitor it is `false` for all windows |
| `unresponsive` | `true` while the application does not respond. Shale pings it when the user interacts with the window, and waits 10 s |
| `pid` | The process that opened the window: the peer of the Wayland connection, or for an X11 window the process that the X server reports. `0` when unknown. For an application behind a proxy, as in some sandboxes, it is the proxy's process |

| Tab | A window in a [tab row](windows.md#tabs) that a monitor shows. Its `id` is the window's, and its title, app ID and flags are in the window. A tab row that no monitor shows, or that a fullscreen or maximized window covers, is not in the stream |
|---|---|
| `group` | The same number for all tabs of one row. It has no other meaning |
| `order` | Its position in the row, from 0 at the left |
| `box` | Its area in the tab row, at rest. Its width is `0` when `tabs.height` is `0` |
| `shown` | `true` for the one tab of the row that shows |

| Device | An input device. Devices that an application creates, such as the keyboard of `wtype`, are not in the stream |
|---|---|
| `name`, `identity`, `type` | As in [`query --devices`](ipc.md) and for `input()`. All devices of one keyboard share the same identity |
| `active` | `false` while [`input.enabled` or `input.disable_with_mouse`](settings.md#keyboard-and-input-devices) turns it off |

| Focus | Description |
|---|---|
| `window` | The window with the keyboard focus. `null` when there is none, or when a bar, an X11 menu or the lock has it |
| `monitor`, `subspace` | The focused monitor, also without a window, and the subspace it shows |

| Stack | Description |
|---|---|
| `windows` | The IDs of the windows that all monitors show, front first, by the same rules as a monitor's `stack`. A window can overhang the edge of its monitor; only this list tells whether it is in front of a window on the neighboring monitor |

| Session | Description |
|---|---|
| `locked` | `true` from the moment the lock covers every monitor, which is when shale confirms the lock to the lock program, until the unlock. It stays `true` when the lock program dies. When a new lock program takes over just after a monitor change, it is `false` until every monitor is covered again. Wait for it before suspending |
| `lock_program` | The program that locked: `none` without a lock, `running`, or `gone`. With `gone` it died, the monitors stay covered, and only a new lock program can unlock. A [hook](lua.md#hooks) can start one |
| `xwayland_hangs` | How many times shale ended a hung Xwayland, with all X11 applications. Tell the user when it goes up |
| `idle` | The `action` of the last `idle()` stage entered, such as `dim`, or `null` after any input |
| `held_awake` | `true` while something keeps the session awake: a window with `keeps_awake`, a bar that asks for it, or `wm --stay-awake`. A lock suspends it for its duration |
| `stay_awake` | `true` after [`wm --stay-awake on`](ipc.md#wm--shale-itself), also under a lock |
| `keyboard` | `{"layout":"German","layouts":["English (US)","German"],"capslock":false,"numlock":true}` for the keyboard that sent the last key, or `null` when there is none. Virtual keyboards do not count |
| `lid_closed`, `tablet_mode` | The laptop's lid and tablet-mode switches. `false` where no switch reports them |
| `on_battery` | `true` while the machine has a battery and is not plugged in. A mouse battery does not count |
| `chain` | A [chain or key table](ipc.md#wm--shale-itself) that has started, or `null`. `keys` holds the keys so far, and `next` the possible next ones, each as `{"key","command","label"}`. `command` is as in `wm --binds`, and `null` when more keys follow. `label` is the binding's label, or `null` |
| `config` | `loads` increases with each load of `init.lua`, including failed ones. `errors` holds the errors of the last load, and each error since then from a key binding, a Lua function or a config line for a monitor that was plugged in, each once: the first 32, each up to 511 bytes, with `...` in the middle of a longer one. `error_count` counts all of them, so it exceeds the list's length when the list was cut |

| Card | A window in the open [Overview](ipc.md#overview--all-windows-at-a-glance). Its `id` is the window's |
|---|---|
| `box` | Where the window's preview is, without its border and the selection outline. An animation does not change it: this is where the card rests |
| `found` | `false` when a search is running and does not match the window, which is then dimmed. In the `windows` and `switcher` styles such a window has no card |

| Thumbnail | A workspace in the open Overview, with `overview.style` set to `workspaces`. Its `id` is the subspace's |
|---|---|
| `box` | The small copy of the monitor. Part of it can extend past the monitor's edge, or over the next thumbnail's place, where shale does not draw it |
| `label` | The space for its name: above the thumbnail, or to its left when the thumbnails run from top to bottom |

| Overview | `null` from the moment it starts to close; the cards are gone then |
|---|---|
| `style` | `workspaces`, `windows` or `switcher` |
| `filter` | Which windows it includes: `all-workspaces`, `current-workspace` or `current-app` |
| `search` | The text typed or set with `overview search`, `""` for none |
| `selected` | The window that Enter switches to. `null` when there is no window, or the search matches none |
| `card_move_ms` | The time in ms that a card takes to move from its old `box` to a new one, counted from the patch; 0 means it moves at once. The easing curve is `3t² - 2t³`, and after the opening it is the one of [`overview.animation`](settings.md#effects-and-animations), which is the same unless you change it |

| Pick place | A window that [`node --pick-place`](ipc.md#node--windows-and-the-cells-of-the-tree) moves with keys. `null` while there is none |
|---|---|
| `window` | The window being moved |
| `step` | `target`: the next key selects the window or the empty monitor to drop it on. `edge`: the next key selects a part of that target, and the move is done |
| `next` | The keys that do something now, each as `{"key","box"}`, in the order `h`, `j`, `k`, `l`, `space`, `t`. The box is what the key selects. In the `target` step it is the whole window, or the free part of the monitor. In the `edge` step it is the strip along that edge, the middle for `space`, and the tab row for `t`, as a mouse drag shows them. `t` appears only in the `edge` step and with `tabs.enabled`. An empty monitor has only `space` |

Shale draws no key letters; a desktop shell draws them in the boxes. Shale draws the preview, in the `edge` step only, on the
box of `space`. These keys also work and are not in `next`: the arrows as `h` to `l`, `Enter` as `space`, `BackSpace` to return
to the `target` step, and `Escape` to cancel.

### Columns over several monitors

With `layout.span`, the columns layout spreads its columns over all monitors of a workspace
([windows.md](windows.md#columns-over-several-monitors)), and the canvas layout forms one canvas
([windows.md](windows.md#one-canvas-over-several-monitors)). For a client, three things differ:

- Each monitor that shows the workspace has its own subspace with `shown: true`, as usual. A window keeps the subspace of its
  tree, which can be on another monitor, or have `shown: false`, while the window is visible. So determine where a window is
  only from its `monitor` and `visible`, never from its subspace's monitor. The `subspace` of the focus is the focused
  monitor's, and need not be the focused window's.
- A window's `monitor` is the one that shows most of its column, or, on a canvas, most of the window; at exactly half and half,
  the left one. A window out of view gets the nearest monitor that shows the columns or the canvas. A floating window has its
  subspace's monitor, and a fullscreen window the monitor it covers. All of this describes the place at rest: a swipe changes no
  `box` and no `monitor` until the fingers lift, and then one patch contains all windows that moved.
- In the Overview, each monitor shows its own part of the workspace. A window has one card, on the thumbnail of its `monitor`.

## Rules for a client

- Ignore keys and types that you do not know. A new field or object kind does not raise `protocol`. A field that is removed or
  changes its meaning does.
- Do not rely on the order of a map. Where order matters, there is a field for it.
- Keep reading. A client that stops reading later receives one patch, from the state it has to the newest one. The states in
  between are lost, and shale keeps at most one unsent message for it.
- Keep both directions of the socket open. Shale closes the connection when the client closes its writing side.
- An `error` message comes only when the stream breaks: a line that is not a JSON object, a line longer than 65,535 bytes, or
  too many clients. Shale then closes the connection.
- 256 clients can connect at once, and 64 of them can watch. One more receives the `error` `too many clients`.
