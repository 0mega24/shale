# shalec command surface reference

This is the wire-level and command-level specification for talking to the
`shale` compositor over IPC. It exists so that a client, a waybar module, or
a status script can be written against `shale` before the compositor itself
runs. Where a command exists in `bspc`, `shalec` uses the same subject, verb,
flags, and output shape; shale-only behavior lives under new subjects or
under `config <namespace>.<key>` so nothing collides with the bspwm-compatible
surface.

Everything here is the command contract. Phase 3 is implementing it
incrementally; commands listed below are not considered complete until they
are exercised by the IPC contract tests described in `docs/testing.md`.

## Transport

- Socket path: `$XDG_RUNTIME_DIR/shale-socket`, a Unix domain stream socket
  created by the compositor at startup.
- One request per connection. `shalec` connects, sends one request, reads one
  response, and closes, except for `subscribe`, which sends one request and
  then reads a long-lived event stream until the connection is closed by
  either side.

### Request framing

```
uint32 length   (little-endian, byte count of payload that follows)
bytes  payload  (argv[0] '\0' argv[1] '\0' ... argv[n] '\0')
```

`shalec node -f west` is sent as a single write: a 4-byte length prefix
followed by the bytes `node\0-f\0west\0`.

### Response framing

```
uint8  status    (0 = ok, 1 = parse error, 2 = execution error)
uint32 length    (little-endian, byte count of payload; 0 if none)
bytes  payload   (present only when length > 0)
```

- `status = 0`, no payload: command succeeded, nothing to report (most
  `node`/`desktop`/`monitor`/`rule`/`config set` calls).
- `status = 0`, payload present: command succeeded and returned data
  (`query`, `config get`, `wm --binds`).
- `status = 1`: the argument grammar didn't parse. Payload is a one-line
  human-readable error, no trailing newline.
- `status = 2`: the grammar parsed but execution failed (bad selector, no
  matching node, etc). Payload is a one-line human-readable error.

`subscribe` is the one exception: after a `status = 0` response with no
payload, the connection stays open and the server writes one event per line
(see below) until the client disconnects.

## Selectors

Selectors are shared across `node`, `desktop`, and `monitor` subjects and
follow bspwm's selector grammar unchanged:

| Form | Meaning |
|---|---|
| `focused` | the focused node/desktop/monitor (default if omitted) |
| `last` | the previously focused one |
| `newest` | most recently created |
| `biggest` | largest by area (node selectors only) |
| `next` / `prev` | adjacent in the natural ring order |
| `west` / `east` / `north` / `south` | directional, node selectors only |
| `<NAME>` | an explicit desktop or monitor name |
| `<NAME>.local` | scoped to the current monitor/desktop |
| `.<modifier>` | a filter, e.g. `.floating`, `.tiled`, `.hidden`, `.urgent`, `.leaf`, `.window` |
| `.[~\|!]<modifier>` | per-segment negation: prefix any dot-chained modifier with `~` or `!` (both accepted, matching real bspwm's `!` and shale's own `~`) to require it be false, e.g. `next.local.leaf.!hidden.!scratch` or `focused.~tiled` |

Modifiers dot-chain and each is independently negatable: `next.local.leaf.!hidden`
means "the next node, scoped to the current monitor/desktop, that is a leaf
and is not hidden." A bare filter word (e.g. `floating`) with no explicit
ref keyword implies `focused`, so `~floating` alone means "the focused node,
if it is not floating."

Selectors combine: `shalec node biggest.local.floating -f` is valid.

## Subjects

### `node` — window / tree-node operations

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | focus a node, optionally by direction or selector |
| `-a`, `--activate` | `[SEL]` | activate without moving focus history |
| `-d`, `--to-desktop` | `DESKTOP_SEL` | move the node to a desktop |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the node to a monitor |
| `-n`, `--to-node` | `SEL` | swallow the node into the target as a sibling |
| `-s`, `--swap` | `SEL` | swap two nodes' positions in the tree |
| `-g`, `--flag` | `FLAG[=on\|off\|toggle]` | set `hidden`, `sticky`, `private`, `locked`, `marked`, `urgent` |
| `-l`, `--layer` | `below\|normal\|above` | stacking layer |
| `-t`, `--state` | `tiled\|pseudo_tiled\|floating\|fullscreen` | window state |
| `-p`, `--presel-dir` | `[~]DIR` | set/cancel preselection direction on a leaf |
| `-o`, `--presel-ratio` | `RATIO` | set preselection split ratio (0.0-1.0) |
| `-r`, `--ratio` | `RATIO` | set the split ratio of the node's parent |
| `-v`, `--move` | `DX DY` | nudge a floating node |
| `-z`, `--resize` | `SIDE DX DY` | resize from one side (`left`, `right`, `top`, `bottom`) |
| `-F`, `--flip` | `horizontal\|vertical` | mirror children of a container |
| `-E`, `--equalize` | | reset all split ratios under the node to 0.5 |
| `-B`, `--balance` | | balance leaf sizes under the node |
| `-C`, `--circulate` | `forward\|backward` | rotate node order without changing splits |
| `-c`, `--close` | | send a close request to the client |
| `-k`, `--kill` | | force-remove the node (no close request sent) |
| `-i`, `--insert-receptacle` | | insert an empty placeholder leaf at the selected position |
| `--split` | `DIR COUNT` | split the selected leaf into `COUNT` equal slots along `DIR`, preserving the selected leaf and filling the other slots with queued void leaves for upcoming clients |

### `desktop` — per-monitor desktop operations

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a desktop |
| `-a`, `--activate` | `[SEL]` | activate without changing focus history |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the desktop (and its tree) to a monitor |
| `-s`, `--swap` | `SEL` | swap two desktops, trees included |
| `-l`, `--layout` | `tiled\|monocle\|next\|prev` | set the desktop's layout mode, or cycle it |
| `-n`, `--rename` | `NAME` | rename the desktop |
| `-r`, `--remove` | | remove the desktop if it's empty |
| `-R`, `--reset` | | reset the desktop's tree to a single empty leaf |
| `--add-void` | `[NODE_SEL]` | add a persistent empty layout region to the desktop, splitting the selected node or the focused leaf |

A void space is distinct from a receptacle. Receptacles are placement slots
that the next matching window may consume; void spaces are deliberate empty
regions in a workspace layout. They stay empty until explicitly removed or
explicitly focused before the next window maps. Empty leaves created by
`node --split DIR COUNT` are queued placement slots, so upcoming clients
consume them in tree order before normal insertion splits another window.

### `monitor` — output operations

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a monitor |
| `-d`, `--reset-desktops` | `NAME...` | replace the monitor's desktop ring |
| `-a`, `--add-desktops` | `NAME...` | append desktops to the ring |
| `-o`, `--reorder-desktops` | `NAME...` | reorder the existing ring |
| `-s`, `--swap` | `SEL` | swap desktop rings between two monitors |
| `-n`, `--rename` | `NAME` | rename the monitor |
| `--mode` | `WxH@RATEHz` | set output mode (shale extension, see below) |
| `--scale` | `FACTOR` | set output scale (shale extension) |
| `--pos` | `X,Y` | set output position in the layout (shale extension) |

### `query` — read-only introspection

| Flag | Args | Description |
|---|---|---|
| `-N`, `--nodes` | | list matching node IDs, one per line |
| `-D`, `--desktops` | | list matching desktop names, one per line |
| `-M`, `--monitors` | | list matching monitor names, one per line |
| `-T`, `--tree` | | dump the selected subtree as JSON |
| `-H`, `--history` | | dump focus history as JSON |
| `-S`, `--stack` | | dump stacking order as JSON |
| `-m`, `-d`, `-n` | `SEL` | scope the query to a monitor/desktop/node selector |
| `--names` | | print names instead of IDs where applicable |
| `--effects` | | dump render/effect pass instrumentation as JSON (shale extension) |

> **Deliberate bspc divergence:** `-T`/`--tree` with no `-n` selector dumps
> only the tiled BSP tree (the desktop's tiling root). Floating nodes are
> detached from that tree while floating (see the `node -t floating`
> architecture note near the `scratchpad` section) and live in a separate
> internal list, so they are absent from the whole-tree dump — unlike
> bspwm, where floating nodes remain part of the same tree structure. A
> floating node is still reachable via `query -T -n <id>` or
> `-n focused`, and still appears in `query -S`. A script written against
> `bspc` that walks the whole-tree JSON expecting floating windows to
> appear there needs to additionally check `query -S` or query the node
> directly by id.

Each node object includes Shale's effective visual metadata under
`effects`: `opacity`, `corner`, `blur`, and a `shadow` object with
`enabled`, `radius`, `opacity`, and `offset`, plus an `animation` object
with `window_open`, `window_close`, `move`, `resize`, and `workspace`.
The `query --effects` rows report render/effect counters including
`runs`, `skips`, `dirty`, `clean`, and metadata `invalidations` where
applicable. The blur row also reports `excluded` for windows suppressed by
`blur.exclude`. Effect rows include their relevant configured values such as
opacity default/enabled state, corner visual mode/radius, blur settings,
shadow settings, and animation timings. Visual effect rows also report `damage_runs` and
`damage_skips`, counted by intersecting that effect's output-local region
with the current scene damage before the frame commit.
The corner row reports `visual:"sdf"` only when the GLES2 renderer is active
and `corner.sdf.enabled=true`; otherwise it reports `visual:"shader-pending"`.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | add a rule; pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | remove one rule by index, or all rules |
| `-l`, `--list` | | list active rules |

Rule options (space-separated `key=value` pairs after the pattern):
`desktop=<SEL>`, `monitor=<SEL>`, `state=<tiled\|floating\|fullscreen\|scratch>`,
`layer=<below\|normal\|above>`, `follow=<on\|off>`, `sticky=<on\|off>`,
`hidden=<on\|off>`, `border=<on\|off>`, `center=<on\|off>`, and, as shale
extensions, `opacity=<0.0-1.0>`, `corner=<0\|PX>`, `blur=<on\|off>`.
`state=floating` maps the window as a floating managed node,
`state=fullscreen` maps it fullscreen, and `state=scratch` routes the window
to the scratchpad list instead of the BSP tree — see the `scratchpad`
subject below. `layer=below|normal|above` sets the mapped node's initial
layer. `sticky`, `private`, `locked`, `marked`, `urgent`, and `hidden`
set the corresponding initial node flags when given as `on` or `off`.
`border=off` suppresses border rendering for the mapped node; `border=on`
leaves borders enabled.
`desktop=<SEL>` routes the mapped node to the selected desktop before focus
is assigned; `monitor=<SEL>` routes it to the selected monitor's focused
desktop. Routed windows do not steal focus unless `follow=on` is also set,
which focuses the destination desktop/monitor and then focuses the new
window.

### `config` — runtime settings

Two verbs, no flags:

```
shalec config <KEY>            # get current value
shalec config <KEY> <VALUE>    # set value, effective immediately
```

`KEY` is dotted for namespaced settings. Core keys mirror bspwm's config
names unchanged (`border_width`, `window_gap`, `split_ratio`,
`borderless_monocle`, `gapless_monocle`, `focused_border_color`,
`normal_border_color`, `urgent_border_color`, `presel_feedback_color`,
`presel_feedback_fill_alpha`, `external_rules_command`, `pointer_modifier`,
`pointer_action1`, `pointer_action2`, `pointer_action3`). Border color is
chosen by node state: focused takes priority, then `urgent` (node flag set
via `node -g urgent=on`), then normal. `pointer_modifier` (default `super`,
one of `shift`/`ctrl`/`alt`/`super`/`lock`/`mod2`/`mod3`/`mod5`) plus
`pointer_action1/2/3` (default `move`/`resize_side`/`resize_corner`, also
accept `focus`/`none`) control `pointer_modifier` + `button1/2/3`-drag
window move/resize, exactly like bspwm's setting of the same name (button
numbering also matches X11/bspwm: button1=left, button2=middle,
button3=right). A floating node moves/resizes freely; a tiled node's
`move` swaps it with whatever's under the pointer on release, and its
`resize_side`/`resize_corner` nudges the nearest split ratio(s) instead of
its own geometry, matching bspwm's tiled-resize semantics.
Color values accept `#RRGGBB` or `#RRGGBBAA`; omitted alpha is treated as
opaque. `corner.mask_color` defaults to transparent so rounded cutouts reveal
lower scene content instead of painting a flat background color over it.
Shale extensions live under a namespace prefix:

| Namespace | Keys |
|---|---|
| `opacity.*` | `enabled`, `default` |
| `blur.*` | `enabled`, `strength`, `exclude` |
| `corner.*` | `radius`, `mask_color` |
| `shadow.*` | `enabled`, `radius`, `opacity`, `offset` |
| `floating.*` | `width_ratio`, `height_ratio` |
| `animation.*` | `window_open`, `window_close`, `move`, `resize`, `workspace` |
| `bindings.*` | `chain_timeout_ms` (milliseconds a partial hotkey chain waits for its next chord before resetting; shale extension, no bspwm equivalent), `repeat_delay_ms`, `repeat_interval_ms` |
| `layout.*` | `min_window_width`, `min_window_height`, `min_window_width_ratio`, `min_window_height_ratio` (ratios are measured against the desktop layout size, not each nested split) |
| `session.*` | `vt_switching` (whether Ctrl+Alt+F1-F6 asks the active wlroots session to switch virtual terminals) |
| `xwayland.*` | `enabled` (create wlroots' lazy Xwayland server at compositor startup and export `DISPLAY`; changing it live toggles whether Shale-spawned children inherit `DISPLAY`; X11 clients are managed through the same toplevel/tree path as xdg-shell clients) |

Config values with no explicit scope apply globally; a monitor- or
desktop-scoped override is set with `shalec config -m <SEL> <KEY> <VALUE>`
(mirrors bspwm's per-desktop config overrides).
`blur.exclude` accepts comma- or whitespace-separated patterns. Bare values
match `app_id`; keyed values can use `app_id=`, `class=`, `instance=`, or
`title=`.

### `wm` — compositor-level control

| Flag | Args | Description |
|---|---|---|
| `-d`, `--dump-state` | | dump full compositor state as JSON (for `--load-state`) |
| `-l`, `--load-state` | `FILE` | replace current state from a dump |
| `-r`, `--restart` | | reset runtime config/rule/binding state to defaults, in place; clients and the tree are untouched (see note below) |
| `-R`, `--restart-hard` | | disconnect every client and re-exec the compositor process, dropping all state |
| `-q`, `--quit` | | terminate the session |
| `-g`, `--get-status` | | print the bspwm-style status line once (see `report` below) |
| `--bind` | `COMBO -- CMD...` | register a hotkey binding, replayed by `shale-hkd` |
| `--unbind` | `COMBO` | remove a binding |
| `--binds` | | list all active bindings, one per line: `COMBO -- CMD...` |

`--bind`/`--unbind`/`--binds` are shale extensions; everything else under
`wm` mirrors `bspc wm`.

> **Note on `-r`/`-R`:** unlike `bspc wm -r`, shale's compositor process
> *is* the display server — there is no separate X server to keep client
> connections alive across a restart, so a literal "restart in place,
> preserving clients" isn't something a Wayland compositor can honestly do.
> `-r` resets what's actually resettable without disturbing anything a
> client depends on: the runtime `config` store (back to built-in
> defaults), the `rule` store, and the `--bind` table. It never touches the
> tree, the scene graph, or any client connection. `-R` is the literal
> "drop everything" restart: it disconnects every client and `execv`s the
> same binary, i.e. a fresh process.

### `scratchpad` — shale-only extension

Ported from [0mega24/bspwm's `scratchpad` branch](https://github.com/0mega24/bspwm/tree/scratchpad),
with one architectural change: bspwm's fork keeps a scratchpad window as a
regular tree leaf carrying a `scratch` node flag (hidden/floating via the
same state machine as every other node). Shale does not. A scratchpad
window is never inserted into the BSP tree at all — it lives in a
dedicated list on the compositor (`shale_scratchpad`, see `src/scratchpad.c`),
entirely outside `shale_node`. Toggling it doesn't touch the tree, doesn't
trigger a relayout of tiled windows, and can't accidentally get tiled by a
tree operation. The command surface and behavior are otherwise the same
as the fork's:

```
shalec scratchpad toggle [PROFILE|last]
shalec scratchpad hide [PROFILE]
shalec scratchpad hide_focused
shalec scratchpad close [PROFILE]
shalec scratchpad cycle
shalec scratchpad list-profiles
shalec scratchpad promote [PROFILE|last]
```

| Command | Behavior |
|---|---|
| `toggle` | no `PROFILE`: if the focused window is a visible scratchpad window, hide it. Otherwise find a scratchpad window for `scratchpad_default` (or any, if unset), hiding every other visible one, and show + focus it. If none exists, run `scratchpad_spawn_command` (or `scratchpad_profile_<PROFILE>` when a profile is given). |
| `toggle last` | always retargets the most recently shown scratchpad window, regardless of profile. Fails if none has been shown yet or it no longer exists. |
| `hide [PROFILE]` | hide every visible scratchpad window, or only ones matching `PROFILE`. |
| `hide_focused` | hide the focused window if it's a visible scratchpad window. |
| `close [PROFILE]` | close the focused scratchpad window, or every window matching `PROFILE`. |
| `cycle` | step to the next scratchpad window in creation order, hiding all others. |
| `list-profiles` | print each configured `scratchpad_profile_<NAME>=<COMMAND>`. |
| `promote [PROFILE\|last]` | remove the selected visible scratchpad window from the scratchpad list, insert it into the focused workspace as a managed window, and set its `locked` flag. With no argument, promotes the focused visible scratchpad window; with `PROFILE`, promotes that profile's visible window; with `last`, promotes the most recently shown scratchpad window. Fails if the target is missing, hidden, or the focused workspace cannot accept a managed window. |

Config keys (namespaced under `scratchpad.*` and `scratch.*`, matching the
fork's naming): `scratchpad.spawn_command`, `scratchpad.default`,
`scratchpad.profile_<NAME>` (up to 16 profiles), `scratch.width_ratio`,
`scratch.height_ratio` (both default `0.5`, centered in the layout box).

Three invariants are unconditional baseline behavior in shale, not
optional config (a second deliberate deviation from the fork, which gates
its equivalent behind a debounced, opt-in `scratch_autohide` setting):

- **Always on top while visible.** Every toplevel's scene node is a
  sibling in one flat scene graph, so any newly-focused tiled window can
  otherwise end up rendered above a visible scratchpad window.
  `shale_scratchpad_keep_on_top()` reasserts the visible entry's stacking
  position after every focus change.
- **At most one visible at a time.** Every code path that shows a
  scratchpad entry (`toggle`, `toggle last`, `cycle`) hides every other
  entry first.
- **Hides immediately on blur, no debounce.** The instant keyboard focus
  moves from a visible scratchpad window to a different surface, it hides
  itself (`shale_scratchpad_blur()`). Clicking or refocusing the same
  scratchpad surface keeps it visible. `toggle` still shows it again on
  request; there's no separate desktop-switch delay to configure.

A window becomes a scratchpad window the same way any other rule-driven
state is assigned: `rule -a CLASS state=scratch`. Shale no longer captures
scratchpad windows by a fixed `app_id` marker; add the rule that matches
the `app_id` your scratchpad command launches.
Promotion moves a visible scratchpad window into the focused workspace
immediately and marks the resulting managed node `locked`.

### `subscribe` — event stream

```
shalec subscribe [EVENT_TYPE...] [--json]
```

With no event types given, subscribes to all of them. `--json` switches the
stream to newline-delimited JSON objects instead of the terse bspwm-style
format (see below); both modes carry identical information.

## Event stream format

### Terse mode (default, bspwm-compatible)

Each line is space-separated fields: an event name, then IDs in hex
(`0x`-prefixed), innermost-to-outermost (node, desktop, monitor order varies
by event, matching bspwm):

```
monitor_focus 0x02
desktop_focus 0x02 0x0a
desktop_layout 0x02 0x0a tiled
node_add 0x02 0x0a 0x1c 0x1d
node_remove 0x02 0x0a 0x1c
node_swap 0x02 0x0a 0x1c 0x2f
node_transfer 0x02 0x0a 0x1c 0x02 0x0b 0x2f
node_focus 0x02 0x0a 0x1c
node_activate 0x02 0x0a 0x1c
node_presel 0x02 0x0a 0x1c east 0.62
node_stack 0x1c above
node_geometry 0x02 0x0a 0x1c 1920x1080+0+0
node_state 0x02 0x0a 0x1c floating on
node_flag 0x02 0x0a 0x1c urgent on
pointer_action 0x02 0x0a 0x1c move_begin
report WMWLMmMFfff:LT:TT:G
```

`report` is emitted after every state change and is the same
colon-separated status-line format bspwm's `-g`/report subscribers expect:
a run of per-monitor/per-desktop letter codes describing occupied,
free, urgent, and focused desktops, followed by layout and tree-state
indicators. Any existing bspwm-driven polybar/waybar module that parses
`report` works against `shalec subscribe report` unmodified.

### JSON mode (`--json`, shale extension)

One JSON object per line, same event set, structured instead of positional:

```json
{"event":"node_focus","monitor":"0x02","desktop":"0x0a","node":"0x1c"}
{"event":"node_presel","monitor":"0x02","desktop":"0x0a","node":"0x1c","dir":"east","ratio":0.62}
{"event":"node_state","monitor":"0x02","desktop":"0x0a","node":"0x1c","state":"floating","value":true}
```

This is the shape intended for quickshell or any consumer that wants
structured events instead of parsing the terse grammar: ship terse by
default for drop-in bspwm compatibility, add `--json` from day one rather
than bolting it on later.

## Compatibility posture

Wherever bspc has a subject/verb, `shalec` uses the identical grammar and
output. Extensions are additive: new subjects (`wm --bind`), new namespaced
config keys (`blur.*`, `corner.*`, `shadow.*`, `animation.*`), and new rule
options. A script written for `bspc` should work against `shalec` when
`bspc` resolves to `shalec` on `$PATH` for anything that doesn't touch a
shale-only feature. A shell alias is not enough for hotkey replay:
`shale-hkd` runs configured commands through `sh -c`, and those child
shells do not inherit interactive aliases. Use a real `bspc` wrapper or
symlink in a directory prepended to the `PATH` inherited by `shale-hkd`.
