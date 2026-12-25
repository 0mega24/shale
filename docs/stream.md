# The event stream

One socket gives the full state of shale, then each change. The words are those of the
[roadmap](roadmap.md#words). How it works inside: [architecture](architecture.md#state-records).

It has the monitors, workspaces, subspaces and windows, the focus, the stack, the session, the open Overview
and a [move with two keys](ipc.md#node--windows-and-the-cells-of-the-tree).

## Socket

`$XDG_RUNTIME_DIR/shale-stream`, mode 0600. `SHALE_STREAM` in the environment of the session has the path.
A second shale in the same runtime folder, such as a nested `make run`, uses `shale-stream-<pid>` and
leaves the first one alone. A file that a crash left behind is replaced.

## Messages

`shalec watch` prints the state and each change until shale ends. `shalec watch --once` prints only the `full` message, for a
script that reads the state once. It exits with 1 when shale refused it or the connection broke.

One JSON object on each line, in valid UTF-8. An invalid byte or a cut character in a title becomes one U+FFFD, and a text is cut
at 2048 bytes. This is a whole exchange on one monitor, and `test/contract/stream_example.py` replays it.
Long lines are wrapped here.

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

- There is one map for each kind of object. The key is the id. A patch has whole objects, and `null` for one
  that is gone. So a client only sets and deletes keys. The focus, the stack, the session, the Overview and
  `pick_place` are one object each, and a patch replaces it.
- A field that names another object has its id, or `null` for none.
- A window has its id from the moment that it opens until it closes, also in the scratchpad, and the commands of
  `shalec` take the same one. A window that hides itself and comes back is a new one. Ids are in no order, and shale
  gives an old one to a new window only after more than 16,000 others.
- `revision` goes up by one for each turn of shale that changed something. When nothing of it belongs to the
  stream, shale sends no patch, so a client sees gaps. A patch can repeat an object that looks the same.

## Commands

`do` runs a command and answers with `done`. `args` are the words of `shalec`, 1 to 64 of them
([ipc](ipc.md)). A client that sends no `watch` gets the answers and no state.

- A number names a window by its `id`, or an empty cell by the one from `query -T`. A split is `.parent` of a window in
  it ([selectors](ipc.md#4-selectors)). A window in the [scratchpad](ipc.md#scratchpad--windows-on-call) takes a part of the commands
  for `node`, and the others give a reason.
- `id` is any JSON value of the client, and comes back. It is `null` when it was missing.
- `revision` is the state after the command, and the patches up to it come before the answer. For a client that
  reads slowly it can be a newer state, the one of the last patch. It never goes back. What an app does
  because of the command, such as to close its window, comes later.
- A command that fails gets `ok: false` and an `error`, and the connection stays. An `output` is the text that
  `shalec` prints. It has any length.
- Shale runs the commands of a client one after the other. It takes the next one when the client has read
  enough for the last answer to leave, so a client that only writes will block. Read the answer to the last
  command before you close: shale drops the commands that wait.

## Objects

A box is `{"x","y","width","height"}` in the logical pixels of the whole layout.

| Monitor | |
|---|---|
| `identity` | make, model and serial. Shale knows the monitor again by it |
| `connector`, `name` | where the cable is, such as `DP-1`, and the name for commands |
| `in_use` | `false` for a monitor that is unplugged, disabled or a mirror while a subspace waits for it. It keeps the values of the last time. Without such a subspace the monitor leaves the stream |
| `mirror_of` | the monitor whose picture this one shows, or `null`. A mirror is in the stream only while a subspace waits for it, and is not `in_use` |
| `awake` | `false` while it is asleep, by `idle()`, `shalec monitor --awake false` or a program such as wlopm. It is then still `in_use`, with its subspaces and windows. Also `false` for one that is not `in_use`. It changes at the end of the fade to black, and at the start of the one back |
| `stack` | the ids of the windows that it shows, the front one first, in the order in which a click finds them. With the box of each window a client knows which one is at a point. A window that starts to hide leaves it at once. Popups, bars and the menus of X11 are not in it |
| `primary` | the first one in use of the list in `monitor.primary`, or else the top-left one. A monitor that sleeps stays the primary |
| `box`, `area` | the whole monitor, and the part without the underscan |
| `window_area` | the part of `area` that the bars leave free, before the gaps |
| `mode` | what the monitor shows: `width` and `height` in its real pixels, before `scale` and `transform`, and `refresh_rate` in Hz, such as `59.951`, or `null` when it is not known. `vrr` can be active below that rate |
| `scale`, `transform` | such as `1.25`, and `normal`, `90`, `flipped-90` |
| `vrr` | the variable refresh rate: `supported`, the `setting` (`off`, `on`, `fullscreen`) and whether it is `active` now |
| `zoom` | how much larger the monitor shows a part of itself, `1.0` for not. While it moves, the level that it goes to. The boxes do not change with it |

| Workspace | |
|---|---|
| `name` | the one in `workspace()` |
| `order` | its place in the config, from 0 |

| Subspace | |
|---|---|
| `name` | of its workspace, for the commands |
| `workspace` | the one that it is a part of. Each workspace has at least one, also when no monitor of its lists is there. One with only `each("external")` comes with the first external monitor |
| `monitor` | `null` while it is parked |
| `order` | its place on its monitor, from 0 |
| `layout` | `tree`, `monocle`, `columns`, `canvas`, or the name of a [`layout()`](lua.md#layouts). While that one has no answer, the windows lie as in `tree` and the name stays |
| `shown` | its monitor shows it now. A monitor in use shows one, or more of one workspace side by side, or none when it is blank |

| Window | |
|---|---|
| `title`, `app_id` | of an X11 window: its class |
| `instance` | of an X11 window: the first part of `WM_CLASS`, as a program names one of its windows. Empty for a Wayland window |
| `identifier` | the window in `ext-foreign-toplevel-list-v1`, as `grim -T` takes it. It stays the same until the window closes. Empty for a window that a rule put in the scratchpad, until it leaves it for the first time |
| `subspace`, `monitor` | where it is. Both are `null` for a window of the scratchpad, also while it shows: `scratchpad_monitor` says where. `monitor` is `null` while no monitor is there for it. With [columns over several monitors](#columns-over-several-monitors) the monitor can be another one than that of the subspace |
| `parent` | the window that this one is a dialog of, or `null`. When that one closes, its own parent takes its place |
| `state` | `tiled`, `pseudo_tiled`, `floating` or `scratchpad`. A fullscreen or maximized window has the state that it returns to |
| `scratchpad` | the name of the scratchpad that has the window, or `null` |
| `scratchpad_monitor` | the monitor that this scratchpad shows on now, or `null` while it is hidden |
| `fullscreen`, `maximized` | Both can be `true`: then the window is maximized again after fullscreen |
| `visible` | on a monitor now, also while the animation of its hide runs. Another window can cover it. A tile on a monitor that a maximized one fills is not visible. In the layouts `columns` and `canvas` a window that is out of view is not visible, and its box is then beside the subspace |
| `box` | where the window belongs, with its borders. An animation does not change it. While its subspace is hidden this is the box that it will show with |
| `level` | `below`, `normal` or `above` |
| `flags` | a list with any of `minimized`, `sticky`, `protected`, `marked`, `urgent`, `borderless` |
| `overrides` | the options that `node --override` set for this window alone, such as `{"opacity": "0.8"}`, with the words of the command as text. Empty for none |
| `private` | `true` while no picture of the monitor shows the window, by the rule option `private`: `"hide"` and `"black"` look the same here. It comes in the same patch as a title that makes it so. A bar that shows the title then puts it in the picture: show the app instead |
| `recording` | `true` while a program [records](windows.md#states-in-the-border) the window, itself or with its monitor. It is the window that is being recorded, not the program that records |
| `keyboard_grabbed` | `true` while the window gets the keys of the bindings too, because its program asked for them |
| `keeps_awake` | `true` while the window keeps the session awake, by its program or by the rule `idle_inhibit` |
| `monitor_focused` | `true` for the window that gets the focus when the user goes to its monitor. On the focused monitor it is `false` for all |
| `unresponsive` | `true` while its program does not answer. Shale asks it when the user turns to the window, and waits 10 s |
| `pid` | the process that opened the window: the one at the other end of the Wayland connection, or for an X11 window the one that the X server names. `0` when it is not known. For a program behind a proxy, as some sandboxes have one, it is that of the proxy |

| Tab | A window in a row of [tabs](windows.md#tabs) that a monitor shows. Its `id` is that of the window, and its title, app and flags are there. A row that no monitor shows, or that a fullscreen or maximized window covers, is not in the stream |
|---|---|
| `group` | the same number for all tabs of a row. It says nothing else |
| `order` | its place in the row, from 0 at the left |
| `box` | its field in the row, where it rests. Its width is `0` with `tabs.height` `0` |
| `shown` | `true` for the one tab of the row that shows |

| Device | An input device. Those that a program makes, such as the keyboard of `wtype`, are not in the stream |
|---|---|
| `name`, `identity`, `type` | as in [`query --devices`](ipc.md), and for `input()`. All devices of one keyboard have the same identity |
| `active` | `false` while [`input.enabled` or `input.disable_with_mouse`](settings.md#keyboard-and-input-devices) turns it off |

| Focus | |
|---|---|
| `window` | the one with the keyboard. `null` when there is none, or when a bar, a menu of X11 or the lock has it |
| `monitor`, `subspace` | the focused monitor, also without a window, and the subspace that it shows |

| Stack | |
|---|---|
| `windows` | the ids of the windows that all monitors show, the front one first, by the rules of the `stack` of a monitor. A window can hang over the edge of its monitor: only this one tells whether it is in front of a window of the next monitor |

| Session | |
|---|---|
| `locked` | `true` from the moment that the lock covers each monitor, which is when shale tells the lock program so, until the unlock. It stays `true` when the lock program dies. When a new one takes over just after a monitor changed, it is `false` until each monitor is covered again. Wait for it before a sleep |
| `lock_program` | The program that locked: `none` without a lock, `running`, or `gone`. With `gone` it died, the monitors stay covered, and only a new lock program can unlock. A [hook](lua.md#hooks) can start one |
| `xwayland_hangs` | how many times shale ended an Xwayland that hung, with all X11 programs. Say so when it goes up |
| `idle` | the `action` of the last `idle()` stage that was entered, such as `dim`, or `null` after any input |
| `held_awake` | `true` while something holds the session awake: a window with `keeps_awake`, a bar that asks for it, or the command. A lock ends it for its time |
| `stay_awake` | `true` after [`wm --stay-awake on`](ipc.md#wm--shale-itself), also under a lock |
| `keyboard` | `{"layout":"German","layouts":["English (US)","German"],"capslock":false,"numlock":true}` of the keyboard with the last key, or `null` when there is none. Virtual keyboards do not count |
| `lid_closed`, `tablet_mode` | how the laptop stands. `false` where nothing tells it |
| `on_battery` | `true` while the machine has a battery and is not plugged in. The battery of a mouse does not count |
| `chain` | a [chain or a table](ipc.md#wm--shale-itself) that was started, or `null`. `keys` has the keys so far, `next` the possible next ones, each as `{"key","command","label"}`. `command` is as in `wm --binds`, and `null` when more keys follow. `label` is what the bind says that it does, or `null` |
| `config` | `loads` goes up with each load of `init.lua`, also a failed one. `errors` has the errors of the last one, and those since then of a bind, of a Lua function and of a line for a monitor that was plugged in, each once: the first 32, each up to 511 bytes, and a longer one has `...` in its middle. `error_count` counts all of them, so it is larger than the list when that was cut |

| Card | A window in the open [Overview](ipc.md#overview--all-windows-at-a-glance). Its `id` is that of the window |
|---|---|
| `box` | the place of the picture of the window, without its border and the line of the selection. An animation does not change it: this is where the card rests |
| `found` | `false` when a search runs and does not find it: it is dimmed then. In the styles `windows` and `switcher` such a window has no card |

| Thumbnail | A workspace in the open Overview, with `overview.style` `workspaces`. Its `id` is that of the subspace |
|---|---|
| `box` | the small copy of the monitor. A part of it can be past the edge of the monitor, or over the place of the next one, where shale does not draw it |
| `label` | the room for its name: above the thumbnail, or on its left when the line goes from top to bottom |

| Overview | `null` from the moment that it starts to close, and the cards are gone then |
|---|---|
| `style` | `workspaces`, `windows` or `switcher` |
| `filter` | which windows it takes: `all-workspaces`, `current-workspace` or `current-app` |
| `search` | the text that was typed or came with `overview search`, `""` for none |
| `selected` | the window that Enter takes. `null` when there is no window, or the search finds none |
| `card_move_ms` | the time in ms that a card takes from its old `box` to a new one, from the patch on; 0: it is there at once. Its curve is `3t² - 2t³`, and after the open the one of [`overview.animation`](settings.md#effects-and-animations), which is the same unless you change it |

| Pick place | A window that [`node --pick-place`](ipc.md#node--windows-and-the-cells-of-the-tree) moves with the keys. `null` while there is none |
|---|---|
| `window` | the window that moves |
| `step` | `target`: the next key takes the window or the empty monitor to drop it on. `edge`: the next key takes a part of that, and the move is done |
| `next` | the keys that do something now, each as `{"key","box"}`, in the order `h`, `j`, `k`, `l`, `space`, `t`. The box is what the key takes: in the step `target` the whole window, or the free part of the monitor; in the step `edge` the strip along that edge, for `space` the middle, and for `t` the row of tabs, as a drag with the mouse shows them. `t` is there only in that step and with `tabs.enabled`. An empty monitor has only `space` |

Shale draws no letters: a shell puts them in the boxes. Shale draws the preview, in the step `edge` alone, on the box of
`space`. These keys work too and are not in `next`: the arrows as `h` to `l`, `Enter` as `space`, `BackSpace` for the step
`target` again, `Escape` for the end.

### Columns over several monitors

With `layout.span` and the layout `columns` the columns go over all monitors of a workspace
([windows.md](windows.md#columns-over-several-monitors)), and with `canvas` one plane
([windows.md](windows.md#one-canvas-over-several-monitors)). For a client three things are different then:

- Each monitor that shows the workspace has a subspace of its own with `shown: true`, as ever. A window keeps the subspace of its tree,
  and that can be on another monitor, or have `shown: false`, while the window is visible. So take the place of a window only from its
  `monitor` and `visible`, never from the monitor of its subspace. The `subspace` of the focus is that of the focused monitor, and need
  not be the one of the focused window.
- The `monitor` of a window is the one with most of its column, or on a canvas of the window, and the left one at exactly half and half.
  What is out of view has the nearest monitor that shows the columns or the canvas. A floating window has the monitor of its subspace, and a fullscreen one the monitor that it
  covers. All this is the place at rest: a swipe changes no `box` and no `monitor` until the fingers let go, and then one patch has all
  windows that moved.
- In the Overview each monitor shows its own part of it. A window has one card, on the thumbnail of its `monitor`.

## Rules for a client

- Ignore keys and types that you do not know. A new field or kind does not raise `protocol`. A field that
  leaves or changes its meaning does.
- Do not use the order of a map. When an order matters, it is a field.
- Read all the time. A client that stops reading gets one patch later, from the state that it has to the
  newest one. States between them are lost, and shale keeps at most one unsent message for it.
- Keep both directions open. Shale closes the connection when the client closes the one that it writes to.
- An `error` comes only when the stream is broken: a line that is not a JSON object, one longer than
  65,535 bytes, or too many clients. Shale then closes the connection.
- 256 clients can connect at once, and 64 of them can watch. One more gets the `error` `too many clients`.
