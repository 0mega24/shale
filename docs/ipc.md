# IPC specification

The contract of the `shalec` socket. A client can be written from this page alone. The commands follow bspwm. The
[event stream](stream.md) is the newer interface: it has the full state and takes the same commands. This socket leaves
with stage 8 of the [roadmap](roadmap.md#stages).

A change of a verb, a flag or a JSON shape changes this page in the same pull request. `make docs-check` compares the
names here with the code.

## 1. Socket

- `$XDG_RUNTIME_DIR/shale-socket`, a Unix stream socket with mode 0600. When a shale already answers there, a second one
  (nested) takes `shale-socket-<pid>`. Programs that shale starts have the path in `SHALE_SOCKET`, and `shalec` uses it.
- Shale removes its own socket at the end, and replaces one that a crash left behind.
- One request for each connection: send it, read the answer, close. Only `subscribe` stays open, after an empty `ok`.

## 2. Wire format

### Request framing

```
uint32 length   (little-endian, byte count of payload that follows)
bytes  payload  (argv[0] '\0' argv[1] '\0' ... argv[n] '\0')
```

`shalec node -f west` is sent as one write: a 4-byte length prefix
followed by `node\0-f\0west\0`.

### Response framing

```
uint8  status    (0 = ok, 1 = parse error, 2 = execution error)
uint32 length    (little-endian, byte count of payload; 0 if none)
bytes  payload   (present only when length > 0)
```

- `status = 0`, no payload — command succeeded, nothing to report.
- `status = 0`, payload present — command succeeded and returned data
  (`query`, `config get`, `wm --binds`, `wm -d`).
- `status = 1` — the argument grammar didn't parse. Payload is a one-line
  human-readable error, no trailing newline.
- `status = 2` — the grammar parsed but execution failed (bad selector, no
  matching node, etc). Payload is a one-line human-readable error.
- A malformed frame closes the connection without a status: a cut length, a length over 1 MiB, a payload whose last byte
  is not `\0`, or invalid UTF-8.
- `status = 1` also comes for more than 64 arguments, an unknown subject or flag, and an argument or a list that is too
  long. No value is cut.
- An answer over 1 MiB becomes `status = 2` with `response too large`.
- The text of an error is for people. Only the status is part of the contract.

| Value | Limit in bytes |
|---|---|
| role, group, desktop, monitor and scratchpad profile name; `monitor --mode`; `desktop -l` | 63 |
| selector | 255, 127 for each name in it, 11 parts between dots |
| `group -r` identity; `config` key | 127 |
| `config` value; `overview search`; `rule -a` pattern; `--bind` and `--unbind` combo; each argument of `--bind` | 255 |
| `rule -a` options, joined with spaces; `overview --action` | 511 |
| `overview --filter`; `overview --mode` and `--layout`; `rule -r` | 31; 15; 15 |

At most 32 desktop names for `monitor -d`, `-a` and `-o`, 32 members for `group -g`, and 16 arguments for `--bind`.

## 3. Version

Each JSON answer has `version`, now **2**. It goes up when a field, a flag or the framing leaves or changes its meaning. A
new field does not raise it, so ignore fields that you do not know.

## 4. Selectors

For `node`, `desktop` and `monitor`, as in bspwm.

| Form | Meaning |
|---|---|
| `focused` | the focused node/desktop/monitor (default if omitted) |
| `last` | the previously focused one. A desktop or monitor without a screen does not count, and the desktops of one group count as one. Without an earlier one the command fails, as for a name that does not exist |
| `newest` | most recently created |
| `biggest` | largest by area (node selectors only) |
| `next` / `prev` | adjacent in the natural ring order |
| `west` / `east` / `north` / `south` | directional, node selectors only |
| `<NAME>` | an explicit desktop or monitor name |
| `<NAME>.local` | scoped to the current monitor/desktop |
| `0x<ID>` | a desktop by its id (a window's `desktop.id` in `query --windows`) on any monitor; reaches a guest desktop that shares its name after an unplug |
| `<MONITOR>/<NAME>` | a desktop name scoped to an explicit monitor; the monitor part may also be `focused`, `next`, `prev`, or an ordinal such as `^2` |
| `.<modifier>` | a filter, e.g. `.floating`, `.tiled`, `.hidden`, `.urgent`, `.leaf`, `.window` |
| `.[~\|!]<modifier>` | per-segment negation: prefix any dot-chained modifier with `~` or `!` (both accepted) to require it be false, e.g. `next.local.leaf.!hidden` or `focused.~tiled` |

Each part after a dot is one more filter: `next.local.leaf.!hidden` is the next leaf on this desktop that is not hidden.
Without a word before it, a filter is for the focused one: `~floating` is the focused node, if it does not float.

The filters are `floating`, `tiled`, `hidden`, `urgent`, `leaf`, `window`, `sticky`, `locked` and `marked`. A window of the
scratchpad is in no tree, so no node selector finds it.

A monitor also has its connector (`HDMI-A-1`) and its identity, `<MAKE>:<MODEL>:<SERIAL>`, as selectors. The identity stays
the same on another port. A screen without a usable EDID is `unknown:unknown:<connector>`, and one without a serial
`<MAKE>:<MODEL>:<connector>`: on another port these are new screens.

## 5. Commands

### `node` — windows and the cells of the tree

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | focus a node, optionally by direction or selector. This shows a hidden window (event `node_flag`), as a click in a taskbar does; while the session is locked it stays hidden. While a layer surface holds the keyboard exclusively the answer is `ok` and the last request waits: when no layer holds it any more, the desktop of the window is shown and the window gets the focus. A new window that would get the focus counts as a request too. A later `desktop -f` or `monitor -f` takes its place |
| `-a`, `--activate` | `[SEL]` | activate without moving focus history |
| `-d`, `--to-desktop` | `DESKTOP_SEL` | move the node to a desktop (real tree-membership transfer); when `-d`, `-m` or `-n` hides the focused window, a window on the screen gets the focus, or none |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the node to a monitor |
| `-n`, `--to-node` | `SEL` | reinsert a tiled node beside a tiled target, on the target's desktop |
| `-s`, `--swap` | `SEL` | swap two tiled nodes' positions in their trees; each window keeps its effects, layer and flags |
| `-g`, `--flag` | `FLAG[=on\|off\|toggle]` | set `hidden`, `sticky`, `locked`, `marked`, `urgent` |
| `-l`, `--layer` | `below\|normal\|above` | stacking layer |
| `-t`, `--state` | `tiled\|pseudo_tiled\|floating\|fullscreen` | window state. A tiled window returns to its place after `fullscreen` or `floating`. The other windows keep their size under a fullscreen window and fill the space of a floating one. Each state ends maximize; only a floating window can maximize itself. |
| `-p`, `--presel-dir` | `[~]DIR` | set/cancel the preselection direction on a tiled window or an empty leaf. The preselection ends when its window leaves the tree, a window, a void or a leaf takes its space (`-n`, `-s` or `-i` at the space, or a new window) or is put beside its window, and with `-C`. A window that takes the space leaves no empty leaf behind. The preselected space itself takes no `-p` or `-o`; a leaf from `-i` does |
| `-o`, `--presel-ratio` | `RATIO` | set the split ratio (0.0-1.0) of the preselection, on the same nodes as `-p` |
| `-r`, `--ratio` | `RATIO` | set the split ratio of the node's parent (0.0-1.0) |
| `-v`, `--move` | `DX DY\|DIR` | `DX DY` (pixels, -1000000 to 1000000) nudges a floating node. `DIR` (`west`/`east`/`north`/`south`) moves like a pointer drag: a tiled node drops onto the neighbour's facing edge, swaps when that order already holds, and at the monitor edge crosses to the adjacent monitor (an empty desktop takes it whole); a floating node moves `move_step` pixels |
| `-D`, `--drop` | `SEL [ZONE]` | drop a tiled node on a tiled target exactly as a drag does: `center` (default) swaps, `north`/`south`/`east`/`west` reinserts beside the target on that side; rejected when the order already holds or no split fits |
| `-z`, `--resize` | `SIDE DX DY` | resize a floating side or the nearest tiled split boundary (`DX`, `DY`: pixels, -1000000 to 1000000) |
| `-F`, `--flip` | `horizontal\|vertical` | mirror the children of a split: the one whose id is given, or the parent of a window |
| `-E`, `--equalize` | | reset all split ratios under the node to 0.5; the node is the id of a split from `query -T` |
| `-B`, `--balance` | | balance leaf sizes under the node, as for `-E` |
| `-C`, `--circulate` | `forward\|backward` | rotate node order without changing splits |
| `-c`, `--close` | | send a close request to the client. A `locked` window refuses it with an error; `-k` still works |
| `-k`, `--kill` | | force-remove the node (`SIGKILL` for the owning client) |
| `-i`, `--insert-receptacle` | | insert an empty placeholder leaf at the selected position |
| `--chord` | `[DIR]` | keyboard drag-and-drop for a tiled node: the next direction key (`h/j/k/l` or arrows) picks the drop target exactly as pointer travel would (the nearest tiled window that way, else the adjacent monitor), and the drag preview highlights it; the following key picks the zone — a direction for that edge, `Space`/`Enter` for the centre swap. `BackSpace` re-picks the target, `Escape` cancels. With `DIR` the target is preselected and one key commits |
| `--split` | `DIR COUNT` | split the selected leaf into `COUNT` equal slots along `DIR`, preserving the selected leaf and filling the other slots with queued void leaves for upcoming clients |

A direction starts at the focused window and uses what is on the screen. A window that overlaps the focused one on the
other axis comes before a diagonal one. It stays on the monitor, unless `navigation.cross_monitor` is set. `.local` keeps it
on the desktop, and `.tiled` leaves floating windows out.

A floating window can lie across outputs or partly outside of them. It belongs to the output of its centre.

A receptacle (`-i`, `--split`) is an empty cell for the next window. A void (`desktop --add-void`) stays empty until it is
focused or removed.

### `desktop` — the desktops of a monitor

`workspace` is another name for `desktop`. A command is for the desktop named before the flags, or for the focused one; after
`-f` or `-a` it is for the one that they show.

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a desktop. The other screens show the rest of its group |
| `-a`, `--activate` | `[SEL]` | activate without changing focus history |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the desktop (and its tree) to a monitor; the source monitor then shows the desktop it showed before |
| `-s`, `--swap` | `SEL` | swap the windows of two desktops. The names, the order and the layout modes stay |
| `-l`, `--layout` | `tiled\|monocle\|next\|prev` | set the desktop's layout mode, or cycle it |
| `-n`, `--rename` | `NAME` | rename the desktop |
| `-r`, `--remove` | | remove the desktop if it's empty; its monitor then shows the desktop it showed before |
| `-R`, `--reset` | | reset the desktop's tree to a single empty leaf |
| `--add-void` | `[NODE_SEL]` | add a persistent empty layout region to the desktop, splitting the selected node or the focused leaf of the desktop |

### `monitor` — outputs

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a monitor |
| `-d`, `--reset-desktops` | `NAME...` | replace the monitor's desktop ring: the names go to its desktops in order, more names add desktops, and the rest is removed (an error when one is not empty). The monitor shows the same desktop as before; when that one is removed, the one it showed last |
| `-a`, `--add-desktops` | `NAME...` | append desktops to the ring |
| `-o`, `--reorder-desktops` | `NAME...` | reorder the existing ring |
| `-s`, `--swap` | `SEL` | swap the desktops of two monitors for good, without guests |
| `-n`, `--rename` | `NAME` | rename the monitor |
| `--mode` | `WxH[@RATE[Hz]]` | set output mode; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `--scale` | `FACTOR` | set output scale |
| `--pos` | `X,Y` | set output position in the layout; its floating windows keep their place on it |
| `--transform` | `VALUE` | set `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, or `flipped-270` |
| `--vrr` | `off\|on\|fullscreen` | variable refresh rate: never (default), always, or only while a fullscreen window is on this monitor. See the notes below |
| `--enabled` | `true\|false` | enable or disable the physical output |
| `--primary` | | make this monitor primary: stored as `monitor.primary` by EDID identity, so it survives reconnects. The primary hosts the lock prompt and is what shells should treat as the main screen |
| `--mirror` | `SRC_SEL\|off` | clone `SRC_SEL` onto this output. The mirror leaves the logical layout (its desktops migrate as on disconnect, its layer surfaces are closed and its `wl_output` is withdrawn, so clients see one screen) and shows the source's frames letterboxed to its own mode. `off` restores it as a normal monitor. While locked a mirror stays black until the source has presented its lock-covered frame |

- The settings of an output in one command are checked and applied together. The last enabled output cannot be disabled, and
  `--enabled false` goes with no other flag.
- A screen that idle or an output-power client switched off is not disabled: it takes each change and stays dark. A new
  mode shows when it wakes, the rest at once.
- With `--vrr fullscreen` the rate is fixed while the monitor is locked, has the Overview open or is a mirror, and for a
  window that only hangs over from another monitor. Without support, `on` and `fullscreen` fail with `<CONNECTOR> has no
  variable refresh rate`. When the screen refuses the change, it keeps the rate that it has. The log says so once, and the
  next try comes with another setting or mode, or when a fullscreen window comes or goes.
- A tool of wlr-output-management that turns adaptive sync on or off sets `on` or `off`. One that only changes something
  else leaves `fullscreen` as it is.
- A disabled output and a mirror keep their name, desktops and windows, and are found by name, connector or identity. When
  another monitor takes the name in the meantime, the name is of that one.
- A focus on a monitor without an output (a role that parks) fails with `monitor has no output`, and so does one on its
  desktops and windows.
- An output that lies over a larger one becomes a mirror of that region. `--pos` moves it away again.

### `group` — workspace groups and monitor roles

| Flag | Args | Description |
|---|---|---|
| `-r`, `--role` | `NAME IDENTITY` | declare/update a monitor role bound to an EDID identity (new roles default to `park` policy). Another `NAME` for the same identity renames the role: it keeps its policy and fallback, the groups, fallbacks and `config -r` settings that name it follow, and windows that wait for its monitor still go home. Fails with `role '<NAME>' is already bound to another monitor` when another identity holds `NAME`; the role is unchanged. `NAME` cannot contain `:`, which separates the parts of `role:desktop` |
| `--policy` | `NAME POLICY` | set a role's missing-monitor policy: `park` or `collapse`. `move_to_fallback` is the same as `collapse` |
| `--fallback` | `NAME ROLE` | set the role to collapse/move onto when its monitor disconnects (combines with a preceding `--policy` for the same role in one command) |
| `-g`, `--group` | `NAME MEMBER...` | declare/replace a workspace group, each `MEMBER` is `role:desktop` |
| `-a`, `--activate` | `NAME` | activate a group: the monitor of each live member role shows its desktop. The focus stays on its monitor |
| `-m`, `--move` | `ROLE MONITOR_SEL` | move the desktops of a role to a live monitor for good |

A role is a name for a screen, by identity. A group is a set of `role:desktop` pairs that one command shows together. A
desktop that does not exist yet is made, and a role whose screen is not there is skipped. When the screen of a role leaves:

| Policy | The desktops of the role |
|---|---|
| `park` | wait, and nothing shows them, until the screen returns. This does not count while only screens are here that shale did not know and that came when no other one was live: else nobody would see the windows |
| `collapse` | go to the screen of the fallback role, or of its fallback, else to the primary monitor, else to any. The desktops of a screen without a role do the same. When the screen returns, all of them go home |

A desktop that is away from home and shares a group with one there is shown beside it. The two divide the screen, and
each keeps its windows and layout. `group -m` gives the desktops of a role another home: they stay there when the
screen of the role returns.

```sh
shalec group -r desk DEL:U2720Q:ABC123
shalec group -r laptop AUO:B140HAN:0
shalec group --policy desk collapse --fallback desk laptop
shalec group -g 1 desk:1 laptop:1
shalec group -a 1
```

### `query` — read the state

| Flag | Args | Description |
|---|---|---|
| `-N`, `--nodes` | | list matching node IDs, one per line |
| `-D`, `--desktops` | | list matching desktop names, one per line |
| `-M`, `--monitors` | | list matching monitor names, one per line |
| `-T`, `--tree` | | dump the selected subtree as JSON |
| `-H`, `--history` | | dump focus history as JSON |
| `-S`, `--stack` | | dump stacking order as JSON |
| `-R`, `--roles` | | dump monitor roles, their bound identities and disconnect policies as JSON |
| `-G`, `--groups` | | dump workspace groups and their role→desktop members as JSON |
| `--devices` | | dump the input devices as JSON: `name`, `type`, the `settings` in effect without their `input.` (only what the device has), and in `unsupported` what is set for this device or type and it lacks |
| `-m`, `-d`, `-n` | `SEL` | scope the query to a monitor/desktop/node selector |
| `--windows` | | dump all switchable windows as JSON objects with node ID, app_id, title, state, layer, focus/visibility, geometry, the client's committed `content_size` (at rest Shale draws it at native size inside the box less borders: centered when smaller, clipped at the top-left when larger; only a scale animation scales it), monitor, and desktop |
| `--effects` | | dump the effect settings as JSON |
| `--perf` | | dump live frame-commit timing as JSON: uptime, frame count, fps, avg/max `wlr_scene_output_commit` time in µs, the number of visible blur nodes, where the node and every scene ancestor are enabled (`blur_nodes_active`) and how many of them sample the preblurred background cache (`blur_nodes_cached`), how often an Overview card was built again for new content of its window (`card_rebuilds`) or got another texture (`card_textures`), and for each output by connector (`screens`) its `frames_rendered`, which stands still while nothing on that output changes. `windows` has by the `id` of the [event stream](stream.md#objects) how often each window has sent new state (`commits`), without its subsurfaces: the window that keeps a screen awake is the one that counts up |
| `--blur` | | dump blur render state as JSON: the folded global kernel (`folded_strength`, `passes`, fractional `radius`, `reach_px` sample reach), per-output background cache state (`background_cache` is true only while a visible node reads the cache) and counters (`frames`, `background_rebuilds`), and one entry per visible blur node (window or layer surface; the node and every scene ancestor enabled) with its `path` (`cached`, `cached:xray`, or `live:<reason>` — `animating`, `no-background-cache`, `cross-output`, `backdrop-in-reach`, `reduced-strength`, `layer-surface`), `blocked_by` for `backdrop-in-reach`, and `frames.live`/`frames.cached` counting frames whose damage reached the node and were re-blurred vs served from the cache. Path transitions are also logged at debug level (`shale -d`) as `blur: window 0x… (app) old -> new`. |
| `--json` | | with `-M`, emit the identity-bearing monitor object array instead of the terse name list; no effect on `-N`/`-D` (still terse) or `-T`/`-H`/`-S`/`--windows`/`--effects`/`--perf`/`--blur` (already JSON) |

`-T` without `-n` has only the tiles. A floating or fullscreen window is not in it, and the place that it keeps in the tree
does not show in any query. `query -T -n <id>` and `query -S` have it.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | add a rule; pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | remove one rule by index, or all rules |
| `-l`, `--list` | | list active rules |

The pattern and the options are those of `rule()` ([rules](configuration-and-features.md#rules)), as `key=value`. Effects and
the border also change windows that are open.

### `config` — settings

```
shalec config <KEY> [VALUE]           # get or set, at once
shalec config -m <SEL> <KEY> [VALUE]  # for one monitor
shalec config -d <SEL> <KEY> [VALUE]  # for one desktop
shalec config -r <ROLE> <KEY> [VALUE] # for the screen of a role
shalec config -i <DEVICE> <KEY> [VALUE] # an input.* key for an input device: its name, or type:TYPE
```

The keys are in the [configuration reference](configuration-and-features.md#runtime-configuration-keys). A value for a
desktop wins over one for the monitor, then the role, then the global one. One for the name of an input device wins over
one for its type, then the global one; the device does not have to be connected.

### `wm` — shale itself

| Flag | Args | Description |
|---|---|---|
| `-d`, `--dump-state` | | dump full compositor state as JSON |
| `-r`, `--restart` | | reset runtime config/rule/binding state to defaults, in place |
| `-R`, `--restart-hard` | | disconnect every client and re-exec the compositor process |
| `-q`, `--quit` | | terminate the session |
| `-g`, `--get-status` | | print the bspwm-style status line once |
| `--bind` | `COMBO [--repeat-delay MS] [--repeat-interval MS] -- CMD...` | register a hotkey binding, matched and run by shale itself |
| `--repeat-delay` | `MS` | with `--bind`: the binding's repeat delay; `0` disables its repeat |
| `--repeat-interval` | `MS` | with `--bind`: the binding's repeat interval |
| `--unbind` | `COMBO` | remove a binding |
| `--binds` | | all active bindings as JSON: `[{"keys":"super+q","command":"node -c"}, ...]`. `keys` is the `COMBO`, `command` has the arguments with a space between them |

Shale is the display server, so `-R` ends every client. `-r` only empties the settings, rules and binds.

**Chains and tables.** A bind has up to eight chords. `;` between them makes a chain that runs once, and `:` a
key table that stays until Escape:

```lua
-- super+w, then s; swap monitor 2/desktop 2 with monitor 1/desktop 3.
bind("super+w;s", "shalec desktop ^2/2 -s ^1/3")

-- super+w, then h/j/k/l; remain in this table for more h/j/k/l presses.
-- Escape leaves the table.
bind("super+w:h", "shalec node -f west")
bind("super+w:j", "shalec node -f south")
bind("super+w:k", "shalec node -f north")
bind("super+w:l", "shalec node -f east")
```

A chain ends after `bindings.chain_timeout_ms` without the next key. `@` before a chord binds the release of the key, with the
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
bind("super+scroll_up", "shalec desktop -f prev")
bind("button_side", "shalec overview toggle")
bind("lid_close", "latticectl lock")
```

**Gestures.** `gesture("swipe:3:left", ...)` and `wm --bind swipe:3:left -- CMD...` are the same: a gesture is in the list of
binds. It runs once, when the fingers went 80 units or the pinch changed by a fifth; a shorter one runs nothing. A gesture
in a direction that is not bound goes to the window from its start, with all of its movement, and so does a hold. Gestures
also run in the overview, so the one that opens it can close it.

A button or scroll that no bind waits for does not end a chain. In the overview, in a drag, on the lock and while a window
has the shortcuts, buttons and scrolls work without binds.

A bind fires once for a press, unless `bindings.repeat_delay_ms` is above 0. `--repeat-delay` and `--repeat-interval` set the
repeat of one bind, and `--repeat-delay 0` turns it off. Any key release, Escape in a table and a lock end a repeat.

**`wm -d`:**

```json
{
  "version": 2,
  "type": "state",
  "tree": { "version": 2, "type": "tree", "root": null },
  "config": {
    "global": {"border_width": "2", "window_gap": "0", "...": "..."},
    "monitors": {"<monitor-name>": {"<key>": "<value>", "..."}, "...": {}},
    "desktops": {"<monitor-name>/<desktop-name>": {"<key>": "<value>"}, "...": {}}
  },
  "rules": [{"pattern": "firefox", "options": "state=floating"}],
  "bindings": [{"combo": "super+j", "command": ["shalec", "overview", "toggle"]},
               {"combo": "super+Left", "command": ["sh", "-c", "..."], "repeat_interval_ms": 30}],
  "monitors": [{"name": "desk-left", "desktops": ["1", "2", "3"]}],
  "config_error": "init.lua:2: config: unknown config key 'no_such.key'",
  "config_errors": ["init.lua:2: config: unknown config key 'no_such.key'",
                    "init.lua:9: bind('super+NotAKey'): unknown keysym 'NotAKey'"],
  "config_error_count": 2
}
```

`tree` is `query -T` of the focused desktop. `config_errors` has the first 32 errors of the last load, each up to 511 bytes
with `...` in the middle of a longer one, and `config_error_count` counts all. `config_error` is the first one or `null`.

### `scratchpad` — windows on call

```
shalec scratchpad toggle [PROFILE|last]
shalec scratchpad hide [PROFILE]
shalec scratchpad hide_focused
shalec scratchpad close [PROFILE]
shalec scratchpad cycle
shalec scratchpad list-profiles
shalec scratchpad promote [PROFILE|last]
shalec scratchpad demote [PROFILE]
shalec scratchpad move [PROFILE]
```

- A scratchpad window is in no tree. A rule with `state=scratch` puts a window there, and so does `demote`.
- One shows at a time, above all other windows. It hides when another window gets the focus.
- Its dialogs hide with it and come back with it, on the screen where it shows. The one that had the focus gets it again.
  One that opens while they are hidden waits with them and is urgent. `node -f` on a hidden dialog shows them all.
- `toggle` starts the command of the profile (`scratchpad.profile_<NAME>`, up to 16) when it has no window yet. Names match
  in any case.
- `promote` makes the visible one a normal window of this desktop, and `toggle` then focuses it. `demote` puts the
  focused window back, under the profile that it had, else its app id. `move` does the one or the other.

### `overview` — all windows at a glance

```
shalec overview [toggle|open|close]
    [--mode expose|switch]
    [--filter all-desktops|current-desktop|current-app]
    [--layout natural|grid] [--reverse]
    [--action "node -f {}"]
shalec overview select NODE
shalec overview search TEXT
```

| Mode | What it shows |
|---|---|
| `expose` | On each monitor, the windows of all its desktops |
| `switch` | One row in the middle. Each call goes on by one, and the release of `overview.switch_release_key` chooses |

A click takes a window, and a middle click closes it. The keys:

| Key | What it does |
|---|---|
| Arrows, Ctrl+H/J/K/L, Tab, Shift+Tab | Move the choice |
| Enter | Takes the choice |
| Escape | Empties the search, or leaves when it is empty |
| A character | Goes to the end of the search, as `overview search` with the longer text |
| Backspace, Ctrl+Backspace | Takes the last character of the search away, or all of it |
| Another key with Super, Ctrl or Alt | Runs its bind, so the one that opened the Overview closes it with `toggle` |

In the mode `switch` nothing types: H/J/K/L move the choice without Ctrl too, and Space takes it. No window gets a key
while the Overview is open.

`--action` runs with the ID of the window for `{}`. The settings are the
[`overview.*` keys](configuration-and-features.md#scratchpad-bindings-session-and-idle).

`select` and `search` work while it is open. `select` moves the choice to the card of a window. `search` leaves only the
windows with this text in their title or app id, on top of `--filter`. The case of ASCII letters does not matter. The
choice stays when its window is found, or else goes to the first card. An empty text ends the search, and so does the end of
the Overview. A shell draws labels and a search field from the [cards of the event stream](stream.md#objects).

### `lua` — functions of the config

```
shalec lua NAME [ARGS...]
```

Calls the function that `init.lua` or a plugin named with
[`command(NAME, function)`](configuration-and-features.md#commands). The answer is the text that it returns. An error in it, a
call that takes more than 100 ms and an unknown `NAME` are errors with status 2. No `ARGS` has a limit of its own.

### `subscribe` — events

```
shalec subscribe [EVENT_TYPE...] [--json]
```

Without a type, all events. `--json` gives one object on each line, with the same facts.

## 6. JSON

Each answer has `version` and `type` at its root.

### `query -T`

```json
{
  "version": 2,
  "type": "tree",
  "root": {
    "id": "0x1c",
    "type": "leaf",
    "client": {"app_id": "foot", "title": "foot"},
    "state": "tiled",
    "flags": ["urgent"],
    "layer": "normal",
    "rectangle": {"x": 0, "y": 0, "width": 960, "height": 1080},
    "effects": {
      "opacity": 1.0,
      "corner": 8,
      "blur": true,
      "animation": {"window_open": 140, "window_close": 90, "move": 0, "resize": 0, "profile": "default"}
    }
  }
}
```

Without a window, `root` is `null`. A split has `"type": "container"` with `split_type`, `split_ratio`, `first_child` and
`second_child` in place of `client`.

### `query --effects`

```json
{
  "version": 2,
  "type": "effects",
  "renderer": "gles2",
  "opacity": {"enabled": true, "default": 0.82},
  "blur": {"enabled": true, "strength": 7, "exclude": "", "excluded": 1},
  "corner": {"configured_radius": 8},
  "animation": {"enabled": true, "window_open": 140, "window_close": 90, "move": 0, "resize": 0, "profile": "default"}
}
```

### `query -M --json`

An array of these. A disabled output is not in it. A monitor that lost its output and keeps its windows is, with
`"enabled": false`:

```json
{
  "version": 2,
  "type": "monitor",
  "id": "0x2",
  "name": "desk-left",
  "connector": "DP-1",
  "identity": {"make": "DEL", "model": "U2720Q", "serial": "ABC123"},
  "transform": "normal",
  "scale": 1.0000,
  "enabled": true,
  "rectangle": {"x": 0, "y": 0, "width": 3840, "height": 2160},
  "content_rectangle": {"x": 0, "y": 0, "width": 3840, "height": 2160},
  "vrr": {"supported": true, "setting": "fullscreen", "active": false}
}
```

`name` is the one that `monitor -n` or `monitor()` gave, else the connector. Use it in a script for wallpapers or a bar,
because a connector changes with the port. The primary one has `"primary": true`. A mirror has `"id": null`, `mirror_of` and
`mirror_region`.

### Event catalogue

Terse, with IDs in hex:

```
monitor_connect 0x2 DEL:U2720Q:ABC123
monitor_disconnect 0x2 DEL:U2720Q:ABC123
monitor_focus 0x2
monitor_primary 0x2 DEL:U2720Q:ABC123
monitor_geometry 0x2 2560x1440+0+0
desktop_focus 0x2 0xa
desktop_layout 0x2 0xa tiled
node_add 0x2 0xa 0x1c 0x1d
node_remove 0x2 0xa 0x1c
node_swap 0x2 0xa 0x1c 0x2f
node_transfer 0x2 0xa 0x1c 0x2 0xb 0x2f
node_focus 0x2 0xa 0x1c
node_activate 0x2 0xa 0x1c
node_presel 0x2 0xa 0x1c east 0.62
node_stack 0x1c above
node_geometry 0x2 0xa 0x1c 1920x1080+0+0
node_state 0x2 0xa 0x1c floating on
node_flag 0x2 0xa 0x1c urgent on
pointer_action 0x2 0xa 0x1c move_begin
report WMWLMmMFfff:LT:TT:G
config_reload_error init.lua:12: attempt to call a nil value (global 'bnid')
idle_state dim
role_park 0x2 laptop
role_collapse 0x2 laptop
role_restore 0x2 laptop
```

With `--json`:

```json
{"event":"monitor_geometry","monitor":"0x2","rectangle":{"x":0,"y":0,"width":2560,"height":1440},"content_rectangle":{"x":0,"y":0,"width":2560,"height":1440}}
{"event":"node_focus","monitor":"0x2","desktop":"0xa","node":"0x1c"}
{"event":"node_presel","monitor":"0x2","desktop":"0xa","node":"0x1c","dir":"east","ratio":0.62}
{"event":"node_state","monitor":"0x2","desktop":"0xa","node":"0x1c","state":"floating","value":true}
{"event":"config_reload_error","error":"init.lua:12: attempt to call global 'bnid' (a nil value)","errors":["init.lua:12: attempt to call global 'bnid' (a nil value)"],"error_count":1}
{"event":"idle_state","state":"dim"}
```

- A `node_*` or `pointer_action` event names the monitor and the desktop of the node, not the focused ones. A window of
  the scratchpad is on no desktop, so its events name the focused ones. `node_transfer` has the old place, then the new.
- `monitor_geometry` comes once for each enabled monitor whose `rectangle`, `content_rectangle`, scale or transform
  changed, from any source, after the answer to the command. Query the scale and the transform. The space of a panel is
  not part of it. A monitor that is disabled, or that returns as it was, sends none.
- `desktop_focus` also comes when a changed `desktop` list of `monitor()` applies.
- `node_state ... floating on` also comes for a new window that floats because no tile has room for it
  (`layout.min_window_*`).
- `report` is the status line of bspwm. It comes last, after every change. The order of the other events of one change is
  not fixed.
- `config_reload_error` comes once for a reload with errors
  ([what a reload does](configuration-and-features.md#load-and-reload-behavior)). `error` is the first one, `errors` the
  first 32, and `error_count` counts all. A start sends none: read `config_errors` in `wm -d`.
- `idle_state` has the `action` of the `idle()` stage that begins, and `active` after any input.
