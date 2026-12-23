> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# shale IPC specification

This is the frozen wire-level and command-level contract for talking to
the `shale` compositor. It is written to be implementable by someone who
has never seen `shale`'s source: a client, a waybar module, a status
script, or the compositor's own IPC handlers can all be built against this
document alone. **When code and this document disagree, the code is
wrong** — fix the code or open a dated amendment here, never silently
diverge.

Almost everything below already has a real, contract-tested implementation
in the current tree. This document freezes and versions that contract, and folds in the
features that landed ad hoc (receptacles, void spaces, count-split, scoped
config, per-window effect overrides) as first-class spec, not footnotes.

## 1. Sockets & lifecycle

- Socket path: `$XDG_RUNTIME_DIR/shale-socket`, a Unix domain stream
  socket, mode `0600`, owned by the compositor's uid, created at startup.
  When a running shale already answers on that path (a nested shale), the new
  instance binds `$XDG_RUNTIME_DIR/shale-socket-<pid>` and never touches the
  other socket. Shale exports its path as `SHALE_SOCKET` to the programs it
  starts; `shalec` uses `SHALE_SOCKET` when it is set and not empty, else the
  default path. Each instance removes only the socket it made.
- Removed on graceful shutdown (`wm -q`, `wm -R`'s pre-exec cleanup). A
  stale socket file left by a crash is unlinked and replaced by the next
  `shale` start — shale does not refuse to start on a stale socket
  (single-user desktop compositor, not a service with a `--replace`
  handshake).
- One request per connection for every subject except `subscribe`:
  `shalec` connects, sends one request, reads one response, and closes.
- `subscribe` sends one request, reads a `status = 0` empty-payload
  response, then keeps the connection open as a long-lived event stream
  until either side disconnects.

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
- Malformed frames (truncated length prefix, a length exceeding the 1 MiB
  maximum message size, a payload whose last byte is not `\0`, non-UTF-8
  payload where UTF-8 is required) close the connection rather than
  returning a status byte.
- A request with more than 64 arguments gets `status = 1`.
- An argument longer than its field, or a list longer than its limit, gets
  `status = 1`; no command runs with a cut value. Limits in bytes: role,
  group, desktop, monitor and scratchpad profile names 63; `monitor --mode` and
  `desktop -l` 63; selectors 127 (each name part), 255 (whole) and 11 dot parts; `group -r` identity 127; `config`
  key 127, value 255; `rule -a` pattern 255, options 511 (joined with
  spaces); `rule -r` 15; `--bind`/`--unbind` combo and each
  `--bind` CMD argument 255; `overview` `--mode`/`--layout` 15,
  `--filter` 31, `--action` 511. Counts: 32 desktop names for
  `monitor -d/-a/-o`, 32 `-g` members, 16 `--bind` CMD arguments.

Maximum message size: 1 MiB request, 1 MiB response payload. A response
that would exceed it is replaced by `status = 2` with `response too large`.

## 3. Protocol version

Single integer, bumped on any breaking change to framing, grammar, or JSON
shape (additive JSON fields are not breaking — see §9). `shalec
--protocol-version` prints it without connecting to a compositor. `wm -g`
and every `subscribe` connection's first line implicitly assume the
version the client was built against; there is currently no version
negotiation handshake — a `shalec` built for another protocol version is
simply unsupported, matching how bspwm/bspc treat version skew.

Current version: **2** (this document).

## 4. Selectors

Shared across `node`, `desktop`, and `monitor` subjects; follow bspwm's
selector grammar unchanged.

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
| `0x<ID>` | a desktop by its id (a window's `desktop.id` in `query --windows`) on any monitor; reaches a guest desktop that shares its name after an unplug |
| `<MONITOR>/<NAME>` | a desktop name scoped to an explicit monitor; the monitor part may also be `focused`, `next`, `prev`, or an ordinal such as `^2` |
| `.<modifier>` | a filter, e.g. `.floating`, `.tiled`, `.hidden`, `.urgent`, `.leaf`, `.window` |
| `.[~\|!]<modifier>` | per-segment negation: prefix any dot-chained modifier with `~` or `!` (both accepted) to require it be false, e.g. `next.local.leaf.!hidden.!scratch` or `focused.~tiled` |

Modifiers dot-chain and each is independently negatable:
`next.local.leaf.!hidden` means "the next node, scoped to the current
monitor/desktop, that is a leaf and is not hidden." A bare filter word
(e.g. `floating`) with no explicit ref keyword implies `focused`, so
`~floating` alone means "the focused node, if it is not floating."
Selectors combine: `biggest.local.floating` is valid.

Node selector filter set: `floating`, `tiled`, `hidden`, `urgent`, `leaf`,
`window`, `sticky`, `locked`, `marked`. Scratchpad windows never enter the
BSP tree (§10), so a node selector does not find them.

Monitor selectors additionally accept `<MAKE>:<MODEL>:<SERIAL>`, an
EDID-derived identity selector — see §11.

## 5. Command grammar

```
request      ::= subject SP verb-or-flags
subject      ::= "node" | "desktop" | "workspace" | "monitor" | "query"
              | "config" | "rule" | "wm" | "easymotion" | "overview" | "scratchpad"
              | "subscribe"
flag         ::= "-" letter | "--" word
selector     ::= see §4
```

The authoritative grammar is the per-subject flag tables below — this is
the "amend the table, then write the code" surface the whole project runs
on. A new command idea's first work item is a dated addition to the
relevant table here, not a parser change.

### `node` — window / tree-node operations

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | focus a node, optionally by direction or selector. This shows a hidden window (event `node_flag`), as a click in a taskbar does; while the session is locked it stays hidden. While a layer surface holds the keyboard exclusively the answer is `ok` and the last request waits: when the layer lets go, the desktop of the window is shown and the window gets the focus. A later `desktop -f` or `monitor -f` takes its place |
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
| `-c`, `--close` | | send a close request to the client |
| `-k`, `--kill` | | force-remove the node (`SIGKILL` for the owning client) |

Directional focus selectors use the actual focused window and visible layout
geometry. They are monitor-locked by default; set
`navigation.cross_monitor=true` to let an unqualified direction traverse active
outputs. Windows whose perpendicular span overlaps the focused window are
preferred before diagonal candidates. Add `.local` to limit navigation to the
focused desktop regardless of that setting, or `.tiled` to exclude floating
windows. Directional swap bindings use the latter so a nearby floating window
does not block a tiled swap.

Floating `--move` and pointer drags use global layout coordinates. They may
straddle adjacent outputs or sit partly outside the output layout; when the
window center enters another output, ownership follows that output's active
desktop. Direct manipulation is applied immediately rather than interpolated,
so the window remains under the pointer or advances by the exact IPC delta.
| `-i`, `--insert-receptacle` | | insert an empty placeholder leaf at the selected position |
| `--chord` | `[DIR]` | keyboard drag-and-drop for a tiled node: the next direction key (`h/j/k/l` or arrows) picks the drop target exactly as pointer travel would (the nearest tiled window that way, else the adjacent monitor), and the drag preview highlights it; the following key picks the zone — a direction for that edge, `Space`/`Enter` for the centre swap. `BackSpace` re-picks the target, `Escape` cancels. With `DIR` the target is preselected and one key commits |
| `--split` | `DIR COUNT` | split the selected leaf into `COUNT` equal slots along `DIR`, preserving the selected leaf and filling the other slots with queued void leaves for upcoming clients |

### `desktop` — per-monitor desktop operations

`workspace` is accepted as an alias for `desktop`; both names operate on
the same per-monitor desktop ring, and every desktop/workspace owns its
own BSP tree. Each action is for the desktop named before the flags, or for the
focused one without a name; after `-f` or `-a` it is for the desktop they show.

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a desktop |
| `-a`, `--activate` | `[SEL]` | activate without changing focus history |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the desktop (and its tree) to a monitor; the source monitor then shows the desktop it showed before |
| `-s`, `--swap` | `SEL` | swap two desktops, trees included |
| `-l`, `--layout` | `tiled\|monocle\|next\|prev` | set the desktop's layout mode, or cycle it |
| `-n`, `--rename` | `NAME` | rename the desktop |
| `-r`, `--remove` | | remove the desktop if it's empty; its monitor then shows the desktop it showed before |
| `-R`, `--reset` | | reset the desktop's tree to a single empty leaf |
| `--add-void` | `[NODE_SEL]` | add a persistent empty layout region to the desktop, splitting the selected node or the focused leaf of the desktop |

A **void space** is distinct from a **receptacle**: receptacles are
placement slots the next matching window may consume; void spaces are
deliberate empty regions that stay empty until explicitly removed or
explicitly focused before the next window maps. Empty leaves created by
`node --split DIR COUNT` are queued placement slots — upcoming clients
consume them in tree order before normal insertion splits another window.

### `monitor` — output operations

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a monitor |
| `-d`, `--reset-desktops` | `NAME...` | replace the monitor's desktop ring: the names go to its desktops in order, more names add desktops, and the rest is removed (an error when one is not empty). The monitor shows the same desktop as before; when that one is removed, the one it showed last |
| `-a`, `--add-desktops` | `NAME...` | append desktops to the ring |
| `-o`, `--reorder-desktops` | `NAME...` | reorder the existing ring |
| `-s`, `--swap` | `SEL` | swap desktop rings between two monitors |
| `-n`, `--rename` | `NAME` | rename the monitor |
| `--mode` | `WxH[@RATE[Hz]]` | set output mode; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode (shale extension) |
| `--scale` | `FACTOR` | set output scale (shale extension) |
| `--pos` | `X,Y` | set output position in the layout (shale extension); its floating windows keep their place on it |
| `--transform` | `VALUE` | set `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, or `flipped-270` |
| `--enabled` | `true\|false` | enable or disable the physical output |
| `--primary` | | make this monitor primary: stored as `monitor.primary` by EDID identity, so it survives reconnects. The primary hosts the lock prompt and is what shells should treat as the main screen |
| `--mirror` | `SRC_SEL\|off` | clone `SRC_SEL` onto this output. The mirror leaves the logical layout (its desktops migrate as on disconnect, its layer surfaces are closed and its `wl_output` is withdrawn, so clients see one screen) and shows the source's frames letterboxed to its own mode. `off` restores it as a normal monitor. While locked a mirror stays black until the source has presented its lock-covered frame |

Monitor selectors also accept a connector name (`HDMI-A-1`) when the monitor
has been renamed. `query -M --json` marks the primary with `"primary":true`
and lists active mirrors as extra entries with `"id":null`, `"mirror_of"` set
to the source connector, and `mirror_frames`/`mirror_showing` render stats.
An output positioned overlapping a larger one becomes a region mirror of it
(`"mirror_region":true`); its `rectangle` is where it was placed, and
`--pos` moves it like any monitor.

Mode, scale, transform, enabled state, and position flags in one command are
validated and committed together. Scale is a number from
0.5 to 8, also a fraction such as 1.5. Disabling the last enabled output is
rejected. A disabled output or a mirror keeps its name: output settings find it by
its name, connector or `<MAKE>:<MODEL>:<SERIAL>` identity, and it comes back with its name, desktops
and windows. When another monitor takes the name in the meantime, the name is of that one. Relative
selectors name only enabled logical monitors. `--enabled false` must be issued alone; it cannot be
combined with other output settings or logical monitor operations such as
desktop mutation, focus, rename, or swap. Focus on a monitor with no output (a parked role
monitor, or a suspended one) is rejected with `monitor has no output`. `node -f` and `desktop -f`
answer the same for a window or a desktop of a disconnected monitor. The focus stays where it was.

### `group` — hybrid workspace groups & dynamic monitor policy

| Flag | Args | Description |
|---|---|---|
| `-r`, `--role` | `NAME IDENTITY` | declare/update a monitor role bound to an EDID identity (new roles default to `park` policy). Another `NAME` for the same identity renames the role: it keeps its policy and fallback, the groups, fallbacks and `config -r` settings that name it follow, and windows that wait for its monitor still go home. Fails with `role '<NAME>' is already bound to another monitor` when another identity holds `NAME`; the role is unchanged. `NAME` cannot contain `:`, which separates the parts of `role:desktop` |
| `--policy` | `NAME POLICY` | set a role's missing-monitor policy: `park`, `collapse`, or `move_to_fallback` |
| `--fallback` | `NAME ROLE` | set the role to collapse/move onto when its monitor disconnects (combines with a preceding `--policy` for the same role in one command) |
| `-g`, `--group` | `NAME MEMBER...` | declare/replace a workspace group, each `MEMBER` is `role:desktop` |
| `-a`, `--activate` | `NAME` | activate a group: focuses each live member role's mapped desktop |
| `-m`, `--move` | `ROLE MONITOR_SEL` | explicitly reclaim a parked/collapsed/moved role's desktops onto a live monitor |

### `query` — read-only introspection

| Flag | Args | Description |
|---|---|---|
| `-N`, `--nodes` | | list matching node IDs, one per line |
| `-D`, `--desktops` | | list matching desktop names, one per line |
| `-M`, `--monitors` | | list matching monitor names, one per line (bspwm-compatible terse form) |
| `-T`, `--tree` | | dump the selected subtree as JSON |
| `-H`, `--history` | | dump focus history as JSON |
| `-S`, `--stack` | | dump stacking order as JSON |
| `-R`, `--roles` | | dump monitor roles, their bound identities and disconnect policies as JSON (§13) |
| `-G`, `--groups` | | dump workspace groups and their role→desktop members as JSON (§13) |
| `-m`, `-d`, `-n` | `SEL` | scope the query to a monitor/desktop/node selector |
| `--windows` | | dump all switchable windows as JSON objects with node ID, app_id, title, state, layer, focus/visibility, geometry, the client's committed `content_size` (at rest Shale draws it at native size inside the box less borders: centered when smaller, clipped at the top-left when larger; only a scale animation scales it), monitor, and desktop (shale extension; useful for rofi script-mode switchers) |
| `--effects` | | dump scenefx-backed effect state as JSON (shale extension) |
| `--perf` | | dump live frame-commit timing as JSON: uptime, frame count, fps, avg/max `wlr_scene_output_commit` time in µs, the number of visible blur nodes, where the node and every scene ancestor are enabled (`blur_nodes_active`) and how many of them sample the preblurred background cache (`blur_nodes_cached`), how often an Overview card was built again for new content of its window (`card_rebuilds`) or got another texture (`card_textures`) (shale extension; see `output_frame()` in src/output.c for how these are sampled) |
| `--blur` | | dump blur render state as JSON (shale extension): the folded global kernel (`folded_strength`, `passes`, fractional `radius`, `reach_px` sample reach), per-output background cache state (`background_cache` is true only while a visible node reads the cache) and counters (`frames`, `background_rebuilds`), and one entry per visible blur node (window or layer surface; the node and every scene ancestor enabled) with its `path` (`cached`, `cached:xray`, or `live:<reason>` — `animating`, `no-background-cache`, `cross-output`, `backdrop-in-reach`, `reduced-strength`, `layer-surface`), `blocked_by` for `backdrop-in-reach`, and `frames.live`/`frames.cached` counting frames whose damage reached the node and were re-blurred vs served from the cache. Path transitions are also logged at debug level (`shale -d`) as `blur: window 0x… (app) old -> new`. |
| `--json` | | with `-M`, emit the identity-bearing monitor object array from §6 instead of the terse name list; no effect on `-N`/`-D` (still terse) or `-T`/`-H`/`-S`/`--windows`/`--effects`/`--perf`/`--blur` (already JSON) |

> **Deliberate bspc divergence:** `-T`/`--tree` with no `-n` selector dumps
> only the tiled BSP tree. Floating nodes are detached from that tree
> while floating (see §10) and live in a separate internal list, so they
> are absent from the whole-tree dump — unlike bspwm, where floating
> nodes remain part of the same tree structure. A floating node is still
> reachable via `query -T -n <id>` / `-n focused`, and still appears in
> `query -S`. A fullscreen window is absent too. The place that such a window
> keeps in the tree (see `node --state`) does not show in any query or selector.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | add a rule; pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | remove one rule by index, or all rules |
| `-l`, `--list` | | list active rules |

Options (space-separated `key=value` after the pattern): `desktop=<SEL>`,
`monitor=<SEL>`, `state=<tiled\|floating\|fullscreen\|scratch>`,
`layer=<below\|normal\|above>`, `follow=<on\|off>`, `sticky=<on\|off>`,
`hidden=<on\|off>`, `border=<on\|off>`, `center=<on\|off>`, plus shale
effect extensions `opacity=<0.0-1.0>`, `corner=<0\|PX>`, `blur=<on\|off>`,
`blur_xray=<on\|off>`, `blur_ignore_transparent=<on\|off>`,
`dim_inactive=<0.0-1.0>`,
`animation=<default\|appear\|slide-right\|slide-up\|skippy\|none>`,
`animation_curve=<linear\|ease-out\|cubic-bezier(x1,y1,x2,y2)>`.
Effect options apply at map time and live on rule add/remove for
already-managed clients — see §10 and §12.

2026-10-15 amendment: Xwayland border rules override the client Motif border
preference; frame extents and floating content geometry update together.
`focus=<on\|off>` additionally controls keyboard focus at map/grab time for
override-redirect Xwayland utilities (for example Flameshot). It does not
make them managed layout nodes.

### `config` — runtime settings

```
shalec config <KEY>                 # get current value (global)
shalec config <KEY> <VALUE>         # set value, effective immediately
shalec config -m <SEL> <KEY> [VALUE]  # monitor-scoped get/set
shalec config -d <SEL> <KEY> [VALUE]  # desktop-scoped get/set
shalec config -r <ROLE> <KEY> [VALUE] # role-scoped get/set (§13)
```

Lookup order where a desktop context is known: desktop → monitor →
global. Core keys mirror bspwm's config names unchanged: `border_width`,
`window_gap`, `split_ratio`, `borderless_monocle`, `gapless_monocle`,
`focused_border_color`, `normal_border_color`, `urgent_border_color`,
`presel_feedback_color`, `presel_feedback_fill_alpha`, `focus_follows_pointer`,
`pointer_follows_focus`, `pointer_follows_monitor`, `pointer_modifier`,
`pointer_action1/2/3`, `pointer_move_preview_color`, and
`pointer_move_preview_fill_alpha`. Empty-desktop targets use the quieter
`pointer_move_preview_empty_fill_alpha` (default 0.14) and a centered fraction
of the output selected by `pointer_move_preview_empty_scale` (default 0.72,
clamped to 0.1--1.0). `pointer_move_preview_fade_duration_ms`
controls the initial fade (default 100), while
`pointer_move_preview_duration_ms` controls eased geometry transitions between
targets (default 120). Both are clamped to 0--500; use 0 for immediate
movement. The pointer-move preview uses Sway's
five drop zones: the centered region swaps locations, while the four edge
zones (each 30% of the target's shorter dimension) insert the dragged window
on that side and change the BSP split axis as needed. Edge zones that cannot
produce a valid split -- including ones that violate the configured minimum
window dimensions, target a monocle desktop, or would reinsert direct siblings
in their existing axis and order -- are not shown and cannot be committed.
Color values accept `#RRGGBB` or `#RRGGBBAA`.
`window_gap` is the outer gap applied where a leaf's edge meets the
desktop's usable-area boundary; `window_gap_inner` is applied where a
leaf's edge meets a split fence against a sibling (split each get half of
it, so two adjacent windows are `window_gap_inner` apart in total).

Shale-extension namespaces:

| Namespace | Keys |
|---|---|
| `opacity.*` | `enabled`, `default` |
| `blur.*` | `enabled`, `strength`, `exclude`, `xray`, `ignore_transparent`, `passes`, `radius`, `noise`, `brightness`, `contrast`, `saturation` |
| `shadow.*` | `enabled`, `blur_sigma`, `offset_x`, `offset_y`, `color` |
| `dim_inactive.*` | `default`, `unfocused_color`, `urgent_color` |
| `corner.*` | `radius` |
| `floating.*` | `width_ratio`, `height_ratio` |
| `animation.*` | `window_open`, `window_close`, `move`, `resize` (legacy flat durations; extend a profile's duration when it's otherwise 0, never introduce a track the profile omits), `profile` (`default\|appear\|slide-right\|slide-up\|skippy\|none`, default `default`), `curve` (global curve override, same syntax as the `animation_curve=` rule option, default unset), `layer.<namespace-glob>` (per-namespace profile override for layer-shell surfaces, e.g. `animation.layer.waybar appear` — see §12) |
| `bindings.*` | `chain_timeout_ms`, `repeat_delay_ms`, `repeat_interval_ms` |
| `scratchpad.*`, `scratch.*` | `spawn_command`, `default`, `profile_<NAME>`; `width_ratio`, `height_ratio` |
| `easymotion.*` | `keys`, `font`, `font_file`, `font_size`, `padding_x`, `padding_y`, `min_width`, `min_height`, `corner_radius`, `border_width`, `background_color`, `border_color`, `text_color` |
| `overview.*` | `mode`, `filter`, `layout`, `action`, `animation`, `blur`, `focus_follows_mouse`, `switch_release_key`, `outer_gap`, `inner_gap`, `section_gap`, `section_label_height`, `min_preview_short_edge`, `max_preview_scale`, `dim_color`, `selection_color`, `selection_width`, `workspace_gap`, `workspace_strip_height`, `workspace_background_color` |
| `preview.*` | `max_fps` |
| `layout.*` | `min_window_width`, `min_window_height`, `min_window_width_ratio`, `min_window_height_ratio` |
| `navigation.*` | `cross_monitor` |
| `session.*` | `vt_switching` |
| `xwayland.*` | `enabled` |
| `idle.*` | `dim_color`, `fade_duration_ms`, `power_fade_duration_ms` |

`opacity.*`/`blur.*`/`corner.*` set the defaults consumed by scenefx
setters (§10); they are not shale's own render passes.
The complete key-by-key defaults, types, effective ranges, scoping behavior,
Lua API, and dynamic-key families are catalogued in
`docs/configuration-and-features.md`.

### Staged and modal bindings

`bind()` and `wm --bind` accept up to eight chords. Separate chords with `;`
for a tmux-style one-shot leader, or with `:` for a locked key table:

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

Before the second chord is entered, a one-shot chain expires after
`bindings.chain_timeout_ms` (1000 ms by default). Locked tables do not expire;
press Escape to leave them. Prefix a chord with `@` to match key release or
`~` to replay the event to the focused client. Bindings fire once by default;
set `bindings.repeat_delay_ms` to a positive value to opt into compositor-side
repeat globally.

`wm --bind COMBO --repeat-delay MS --repeat-interval MS -- CMD...` sets the
repeat of one binding. Each flag is optional: a flag left out inherits the
global `bindings.repeat_*` value when the key fires, and `--repeat-delay 0`
disables repeat for that binding. A negative or non-integer value is an error.
`wm -d` shows a flag that was given as `repeat_delay_ms` or
`repeat_interval_ms` in the binding's entry. Any key release,
Escape in a table and a session lock end a held repeat.

### `wm` — compositor-level control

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

> Unlike `bspc wm -r`, shale's compositor process *is* the display server
> — there's no separate X server keeping client connections alive across a
> restart. `-r` resets what's actually resettable (config store, rule
> store, bind table) without touching the tree, scene graph, or any client
> connection. `-R` is the literal "drop everything" restart.

**`-d`/`--dump-state` schema:**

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
  "bindings": [{"combo": "super+j", "command": ["shalec", "easymotion"]},
               {"combo": "super+Left", "command": ["sh", "-c", "..."], "repeat_interval_ms": 30}],
  "monitors": [{"name": "desk-left", "desktops": ["1", "2", "3"]}],
  "config_error": "init.lua:2: config: unknown config key 'no_such.key'",
  "config_errors": ["init.lua:2: config: unknown config key 'no_such.key'",
                    "init.lua:9: bind('super+NotAKey'): unknown keysym 'NotAKey'"],
  "config_error_count": 2
}
```

`tree` is the same object `query -T` would return for the focused
desktop. `config_errors` lists what the last `init.lua` load (startup or reload) reported, in order:
the first 32 errors; one over 511 bytes loses its middle, shown as `...`. `config_error_count` counts all of them. `config_error` is the first one, or
`null` when the load had no error. A shell that connects after startup reads them here. The dump is for introspection and diffing only; shale cannot load
it back.

`config.monitors`/`config.desktops` key scoped config by the monitor's
and desktop's *name* rather than shale's internal runtime id (which is
reassigned on every restart).

### `scratchpad` — shale-only extension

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

See §10 for the architecture. Config keys: `scratchpad.spawn_command`,
`scratchpad.default`, `scratchpad.profile_<NAME>` (up to 16 profiles),
`scratch.width_ratio`, `scratch.height_ratio` (default `0.5`, centered).

### `easymotion` — compositor-native target labels

```
shalec easymotion [ACTION...]
```

Shows one-key labels over visible windows and grabs the next keypress.
The default action is `node -f {}`. A custom action is joined from
`ACTION...` and must contain `{}`, which is replaced with the selected
node ID before dispatching through shale's normal IPC parser, for example
`shalec easymotion node {} -c`. `Escape` cancels the modal without
running an action. Config key: `easymotion.keys` (default
`abcdefghijklmnopqrstuvwxyz`). Label styling is controlled through
`easymotion.font`, `easymotion.font_size`, `easymotion.padding_x`,
`easymotion.padding_y`, `easymotion.min_width`, `easymotion.min_height`,
`easymotion.corner_radius`, `easymotion.border_width`,
`easymotion.background_color`, `easymotion.border_color`, and
`easymotion.text_color`. `easymotion.font_file` (default empty) points
directly at a `.ttf`/`.otf` file instead of naming an installed font
family; when set, the file is registered with fontconfig and its family
name is used in place of `easymotion.font`. An invalid or unreadable path
logs an error and falls back to `easymotion.font`/`"Sans Bold"` rather
than failing the command.

### `overview` — global Exposé, window switcher, workspace carousel, and activities view

```
shalec overview [toggle|open|close]
    [--mode expose|switch|workspaces|activities]
    [--filter all-desktops|current-desktop|current-app]
    [--layout natural|grid] [--reverse]
    [--action "node -f {}"]
```

With no verb, `toggle` is implied. Exposé mode creates a compositor-owned,
sectioned mosaic for every connected monitor and includes the complete desktop
ring on each monitor. Natural layout preserves source-window spatial
relationships and falls back to the deterministic common-scale packed grid
when overlap removal cannot fit. Switch mode is a separate centered filmstrip
across the complete output layout; repeated invocations cycle and releasing
`overview.switch_release_key` commits. Opening and closing interpolate retained
multi-buffer cards between source and target boxes using
`overview.animation` (default `skippy`) without resizing clients. Source commits
are coalesced to one retained-preview refresh per output frame. The card of a
window on a hidden desktop moves too, at most `preview.max_fps` times a second.

`workspaces` mode is the experimental workspace carousel. It renders every desktop,
including empty desktops, as an aspect-correct miniature on its owning monitor.
The active desktop starts selected. Arrow keys, `h/j/k/l`, or Tab move through
the global monitor/desktop order; Enter, Space, or clicking a miniature jumps to
it. Clicking a window inside a miniature jumps to and focuses that window.

Arrow keys or `h/j/k/l` move the selection, `Tab` advances, `Enter`, `Space`,
or left click focuses the selected window, middle click requests a graceful
close, and `Escape` cancels without changing focus. Opening, closing, and
transition interruption are idempotent.

`activities` mode is an experimental GNOME-Activities-style hybrid: a slim workspace
switcher strip (no per-window mini previews) sits along the top of each
monitor, and the same sectioned Exposé mosaic used by `expose` fills the
remaining area beneath it, grouped by desktop. Clicking a card behaves as in
`expose` (focuses that window and closes the overview); clicking a workspace
box in the strip jumps to that desktop, as in `workspaces` mode. Keyboard
navigation (arrows, Tab, Enter/Space, Escape) only drives card selection, the
same as `expose`; there is currently no keyboard binding to move the
workspace-strip selection in this mode. `activities` accepts zero windows
(an empty desktop still shows the switcher strip).

`overview.mode` is `expose` (default), `switch`, `workspaces`, or `activities`;
`overview.layout` is `natural` (default) or `grid`. `overview.filter` is
`all-desktops` (default), `current-desktop`, or `current-app`. `overview.action`
defaults to `node -f {}` and uses the same internal IPC substitution
convention as EasyMotion. Geometry and appearance are controlled by
`overview.outer_gap`, `overview.inner_gap`, `overview.section_gap`,
`overview.section_label_height`, `overview.min_preview_short_edge`,
`overview.max_preview_scale`, `overview.dim_color`, `overview.selection_color`,
and `overview.selection_width`. `overview.blur` optionally enables the SceneFX
backdrop blur and `overview.focus_follows_mouse` controls hover selection. The
built-in default binding is `Super+Tab`. Workspace-strip geometry and styling
use `overview.workspace_gap`, `overview.workspace_strip_height`, and
`overview.workspace_background_color`; the `activities` mode's slimmer strip
band uses `overview.activities_strip_height` (fraction of monitor height,
default `0.16`) instead of `overview.workspace_strip_height`.

### `subscribe` — event stream

```
shalec subscribe [EVENT_TYPE...] [--json]
```

No event types given subscribes to all of them. `--json` switches to
newline-delimited JSON objects; both modes carry identical information.

## 6. JSON schemas

Every JSON payload's root object carries `version` (protocol version, see
§3) and `type`. Evolution is additive-only: new fields may appear; a
client must ignore fields it doesn't recognize rather than fail. Removing
or repurposing a field is a breaking change and bumps §3's version.

### `query -T` response (excerpt)

The root object's own `type` is always the literal string `"tree"` (per
the root-wrapper rule above); a node's leaf-vs-container discriminator is
a distinct field, so the node itself is nested under `root` rather than
merged into the wrapper — that avoids two different things both wanting
the key `type` on the same object. An empty tree (no windows on the
scoped desktop) is `{"version": 2, "type": "tree", "root": null}`.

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

A container node instead has `"type": "container"`, `"split_type"`,
`"split_ratio"`, `"first_child"`, and `"second_child"` (each a nested node
object or `null`) in place of `"client"`.

`animation.profile` is the resolved profile name (rule `animation=` override, else the
`animation.profile` config value) — see §12 for how it combines with the legacy
duration ints. The per-kind/per-track/curve breakdown (`"fade,140ms,easeOut"`-style)
this field once aspired to isn't exposed yet; `profile` plus the four legacy
durations is the current introspection surface.

### `query --effects` (scenefx-backed)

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

SceneFX owns damage, blur and corners, so this reports the configured state and the renderer, and no
pass counters.

### `query -M --json` monitor object

Plain `query -M` (no `--json`) stays terse: monitor names, one per line,
bspwm-compatible. `--json` returns a JSON array of these objects instead.
Live monitor objects include their current transform, scale, and enabled state;
disabled physical outputs are absent until re-enabled because they have no
live logical monitor.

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
  "content_rectangle": {"x": 0, "y": 0, "width": 3840, "height": 2160}
}
```

`name` is the logical, identity-stable name (§11) if one was assigned via
`monitor -n` against an identity selector, else it defaults to
`connector`, and follows it after a replug on another connector. External
tools that want replug-stable targeting (wallpaper spawners, status bars)
should assign a `name` and key off it, not `connector`.

### Event catalogue

Terse mode (default, bspwm-compatible), space-separated fields, IDs in hex:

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
role_move_to_fallback 0x2 laptop
role_restore 0x2 laptop
```

A `node_*` or `pointer_action` event names the monitor and the desktop that the node is on, not the
focused ones. A scratchpad window is on no desktop: its events name the focused ones. `node_transfer`
names the place before the move, then the place after it.

`monitor_geometry` comes when the `rectangle`, `content_rectangle`, scale or transform of an enabled
monitor changed (the fields of `query -M --json`), from any source: `monitor`, `config`, a reload or an
output-management client. All changes of one command or reload give one event per changed monitor, after
the answer to the command. A new monitor sends its first one after `monitor_connect`. The line has the
`rectangle`; JSON has both rectangles. For the scale and the transform, query. Panel reservations are not
part of `content_rectangle` and send no event. A monitor that is disabled, or that returns with the
geometry it had, sends none.

`desktop_focus` also comes when a changed `desktop` list of `monitor()` applies, on a reload or when an
output returns: the monitor and the desktop that it shows now. `report` follows it, as after each event.

`report` is emitted after every state change: the bspwm-style
colon-separated status line. Any bspwm-driven polybar/waybar module that
parses `report` works against `shalec subscribe report` unmodified.

JSON mode (`--json`), one object per line, same event set:

```json
{"event":"monitor_geometry","monitor":"0x2","rectangle":{"x":0,"y":0,"width":2560,"height":1440},"content_rectangle":{"x":0,"y":0,"width":2560,"height":1440}}
{"event":"node_focus","monitor":"0x2","desktop":"0xa","node":"0x1c"}
{"event":"node_presel","monitor":"0x2","desktop":"0xa","node":"0x1c","dir":"east","ratio":0.62}
{"event":"node_state","monitor":"0x2","desktop":"0xa","node":"0x1c","state":"floating","value":true}
{"event":"config_reload_error","error":"init.lua:12: attempt to call global 'bnid' (a nil value)","errors":["init.lua:12: attempt to call global 'bnid' (a nil value)"],"error_count":1}
{"event":"idle_state","state":"dim"}
```

`config_reload_error` fires once for each `SIGUSR1` reload that reports an error. The bad items are
skipped and the rest applies; after an error in `init.lua` itself the live state stays (see
[load and reload](configuration-and-features.md#load-and-reload-behavior)). `error`, and the terse line, is the
first error. `errors` lists the first 32 in order and `error_count` counts all. Startup sends no event, since
no client can be subscribed yet: read `config_errors` in `wm -d`.

No ordering guarantee is made *between* distinct event types emitted for
the same logical change beyond what's documented per-event; `report`
always fires last for a given state change.

`idle_state` fires on entering each `idle{}` stage -- `state` is that stage's `action` string verbatim (`"dim"` or
whatever command an escalation stage runs, e.g. `"swaylock"`) -- and once
more with `state` `"active"` when input activity returns from any stage.
`"dim"` is an internal scene-wide overlay; every other action spawns as a
shell command through the same helper `autostart{}`/`scratchpad` use.

`node_state ... floating on` is also emitted when a new window can't be
tiled into a full BSP tree (no leaf has room to split without violating
`layout.min_window_width`/`layout.min_window_height`) and is placed as a
floating window instead. This automatic fallback is also logged at
`WLR_INFO`; it is not silent.

## 7. Errors

Status byte `1` (parse) vs `2` (execution) is the contract (§2); payload
text is informational only, never parsed by a well-behaved client. There
is no separate numeric error-code table — status byte + subject/verb
context is sufficient given the one-request-per-connection model, and a
numeric code table adds a compatibility surface with no real consumer
today. (Revisit if a client genuinely needs machine-readable error
categories beyond parse/execution.)

## 8. Compatibility

Wherever bspc has a subject/verb, `shalec` uses the identical grammar and
output. Extensions are additive: new subjects (`wm --bind`, `scratchpad`),
new namespaced config keys, new rule options. A script written for `bspc`
works against `shalec` when `bspc` resolves to `shalec` on `$PATH`, for
anything that doesn't touch a shale-only feature. A shell alias is **not**
enough for hotkey replay: shale runs bound commands through `sh -c`
directly, and those child shells don't inherit interactive aliases — use a
real `bspc` wrapper/symlink in a directory prepended to `PATH` before
launching shale (see `test/phase4_bspc_path.sh`).

Unknown flags and unknown subjects are rejected with status `1`. Unknown
JSON fields on client requests (none currently accept JSON input — all
input is argv-shaped) are moot; unknown fields in JSON *responses* must be
ignored by clients per §6.

## 9. Effect application (scenefx)

Effect config (`opacity.*`, `blur.*`, `corner.*`) and
per-window rule overrides (`opacity=`, `corner=`, `blur=`) resolve to an
*effective value* per window exactly as documented in earlier sections,
but the sink is scenefx: `wlr_scene_buffer_set_opacity`,
`_set_corner_radius`, `_set_blur`, called once at map time
and again on rule add/remove for already-managed clients. Shale does not
track its own run/skip/dirty counters for these — see §6's `query
--effects` note. `blur.exclude` (comma/whitespace-separated `app_id=`/
`class=`/`instance=`/`title=` patterns) suppresses the blur setter call
for matching windows.

## 10. Scratchpad architecture

Ported from
[0mega24/bspwm's `scratchpad` branch](https://github.com/0mega24/bspwm/tree/scratchpad),
with one deliberate architectural change: bspwm's fork keeps a scratchpad
window as a regular tree leaf carrying a `scratch` node flag. Shale does
not — a scratchpad window is never inserted into the BSP tree at all. It
lives in a dedicated list on the compositor, entirely outside the node
graph, so toggling it never triggers a tiled relayout and can never be
accidentally tiled by a tree operation. A window becomes a scratchpad
window declaratively: `rule -a CLASS state=scratch`.

Three invariants are unconditional baseline behavior, not optional config
(a deliberate deviation from the fork, which gates its equivalent behind a
debounced, opt-in setting):

- **Always on top while visible** — reasserted after every focus change.
- **At most one visible at a time** — every show path hides every other
  entry first.
- **Hides immediately on blur, no debounce** — the instant keyboard focus
  moves to a different surface, a visible scratchpad window hides itself.
  Clicking/refocusing the same surface keeps it visible.

`promote` removes a visible scratchpad window from the scratchpad list,
inserts it into the focused workspace as a managed node, and sets its
`locked` flag.

`demote` is the inverse: it takes the focused managed window (tiled,
floating, fullscreen or maximized) out of its workspace, returns it to the
scratchpad and hides it. `promote` gives it its layer and flags back. The profile defaults to the one the window had
before promotion, else its app_id, so `scratchpad toggle <profile>` finds it
again. `move` toggles: it promotes a focused visible scratchpad window and
demotes anything else. While promoted, `scratchpad toggle <profile>` focuses
the tiled window instead of spawning a second instance. Profile names match
case-insensitively, so an app_id of `Spotify` answers `toggle spotify`.

Hiding a focused scratchpad window (toggle, hide, demote, close) returns
keyboard focus to the most recently focused visible window on the focused
workspace, or clears it when the workspace is empty.

## 11. Monitor identity & profiles

**Problem this solves:** a monitor's connector name (`DP-1`, `HDMI-A-1`)
identifies a physical *port*, not a physical *monitor*. Move a cable to a
different port, dock/undock a laptop, or reconnect through a different
hub, and the connector name changes even though it's the same screen — so
anything keyed by connector name (desktop ring, position, scoped config,
which wallpaper to show) silently resets. bspwm doesn't have this problem
because X11 has no equivalent hot-plug identity question at this layer;
shale does, because Wayland output objects are created fresh per connect
with wlroots handing back whatever the kernel calls that port this time.

**Identity.** Every `shale_monitor` bound to a real output additionally
carries an EDID-derived identity: `make`, `model`, `serial` (from
`wlr_output`'s `make`/`model`/`serial` fields, populated by wlroots from
the connected display's EDID). This identity is exposed:
- As a selector form, `<MAKE>:<MODEL>:<SERIAL>` (§4), usable anywhere a
  monitor selector is accepted, including targeting a monitor **before**
  it's physically connected.
- In `query -M --json` output, alongside the connector name and the
  logical (possibly user-renamed) name.
- In `monitor_connect`/`monitor_disconnect` events (new event names,
  emitted in addition to the existing hot-plug graph transition — see
  §6's event catalogue), so external tools (wallpaper spawners, status
  bars) can react to identity rather than connector name.

A monitor missing usable EDID fields (rare, but real for some KVMs/
adapters) falls back to `unknown:unknown:<connector-name>` as its
identity — stable within one boot, not guaranteed stable across a cable
move, which is the honest limit of what EDID-less hardware allows. A monitor
with no serial gets `<MAKE>:<MODEL>:<connector-name>`, with the same limit: on
another connector it is a new monitor. Its windows then stay where the unplug
put them; a role with the `park` policy keeps them until the old connector is
back or `group -m` moves the role.

The identity is cached on the logical monitor rather than borrowed only from
the current `wlr_output`. This matters during a VT switch: wlroots destroys
DRM output objects while the session is inactive and recreates them on resume.
Shale parks the logical monitors and their desktop rings during that interval,
then rebinds recreated outputs by cached identity, independent of connector
enumeration order. A monitor still absent after the resume scan is processed
through the normal physical-disconnect policy. Transient VT suspension does
not emit monitor disconnect/connect events or merge desktops onto another
output.

**Profiles.** Any `monitor`/`desktop`/scoped-`config` command targeting an
identity selector for a monitor that isn't currently connected doesn't
error — it's stored as a **pending profile** keyed by that identity. The
moment an output connects whose EDID identity matches, shale applies every
pending command for that identity, in the order they were issued, before
the monitor's first relayout. `init.lua` declares the same with `monitor()`
(below) — no separate profile file, no external daemon required
(unlike kanshi, which applies profiles from outside over
`wlr-output-management` and only helps with mode/position/scale, not
desktop rings or shale's own scoped config):

```sh
# monitor profiles, applied whenever each
# physical monitor connects, regardless of which port it's plugged into
shalec monitor "DEL:U2720Q:ABC123"  --pos 0,0    --mode 3840x2160@60
shalec monitor "DEL:U2720Q:ABC123"  -d "1 2 3 4"
shalec config  -m "DEL:U2720Q:ABC123" window_gap 12

shalec monitor "AUO:B140HAN:0"      --pos 3840,0 --mode 1920x1080@60
shalec monitor "AUO:B140HAN:0"      -d "5 6"
```

`monitor -n NAME` against an identity selector sets a **stable logical
name** for that identity, re-applied on every future connect regardless of
connector — this is what a per-monitor wallpaper spawner should key off,
since it's shale-assigned and identity-stable rather than kernel-assigned
and port-stable:

```sh
shalec monitor "DEL:U2720Q:ABC123" -n desk-left
shalec monitor "AUO:B140HAN:0"     -n laptop-panel
# in a wallpaper script, after shale assigns the stable names above:
swaybg -o desk-left     -i ~/wallpapers/desk.png   -m fill &
swaybg -o laptop-panel  -i ~/wallpapers/laptop.png -m fill &
```

Wallpaper rendering itself stays out of shale's scope (the project roadmap (docs/roadmap.md)'s
"Never" list — no compositor-side asset rendering); what shale owns is
making sure the *name* an external tool targets is stable across replugs,
which is the actual reusability problem.

The persistent Lua form supports the complete output surface:

```lua
monitor("DEL:U2720Q:ABC123", {
    pos = {0, 0},
    mode = "2560x1440@144",
    scale = 1,
    transform = "90",
    enabled = true,
    desktop = {"1", "2", "3", "4"},
    name = "desk-left",
})
```

`scale` is an integer number, `transform` uses the values documented for the
IPC flag, and `enabled` is a Lua boolean. An invalid value costs only its field. When the backend
refuses the output state, the outputs keep their settings and the rest of the file applies.
Output fields omitted by a later reload are not reset;
set the desired replacement explicitly. A live IPC or output-management change
overrides a persistent profile until its line in the file changes or the monitor reconnects.

**What "resets to default" on a genuinely new monitor.** An identity never
seen before gets shale's existing bootstrap behavior: default desktop
ring, default position (appended per the existing rectangle-sort hot-plug
policy), global (unscoped) config. There's no silent guessing at intent
for hardware shale has never been told about.

## 12. Animations

Shale owns animation timing, easing, and rule resolution itself — SceneFX
just applies the opacity/scale/position values shale computes each frame
(`wlr_scene_buffer_set_opacity`/`set_dest_size`, `wlr_scene_node_set_position`).
There's no picom process and no separate compositing pass; the same
`shale`/`shale_lib` process that owns the tree owns the tween.

**Kinds.** Every animatable event is one of five *kinds*: `open` (new
window maps), `show` (an existing hidden window becomes visible — same
shape as `open`), `hide` (scratchpad/workspace hide, fades before actually
disabling the scene node), `close` (Shale-initiated `node -c`/`-k` or
`scratchpad close`; plays a fade/shrink before sending the real
close/kill), `geometry` (a tiled/floating layout box changes — the real
layout target updates immediately, only the on-screen box is tweened).

**Tracks.** Each kind can drive opacity, a uniform box-center-anchored
scale, and/or a pixel offset (for slide profiles) — all three collapse
into one box-interpolation mechanism internally (scale and slide are both
just "tween from a different box to the target box").

**Curves.** `linear`, `ease-out` (smoothstep), or an arbitrary
`cubic-bezier(x1,y1,x2,y2)` (`x1`/`x2` in `[0,1]`, same convention as CSS —
`y1`/`y2` may exceed `[0,1]` for overshoot/bounce). Selectable per-window
via the rule option `animation_curve=`, or globally via config key
`animation.curve`; falls back to whatever curve the resolved profile
defines for that kind if neither override is set.

**Profiles.** `animation.profile` (global config, default `default`) or
the rule option `animation=<profile>` (highest precedence) select one of:

| Profile | Behavior |
|---|---|
| `default` | picom-parity: fade+scale open/show (0.6→1.0, 400ms), fade hide (200ms), fade+shrink close (200ms), linear geometry tween (200ms) |
| `appear` | fast opacity-only appear/disappear (~120ms), no geometry tween — for status bars, lock screens |
| `slide-right` | slide-in/out from the right + fade (~200-250ms) — for notification daemons |
| `slide-up` | small slide from below + fade (~150ms) — for popup menus |
| `skippy` | scale+fade (0.8→1.0, ~200ms) — for window-switcher/overview tools |
| `none` | every kind disabled — today's pre-animation instant behavior |

Only `default`'s durations come from a real picom config; the others are
first-draft placeholders pending
tuning against real-world use.

**Resolution precedence** (implemented by `shale_animation_resolve()` in
`src/animation_profile.c`), per kind: (1) rule `animation=` override, (2)
global `animation.profile`; if the resolved kind's duration is `0`, (3)
fall back to the matching legacy flat duration key
(`animation.window_open`/`window_close`/`move`/`resize`) —
this only *extends* duration, it never adds a track the profile
intentionally omits (so `animation.move` doesn't make `appear` start
tweening geometry, and `animation.profile none` stays fully disabled even
if the legacy keys are nonzero). Curve resolves separately: rule
`animation_curve=` > global `animation.curve` > the profile's own curve.
Fullscreen windows never get the scale track.

**Layer-shell surfaces** (status bars, notification daemons running as
native Wayland clients, not Xwayland) get a parallel path matched by namespace
instead of app-id/class via
`animation.layer.<namespace-glob>=<profile>` (for example,
`shalec config animation.layer.waybar appear`), fnmatch'd against
`wlr_layer_surface_v1`'s `namespace` string. Their open and close tracks use
the selected profile; close retains the last buffers before unmap just like a
toplevel. Xwayland status bars, notifiers, lock screens, and switchers map as
ordinary Xwayland toplevels and use the normal rule engine.

**Introspection.** `query -T`'s `effects.animation` and `query --effects`'s
`animation` object report the resolved profile name (`"profile"`) plus the
five legacy duration ints — see §6. There's no per-kind/track/curve
breakdown exposed yet; that's a possible future extension once there's a
concrete client that needs it.

## 13. Workspace groups & dynamic monitor policy

**Problem this solves:** a hybrid laptop-plus-external-monitor daily
driver has two recurring needs neither `monitor`/`desktop` addresses on
their own: naming a cross-monitor *set* of desktops that should focus
together as one logical "workspace" (e.g. "1" means code on the external
panel and chat on the laptop panel), and deciding, deterministically, what
happens to a monitor's desktops the moment that monitor's cable comes out
— rather than falling back to whichever ad hoc monitor `monitor.c`'s
existing hot-plug policy happens to pick. `group` (a new IPC subject,
`src/workspace_group.c`) gives both a durable, identity-bound model
instead of a one-off script reacting to `monitor_disconnect`.

**Roles.** A role (`shalec group -r NAME IDENTITY`, or Lua
`role(name, {identity=..., policy=..., fallback=...})`) binds a stable
logical name to a monitor's EDID identity (`<MAKE>:<MODEL>:<SERIAL>`, §11)
— the same identity space `monitor`/`config -m` profiles already use. A
newly declared role defaults to `park` policy. Every role also carries a
missing-monitor policy (`park` | `collapse` | `move_to_fallback`,
`--policy NAME POLICY`) and an optional fallback role
(`--fallback NAME ROLE`, which folds into a preceding `--policy` action
for the same role when issued as part of the same `group` command, or
stands alone as its own action otherwise).

**Groups.** A group (`shalec group -g NAME MEMBER...`, or Lua
`group(name, {role1=desktop1, role2=desktop2, ...})`) maps a group name to
a set of `role:desktop` pairs. Groups are additive over each role
monitor's existing desktop ring — they don't replace or reset it, they
just name a coordinated focus target. Activating a group
(`shalec group -a NAME`) walks its members, and for each role that is
currently live (an actual connected monitor), focuses the mapped desktop
on that monitor — auto-creating the desktop if it doesn't already exist
on that ring. Members whose role has no live monitor are silently
skipped; a group only ever affects the monitors that are actually present.

**Policies.** When a role-bound monitor disconnects, `shale_monitor_unbind_output()`
looks up its role and branches by policy:
- `park`: the `shale_monitor` struct is kept alive with `output = NULL`
  and its desktop ring intact — it stays addressable by role/identity
  selector and its desktops are untouched, just not shown anywhere, until
  the same identity reconnects (ordinary profile-driven
  reconnect handling applies). When no output is left and another one
  connects, a parked role collapses onto it as below, until its own output
  is back.
- `collapse`: the disconnecting monitor's entire desktop ring is spliced
  onto a destination monitor — the role's configured fallback role's live
  monitor if one resolves, else whatever hot-plug fallback the existing
  disconnect path would have picked. A desktop that shares a workspace
  group with a desktop of that destination is merged into it: its tiled
  windows become one subtree next to the destination desktop's windows, its
  floating windows move over, and the empty desktop stays as a hidden guest.
  The subtree root and each moved window keep the role and desktop
  name they came from. The role is marked collapsed with
  the destination's monitor id recorded, and `server_new_output()`
  automatically restores those desktops back by identity the moment the
  original monitor reconnects — no manual step required. Then every window
  that still carries a merged desktop's name returns to it, with the subtree
  layout, also after a swap, a rotation or a change to floating; windows
  moved to another desktop in the meantime stay, and so do windows that
  opened next to them. `group -m` returns them to the role's desktops on
  the given monitor and forgets these names.
- `move_to_fallback`: identical splice onto the destination monitor, but
  the role is *not* auto-restored on reconnect — the desktops stay on the
  fallback monitor until explicitly reclaimed with
  `shalec group -m ROLE MONITOR_SEL`. Use this when a disconnect should be
  treated as a durable topology change rather than a temporary blip.

`-m`/`--move ROLE MONITOR_SEL` is the explicit reclaim path for both
`collapse` (before its automatic restore fires) and `move_to_fallback`
(its only path back): it splices the role's desktops (wherever they
currently live) onto the given monitor selector and clears the role's
collapsed flag. They stay there when the role's own output returns, also
when that monitor had them already. Desktops of another output that were guests
there come along and still go home. When the target also has a desktop with the
same name, a later undock and dock of the target, or a reload with another
desktop list, puts the windows of both in one desktop. A window whose desktop
was renamed or removed goes to the desktop that the target shows.

**Query & events.** `query -R`/`--roles` and `query -G`/`--groups` dump
role and group state as JSON (`ipc_json_roles()`/`ipc_json_groups()`):
role objects report `name`, `identity`, `status`
(`"live"`/`"parked"`/`"collapsed"`/`"missing"`), `policy`
(`"park"`/`"collapse"`/`"move_to_fallback"`), `fallback_role`,
and `live_monitor_id` (a collapsed role's desktops return by their home tag,
not by a monitor id); group objects report
`name` and a `members` array of `{role, desktop, status}`. Four new event
types fire on policy transitions — `role_park`, `role_collapse`,
`role_move_to_fallback`, `role_restore` — each carrying the affected
monitor id and role name (terse form: `role_park 0x%x %s`, etc.; see §6's
event catalogue for the JSON shape).

```sh
# two roles for a hybrid laptop+dock setup,
# collapsing the external monitor's desktops onto the laptop panel when
# undocked, with two groups that focus both panels together
shalec group -r laptop DEL:U2720Q:ABC123
shalec group --policy laptop collapse --fallback laptop remote
shalec group -r remote AUO:B140HAN:0
shalec group -g 1 laptop:1 remote:1
shalec group -g 2 laptop:2
shalec group -g 3 remote:3
shalec group -a 1
```

`workspace` remains exactly what it already was — a plain alias for
`desktop` (§5) — and `group` is an entirely separate, new subject; nothing
about existing `desktop`/`workspace`/`monitor` semantics changes.

**Role-scoped config.** Lua's `config_for(role_name, key, value)` resolves
against a role name when the value isn't a live monitor/desktop selector
or a bare EDID identity (see `resolve_config_for_scope()` /
`shale_config_set_for_role_lua()` in `src/config/lua_apply.c`). There is no
`shalec config -r` equivalent yet — role-scoped config is currently
Lua-only.
