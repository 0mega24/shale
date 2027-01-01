# Removed features

This page lists the features that were removed from shale, newest first, and what to use instead. Each entry names the last
commit that had the feature, what was removed, its replacement, and what to change in a config. The reasons are in the
[decision record](roadmap.md#decision-record). Commits from before 2026-12-23 that this page references are in the branch
`archive/main-before-squash`.

For maintainers: `scripts/check-removed.sh` (part of `make quick`) fails when a name from a `Names` line is still in the tree.
Choose names that are specific to the feature. A word that other repositories use for something else goes on a `Names here`
line, which is searched only in shale. Before a pin bump, also search the repositories that use shale:

```sh
make docs-check USERS="../lattice ../dots"
```

## 2027-01-01 The zoom of one monitor

Last commit with it: 89d14c65.
Removed: the zoom of one monitor alone. `shalec monitor SEL --zoom` still works, but zooms all monitors, and no setting brings the
old behavior back.
Names here: `shale_zoom_crop`
Use instead: [the zoom of the whole desktop](monitors.md#zoom). A key binding needs no change.

## 2026-12-24 The old names

Last commit with them: b2632db7.
Removed: only names; no behavior changed. The old names no longer work. An old setting, rule option, flag, filter or layout
returns an error that gives the new name.
Both message versions increased: `version` 6 in [`shalec query`](ipc.md) and `protocol` 3 in the [event stream](stream.md).
Use instead:

| What | Before | Now |
|---|---|---|
| setting | `layout.mode` | `layout.default` |
| setting | `scroll.width` | `columns.width` |
| setting | `scroll.widths` | `columns.widths` |
| setting | `window_gap` | `outer_gap` |
| setting | `window_gap_inner` | `inner_gap` |
| setting | `normal_border_color` | `unfocused_border_color` |
| setting | `locked_border_color` | `protected_border_color` |
| setting | `presel_feedback_color` | `preselect.color` |
| setting | `presel_feedback_fill_alpha` | `preselect.fill_alpha` |
| setting | `pointer_modifier` | `pointer.modifier` |
| setting | `pointer_action1` | `pointer.left_drag` |
| setting | `pointer_action2` | `pointer.middle_drag` |
| setting | `pointer_action3` | `pointer.right_drag` |
| setting | `pointer_move_preview_color` | `drop_preview.color` |
| setting | `pointer_move_preview_fill_alpha` | `drop_preview.fill_alpha` |
| setting | `pointer_move_preview_empty_fill_alpha` | `drop_preview.empty_fill_alpha` |
| setting | `pointer_move_preview_empty_scale` | `drop_preview.empty_scale` |
| setting | `pointer_move_preview_fade_duration_ms` | `drop_preview.fade_duration_ms` |
| setting | `pointer_move_preview_duration_ms` | `drop_preview.duration_ms` |
| setting | `scratch.width_ratio` | `scratchpad.width_ratio` |
| setting | `scratch.height_ratio` | `scratchpad.height_ratio` |
| setting | `scratchpad.profile_NAME` | `scratchpad.command.NAME` |
| setting | `gestures.follow` | `gestures.follow_fingers` |
| setting | `input.tablet_output` | `input.tablet_monitor` |
| setting | `animation.workspace` | `animation.workspace_change` |
| setting | `overview.arrangement` | `overview.style` |
| setting | `overview.subspace_gap` | `overview.workspace_gap` |
| setting | `overview.subspace_label_height` | `overview.workspace_label_height` |
| setting | `overview.focus_follows_mouse` | `overview.select_on_hover` |
| setting | `overview.switch_release_key` | `overview.switcher_release_key` |
| setting | `overview.max_preview_scale` | `overview.max_card_scale` |
| setting | `preview.max_fps` | `overview.card_fps` |
| setting | `dim_inactive.default` | `dim_unfocused.strength` |
| setting | `dim_inactive.unfocused_color` | `dim_unfocused.color` |
| setting | `dim_inactive.urgent_color` | `dim_unfocused.urgent_color` |
| setting | `dim_inactive.fade_ms` | `dim_unfocused.fade_ms` |
| setting | `idle.fade_duration_ms` | `idle.fade_ms` |
| setting | `idle.power_fade_duration_ms` | `idle.power_fade_ms` |
| rule option | `layer` | `level` |
| rule option | `locked` | `protected` |
| rule option | `hidden` | `minimized` |
| rule option | `follow` | `go_to_window` |
| rule option | `focus` | `x11_popup_focus` |
| rule option | `capture` | `private = "hide"` for `false`, `private = "black"` for `"block"`, `private = false` for `true` |
| rule option | `dim_inactive` | `dim_unfocused` |
| rule option | `normal_border_color` | `unfocused_border_color` |
| rule option | `locked_border_color` | `protected_border_color` |
| `state` of a rule | `scratch` | `scratchpad` |
| layout | `tiled` | `tree` |
| layout | `scroll` | `columns` |
| `overview.style` | `rows` | `windows` |
| `overview.style` | `switch` | `switcher` |
| flag of `node -g` | `hidden` | `minimized` |
| flag of `node -g` | `locked` | `protected` |
| filter | `hidden` | `minimized` |
| filter | `locked` | `protected` |
| filter | `leaf` | `cell` |
| flag | `node --chord` | `node --pick-place` |
| flag | `node --insert-receptacle` | `node --insert-slot` |
| flag | `node --presel-dir` | `node --preselect` |
| flag | `node --presel-ratio` | `node --preselect-ratio` |
| flag | `node --layer` | `node --level` |
| flag | `subspace --add-void` | `subspace --add-spacer` |
| flag | `subspace --view` | `subspace --pan` |
| flag | `workspace --activate` | `workspace --show` |
| flag | `monitor --pos` | `monitor --position` |
| flag | `overview --mode` | `overview --style` |
| `monitor()` | `pos` | `position` |
| `on()`, `shale.get()` | `panel` | `thumbnail` |
| `on()`, `shale.get()` | `move` | `pick_place` |
| function | `profile()` | `animation()` |
| animation | `skippy` | `quick` |

These change without an error, so search your config, your desktop shell and your scripts for them:

| What | Before | Now |
|---|---|---|
| layout | `columns` from the plugin | `columns` is now the built-in layout that was `scroll`. A config that only renames its settings gets that layout |
| plugin | `columns`, with the layout `columns` | `even_columns`, with the layout `even_columns` |
| plugin | `focus`, with `shalec lua focus` | `quiet`, with `shalec lua quiet` |
| plugin | `centred_master`, including its layout | `centered_master` |
| window in `layout()` | `share_x`, `share_y` | `weight_x`, `weight_y` |
| window in the stream and in Lua | `mode`, `scratch` | `state`, `scratchpad` |
| window in the stream and in Lua | `layer` | `level` |
| `flags` of a window | `hidden`, `locked` | `minimized`, `protected` |
| `layout` of a subspace | `tiled`, `scroll` | `tree`, `columns` |
| monitor in the stream and in Lua | `connected` | `in_use`, which is also false for a monitor turned off with `enabled` and for a mirror |
| monitor in the stream and in Lua | `on` | `awake` |
| object kind in the stream | `panels`, `move` | `thumbnails`, `pick_place` |
| Overview in the stream | `mode`, `move` | `style`, `card_move_ms` |
| `session` in the stream | `chord` | `chain` |
| tree of `query -T` | `"type":"leaf"`, `client`, `rectangle` | `"type":"cell"`, `window`, `box` |
| tree of `query -T` | `"type":"container"`, `split_type` | `"type":"split"`, `split`: `horizontal` or `vertical` |
| tree of `query -T` | `layer`, and `state` with `fullscreen` or `maximized` | `level`, and `state` as in the stream, with `fullscreen` and `maximized` as separate fields |
| Nix | `programs.shale.profiles`, `pos` of a monitor | `programs.shale.animations`, `position` |

An old copy of the `columns` plugin in `~/.config/shale/plugins/` is refused, because shale now has a built-in layout with that
name. Copy `even_columns` from `contrib/plugins/` instead.
Names here: `shale_hkd_state` `shale_subspace_rule` `shale_move_chord` `shale_tiled_move` `shale_workspace_swipe` `shale_events_mark` `SHALE_LAYOUT_SCROLL` `SHALE_LAYOUT_FUNCTION` `NACT_CHORD` `NACT_INSERT_RECEPTACLE` `SACT_ADD_VOID`

## 2026-12-24 Key labels for keyboard moves

Last commit with it: 80767d12.
Removed: shale no longer draws the key letters of `node --chord` (now `node --pick-place`) on the windows and edges that a key
selects, nor the tint and bars below them. The mode itself and all its keys remain, and shale still draws the preview that a
mouse drag shows.
Use instead: a desktop shell that draws the letters, from [`pick_place`](stream.md#objects) in the event stream.
Config change: none.
Names: `draw_glyph` `edge_bar` `hint_fill` `show_targets` `show_zones`

## 2026-12-23 Small monitor IDs in the event stream

Last commit with it: b0f369d4.
Removed: monitors had the IDs 2, 3 and so on in the [event stream](stream.md#objects). They now have IDs from the core library,
like subspaces and windows: 65536, 65537 and so on. As before, an ID stays the same while shale runs, also when the monitor is
unplugged and reconnected.
Use instead: nothing changes for a client that reads the ID from the stream. A client with a hard-coded number should use the
`connector`, the `name` or the `identity`.
Names: `next_monitor_id`

## 2026-12-23 SceneFX

Last commit with it: c7dc0fae.
Removed: nothing that a config or a command names. At scale 1.25, 1.5 and 1.75, edges are now where they belong, so windows look
slightly different there.
Use instead: nothing to do. Shale draws its effects itself, on the wlroots scene
([architecture](architecture.md#our-effects-on-the-scene-of-wlroots)). A shale package no longer needs SceneFX, but it needs
libdrm to build.
Config change: none.
Names: `scenefx` `separate-wlroots.sh` `bundled_symbols`

## 2026-12-23 Secondary scratchpad commands

Last commit with it: 26e13527.
Removed: closing or taking out a hidden scratchpad window without showing it, closing all windows of one named scratchpad at
once, listing the named scratchpads in the config, and a command for `scratchpad toggle` without a name.
Use instead (`PROFILE` is now `NAME`, and `scratchpad.profile_NAME` is now `scratchpad.command.NAME`):

| Before | Now |
|---|---|
| `scratchpad promote`, `demote [PROFILE]` | `scratchpad move [NAME]`: takes the scratchpad window in front out, or else makes the window in front a scratchpad |
| `scratchpad promote PROFILE` or `last` | `scratchpad move` while it shows. While it is hidden, first `scratchpad toggle NAME` or `last`, which hides the one in front |
| `scratchpad hide_focused` | `scratchpad hide`: only one shows at a time |
| `scratchpad close` | `node -c`, or `node -k` to kill it. Previously both applied to the tile behind it |
| `scratchpad close PROFILE` | `scratchpad hide`, `scratchpad toggle NAME`, then `node -c`. Only when it has a window; otherwise `toggle` starts one |
| `scratchpad list-profiles` | the `scratchpad.command.*` lines of the config |
| `scratchpad.spawn_command` | `scratchpad.default = "term"` and `scratchpad.command.term` with the command |

Config change: a config that still has `scratchpad.spawn_command` reports an error, and the rest applies.
Names: `scratchpad promote` `scratchpad demote` `scratchpad hide_focused` `scratchpad close` `list-profiles` `scratchpad.spawn_command` `SCRATCH_PROMOTE` `SCRATCH_DEMOTE`

## 2026-12-23 The Overview action

Last commit with it: 26e13527.
Removed: running a command other than focus for the window that the user selects in the Overview.
Use instead: nothing; a selected window gets the focus. For a picker of your own, read the windows from the
[event stream](stream.md#objects) and send the command with their `id`.
Config change: a config that still has `overview.action` reports an error, and the rest applies.
Names: `overview.action` `overview --action` `shale_overview_dispatch_action`

## 2026-12-23 blur.exclude, animation.curve and the rule option animation_curve

Last commit with it: 26e13527.
Removed: one curve for all animations at once, and `exclude` and `excluded` in `query --effects`.
Use instead: for a window without blur, `rule("mpv", {blur = false})` above a `rule("*", {blur = true})`, because the first
matching rule wins. For a curve, an `animation()` with a `curve` for each kind, selected with `animation.profile` or the rule
option `animation`.
Config change: a config that still has one of them reports an error, and the rest applies.
Names: `blur.exclude` `animation.curve` `animation_curve` `shale_toplevel_blur_excluded`

## 2026-12-23 Rule-only selectors

Last commit with it: 26e13527.
Removed: nothing. The `workspace` and `monitor` options of a rule accept the command [selectors](ipc.md#4-selectors). `last` is
the previously focused one, as in a command. In a rule it used to mean the focused one, and so did `newest`: leave the option
out for that. `desk/3` now works, as the docs said.
Config change: none.
Names: `rule_subspace` `rule_monitor`

## 2026-12-23 Dropping on the middle with node -D

Last commit with it: 26e13527.
Removed: nothing. `node -D SEL` without a side is now an error.
Use instead: `node -s SEL`, which did the same. A drop with the pointer or with `--pick-place` still has the middle.
Names: `-D SEL center`

## 2026-12-23 Queries that the event stream replaces

Last commit with it: ec417896.
Removed: `shalec query` for windows, monitors, subspaces, workspaces, the stacking order and the focus history. The same state had
two formats, and one of them could not report changes.
Use instead: `shalec watch --once`, one line with the state of the [event stream](stream.md#objects), or `shalec watch` for the
changes as well. Its IDs are numbers, as `node` accepts them. For a subspace, write the ID in hex, as in `subspace -f 0x1000a`.
The field names below are today's.

| Before | Now, in the line of `shalec watch --once` |
|---|---|
| `query -M`, `query -M --json` | `monitors`. `identity` is one string, `rectangle` is `box`, `content_rectangle` is `area`, `enabled` is `awake`. A monitor that is asleep is still `in_use` |
| `mirror_of` of a monitor | `mirror_of` in `monitors` while a subspace waits for the mirror, or else `query --perf`, which also has `mirror_region`. For a mirror that no subspace waits for, `identity`, `scale`, `transform` and `vrr` are no longer available |
| `query -M -m focused` | `focus.monitor`, and its `name` in `monitors` |
| `query --subspaces` | `subspaces`, sorted by `monitor` and `order`. `monitor` is `null` for a subspace that waits |
| `query --subspaces -w focused` | `focus.subspace`, and its `name` in `subspaces` |
| `query -W` | `workspaces` by their `order`, and the `subspaces` with that `workspace` |
| `query -N`, `query --windows` | `windows`. `rectangle` is `box`, `state` keeps its name with `fullscreen` as a separate field, `focused` is `focus.window`, and `monitor` and `subspace` are IDs. Scratchpad windows are included, with the `state` `scratchpad` |
| `content_size` of a window | `query -T -n ID` |
| `query -N -n SEL` | `root.id` of `query -T -n SEL`, or `focus.window` for the focused window |
| `query -S` | `stack.windows`, front first, and the `stack` of each monitor |
| `query -H` | nothing. `focus` reports each change, and `last` is a selector as before |
| `status` of a subspace, `live`, `parked` or `unopened` | `monitor` of the subspace, `null` for the last two |

Config change: none. `--json` did nothing for the queries that remain: they already return JSON.
Names: `query -M` `query -N` `query -W` `query -S` `query -H` `query --json` `query --windows` `query --subspaces` `query --monitors` `query --nodes` `query --history` `query --stack` `query --workspaces` `content_rectangle` `ipc_json_monitors` `ipc_json_windows` `ipc_json_stack` `ipc_json_history` `ipc_json_workspaces`

## 2026-12-23 The command socket

Last commit with it: f1b4a081.
Removed: `$XDG_RUNTIME_DIR/shale-socket` and `SHALE_SOCKET`, with a length and bytes for each request and answer. A program in C
or Python could use it without JSON. Its two error kinds, 1 for the grammar and 2 for everything else, are now one, as they
already were in `shalec`.
Use instead: `shalec` as before, or the socket of the [event stream](stream.md#commands), `SHALE_STREAM`. The line
`{"type":"do","args":["node","-f","west"]}` is equivalent to `shalec node -f west`.

Changed limits: a command has at most 65535 bytes, previously 1 MiB. An answer can have any length, previously at most 1 MiB.
Config change: none. Update `shalec` together with shale: an old `shalec` finds no socket.
Names: `shale-socket` `SHALE_SOCKET` `shale_ipc_init` `shale_ipc_connection` `IPC_MAX_MESSAGE_SIZE` `ipc_put_le32` `IPC_PARSE_ERROR` `ipc_second_instance`

## 2026-12-23 Splits with only two children

Last commit with it: f572733d.
Removed: `split_ratio`, `first_child` and `second_child` in `query -T`. `node --split east 3` no longer nests pairs: the three
cells are children of one split. `node -r` no longer sets the first child's share when you name the second child.
Use instead: `children`, each with a `share`. `-r` sets the share of the node that you name: `node 12 -r 0.3` gives window 12
three tenths of its split. In a split of two, the old `-r 0.3` on the second child is now `-r 0.7`. `node 12.parent -r`
changed the most: it was the share of the first child of the split that window 12 is in, and is now the share of that split in
the split above it. For the top split it is an error, `the node is not in a split`. The old `12.parent -r 0.3` is now `-r 0.3` on the
first child.
Config change: none. The setting `split_ratio` remains: it applies to a new window, which still splits one cell in two.
Names: `first_child` `second_child`

## 2026-12-23 overview.mode and the expose mode

Last commit with it: ba706143.
Removed: nothing. The setting and the word `expose` were renamed, because the Overview now has three styles.
Use instead: `overview.style` (named `overview.arrangement` at the time), which is `workspaces`, `windows` (formerly `expose`)
or `switcher`, and `overview open --style` with the same names. The Overview's `style` in the event stream uses them too.
Config change: a config that still has `overview.mode` reports an error, and the rest applies.
Names: `overview.mode"` `--mode expose`

## 2026-12-23 The rule option above_overview

Last commit with it: ba706143.
Removed: a shell surface in the `top` or `overlay` layer that stays below the open Overview. All such surfaces are now above it,
and the pointer works on them.
Use instead: nothing. Delete the option: it is now an unknown option, and the rest of its rule still applies.
Names: `above_overview`

## 2026-12-23 overview.min_preview_short_edge

Last commit with it: ba706143.
Removed: nothing; the layout never went below this size before it had to.
Use instead: `overview.min_scale` for the workspace thumbnails.
Names: `min_preview_short_edge`

## 2026-12-23 Preselection drawn over its window

Last commit with it: f3ab039a.
Removed: `presel_feedback_mode = "overlay"`, where the window kept its size and the preselection frame was drawn over it. With
only one mode left, the setting went too. A preselection makes room at once, as with `retile`, the former default.
Use instead: nothing. The color and fill settings remain, now named `preselect.color` and `preselect.fill_alpha`.
Config change: delete `presel_feedback_mode`. A config that still has it reports an error, and the rest applies.
Names: `presel_feedback_mode` `preselect_covers`

## 2026-12-23 `wm -d`, the state dump

Last commit with it: f3ab039a.
Removed: `wm -d`, `--dump-state`: one JSON text with the tree, all settings, the rules, the key bindings and the config errors.
Nothing lists all settings at once any more, and nothing distinguishes a setting for one monitor from the global value.
Use instead:

| Before | Now |
|---|---|
| `tree` | `query -T` |
| `config` | `config KEY`, with `-m`, `-w` or `-i` for one monitor, workspace or device |
| `rules` | `rule -l` |
| `bindings` | `wm --binds`, which now includes the two repeat times |
| `monitors` | the monitors and subspaces in the [event stream](stream.md) |
| `config_errors`, `config_error_count` | `session.config` in the event stream: `errors`, `error_count` |

Config change: none.
Names: `dump-state` `shale_wm_dump_state` `WM_DUMP_STATE` `ipc/state.c`

## 2026-12-23 The four animation durations

Last commit with them: 15e29e9e.
Removed: `animation.window_open`, `animation.window_close`, `animation.move` and `animation.resize`. They gave a duration to an
animation kind that had none, so with most animations they did nothing.
Use instead: an animation of your own, selected with `animation.profile = "mine"`:

```lua
animation("mine", {open = {duration_ms = 140, tracks = {"opacity"}, opacity_from = 0}, geometry = {duration_ms = 90, tracks = {"scale"}}})
```

Config change: delete them. A config that still has one reports an error, and the rest applies.
Changed output: `query --effects` and `query -T` report only `profile` for the animation, and `enabled` in `--effects` says
whether the animation moves anything. Previously it considered only these keys.
Names: `animation.window_open` `animation.window_close` `"animation.move"` `"animation.resize"` `legacy_duration`

## 2026-12-23 The rule option center

Last commit with it: 4c506953.
Removed: nothing. A floating window without `position` is always centered, so the option changed nothing. It is now an unknown
option, and the rest of its rule still applies.
Use instead: `position = "50%,50%"`, where another rule gives the window a position.
Names: `center=on` `center = true`

## 2026-12-23 A window's second ID, and split IDs

Last commit with them: f3ab039a.
Removed: `node` of a window in the event stream, and the `id` of a split in `query -T`. A window has one ID, the same on both
sockets ([selectors](ipc.md#4-selectors)).
Use instead: the window's `id`. For a split, `.parent` of a window in it: `node 0x1c -F horizontal` is now
`node focused.parent -F horizontal`.
Names: `core_window`

## 2026-12-23 The terms desktop, group, screen and section

Last commit with them: 1577ec67.
Removed: the old names. There is now one word for each thing: monitor, workspace, subspace, node
([style guide](STYLE_GUIDE.md#words)). An old name returns the error for an unknown name. JSON answers had `version` 4 after this
change, and the stream `protocol` 2.
Use instead (names that changed again later are given as they are today):

| Before | Now |
|---|---|
| `shalec desktop`, or `shalec workspace` with `-f`, `-s`, `-l`, `--add-void` | `shalec subspace` (`--add-spacer`) |
| `shalec group -a NAME` | `shalec workspace -a NAME` |
| `node -d`, `--to-desktop` | `node -w`, `--to-workspace` |
| `query -D`, `--desktops` | `subspaces` of `shalec watch --once` |
| `query -G`, `--groups` | `workspaces` of `shalec watch --once` |
| `query -d SEL`, `config -d SEL` | `query -w SEL`, `config -w SEL` |
| `all-desktops`, `current-desktop` of `overview --filter` and `overview.filter` | `all-workspaces`, `current-workspace` |
| `overview.section_gap`, `overview.section_label_height` | `overview.workspace_gap`, `overview.workspace_label_height` |
| `desktop` in `rule()` | `workspace` |
| `sections` and `screens` of a workspace in the Nix module | `subspaces`, `monitors` |
| `desktop` of the plugin `focus` (now `quiet`) | `workspace` |
| the kinds `screen` and `section` of `on()` and `shale.get()` | `monitor`, `subspace` |
| `screens`, `sections`, `screen`, `section` in the stream | `monitors`, `subspaces`, `monitor`, `subspace` |
| `role` of a screen in the stream, always empty | nothing |
| `desktop` of a window and of the members of a group | `subspace` |
| `screens` in `query --perf` | `monitors` |
| `config.desktops`, and `desktops` of a monitor, in `wm -d` | `config.workspaces`, `subspaces` (`wm -d` itself was removed later) |

Config change: rename them, then run `shale --check-config`.
Names: `shalec desktop` `shalec group` `current-desktop` `section_label_height` `query -D` `query -G` `SHALE_EVENTS_SCREENS` `shale_desktop` `shale_section_record` `shale_screen_record` `scoped_desktop`

## 2026-12-23 `subscribe`, its events and the status line

Last commit with them: 398f0c3.
Removed: `shalec subscribe`, which sent events as text or JSON, and `report`, bspwm's status line, which `wm -g` printed once. No
event carried the whole state, so a bar had to query again after each one. The event stream sends what an object is now, not
what was done to it. So nothing reports a swap of two windows as such, the start and end of a drag, or a preselection.
Use instead: `shalec watch` or the [event stream](stream.md) socket, and [`on()`](lua.md#hooks) in the config. The fields below
use today's names.

| Before | Now |
|---|---|
| `monitor_connect`, `monitor_disconnect`, `monitor_geometry`, `monitor_primary` | a monitor: `in_use`, `box`, `area`, `scale`, `transform`, `primary` |
| `monitor_focus`, `desktop_focus`, `node_focus` | the focus: `monitor`, `subspace`, `window` |
| `desktop_layout` | a subspace: `layout` |
| `node_add`, `node_remove`, `node_transfer`, `node_swap` | a window that appears, becomes `null`, or has another `subspace`, `monitor` or `box` |
| `node_geometry`, `node_state`, `node_flag`, `node_stack` | a window: `box`, `state`, `fullscreen`, `flags`, `level` |
| `node_presel` | `query -T`: an empty cell beside the window, with its `share` |
| `config_reload_error`, `idle_state` | the session: `config`, `idle` |
| `report`, `wm -g` | the subspaces of each monitor by `order`, with `shown` and `layout`. A subspace with windows has a window with its ID |

Config change: none. A bar or a script that runs `shalec subscribe` stops working: update it first.
Names: `shalec subscribe` `ipc_event_types` `shale_ipc_emit` `shale_ipc_build_report` `EVENT_NODE_` `EVENT_CONFIG_RELOAD` `WM_GET_STATUS` `--get-status` `wm -g` `subscribe_ready` `config_reload_error` `node_transfer` `node_geometry` `monitor_geometry`

## 2026-12-23 Roles, groups and desktop lists

Decision: roadmap.md, 2026-12-23. Last commit with them: 5ce8d4f.
Removed: `role()`, `group()` and the `desktop` list of `monitor()`, and every command that created, named, moved or removed a
desktop, a role or a group. The config alone defines which workspaces exist and where. Also removed: the policy
`move_to_fallback`, settings for a role, role events, and the `ext-workspace-v1` requests to create, assign or remove a
workspace.
Use instead: `workspace()` (see [workspaces and monitors](monitors.md#workspaces-and-monitors)) and a reload.

| Before | Now |
|---|---|
| `role("desk", {identity = ID})` | `monitor(ID, {name = "desk"})`, and `desk` in `workspace()` |
| a role with `policy = "park"` | a list with only its own monitor: `{"desk"}` |
| a role with `policy = "collapse", fallback = "laptop"` | its own monitor, then the fallback: `{"desk", "laptop"}` |
| `collapse` without a fallback | `{"desk", "any"}` |
| `group("1", {desk = "1", laptop = "1"})` | `workspace("1", {"desk"}, {"laptop"})`, one list for each member |
| `monitor(ID, {desktop = {"1", "2"}})` | `workspace("1", {ID})` and `workspace("2", {ID})` |
| `config_for("ROLE", KEY, VALUE)` | `config_for("MONITOR", KEY, VALUE)`, with the monitor's `name` |
| `shalec config -r ROLE KEY VALUE` | `shalec config -m MONITOR KEY VALUE` |
| `shalec group -r`, `--policy`, `--fallback`, `-g` | the lines above and a reload |
| `shalec group -m ROLE MONITOR`, `monitor -s`, `desktop -m` | change the lists and reload. `subspace A -s B` swaps the windows of two subspaces |
| `shalec monitor -d`, `-a`, `-o`, `desktop -n`, `-r` | add, reorder, rename or delete `workspace()` lines and reload |
| `shalec desktop -R` | close the windows; an empty subspace has no layout to reset |
| `shalec query -R` | `subspaces` of `shalec watch --once`, with the monitor of each |

A setting for a desktop now applies to the workspace with that name, so all its subspaces share it.
With Nix: `workspaces` replaces `roles`, `groups` and `monitors.<id>.desktop`.

Example 1, a laptop with a dock. The laptop panel had `park`, the other monitors `collapse` with the panel as fallback, and an old
television `park`. Each group had a desktop on each monitor:

```lua
monitor("AUO:PANEL:0", {name = "laptop"}) -- and so on for each screen, with the identity from shalec watch --once
for _, name in ipairs({"1", "2", "3", "4", "5", "6", "7", "8"}) do
    workspace(name, {"laptop"}, {"primary", "laptop"}, {"secondary", "laptop"}, {"denon", "laptop"}, {"tv", "laptop"})
end
for _, name in ipairs({"9", "0"}) do
    workspace(name, {"laptop"}, {"primary", "laptop"}, {"secondary", "laptop"}, {"projector", "laptop"},
        {"denon", "laptop"}, {"tv", "laptop"})
end
workspace("11", {"crt"})
```

With the same workspaces on each external monitor, `workspace(name, {"laptop"}, each("external", "laptop"))` is enough.

Example 2, a workstation with three monitors. `primary` had `park`, the other two `collapse` with `primary` as fallback:

```lua
for _, name in ipairs({"1", "2", "3"}) do
    workspace(name, {"primary"})
end
for _, name in ipairs({"4", "5"}) do
    workspace(name, {"primary"}, {"secondary", "primary"}, {"reference", "primary"})
end
workspace("6", {"secondary", "primary"})
for _, name in ipairs({"7", "8", "9"}) do
    workspace(name, {"reference", "primary"})
end
workspace("0", {"primary"}, {"secondary", "primary"}, {"reference", "primary"})
```

Config change: see the two examples. A file that still calls `role()` or `group()` is an error, and a reload keeps the running
config.
Names: `move_to_fallback` `role_park` `role_collapse` `role_restore` `query -R` `query --roles` `EVENT_ROLE_` `shale_role_` `shale_group_`

## 2026-12-23 The newest selector for desktops and monitors

Removed: nothing. It returned the focused one, never the newest. `node` keeps it, where it selects the newest window.
Use instead: `last`, a name, or no selector for the focused one.
Config change: a command with it fails with `no such desktop` or `no such monitor`.
Names: `desktop -f newest` `desktop newest` `monitor -f newest` `monitor newest`

## 2026-12-23 The wlr-export-dmabuf protocol

Last commit with it: 20225b9.
Removed: a way for a client to receive the screen's own buffers. It existed for old recorders, and it was the only way for a
private window to appear in an image that a client already had.
Use instead: `ext-image-copy-capture-v1` or `wlr-screencopy-v1`. Both copy into a dmabuf of the client on the GPU.
Config change: none.
Names: `export_dmabuf` `export-dmabuf`

## 2026-12-23 Overview: the layout choice

Last commit with it: f762807.
Removed: the setting `overview.layout` and the `--layout` option of `overview`. Nobody chose the packed `grid`. `expose` (today
the `windows` style) always starts from the windows' positions, and packs them only when they do not fit that way.
Use instead: nothing.
Config change: delete `overview.layout`. A config that still has it reports an error, and the rest applies.
Names: `"overview.layout"` `shale_overview_layout_grid` `--layout natural` `--layout grid`

## 2026-12-23 In-place restarts, and -a for windows and desktops

Last commit with them: f762807.
Removed: `wm -r` dropped all settings, rules and key bindings, including those of `init.lua`, and `wm -R` ended every client and
restarted shale in the same process. `node -a` raised a window and drew it as focused without giving it the focus, and only it
sent the event `node_activate`. `desktop -a` was the same as `desktop -f`.
Use instead: `SIGUSR1` for a reload, `rule -r all` for the rules, `wm -q` and a new login for a new process, `node -f`, and
`subspace -f` (then `desktop -f`). `group -a` remained, and is now `workspace -a`.
Config change: a key binding with one of them returns an error. Change it as above.
Names: `wm -r` `wm -R` `wm --restart` `--restart-hard` `WM_RESTART` `restart_argv` `shale_lua_forget` `shale_config_reset` `shale_bindings_remove_all` `node -a` `desktop -a` `NACT_ACTIVATE` `DACT_ACTIVATE` `node_activate` `NODE_ACTIVATE`

## 2026-12-23 The phase 4 scripts

Last commit with them: f762807.
Removed: `phase4_bspc_path.sh` created a `bspc` that calls `shalec`, for the key bindings of an old bspwm config, and
`phase4_tty_daily_drive_release.sh` ran a long session with a release build on a text console (TTY). No test ran them.
Use instead: `make run-release ARGS="--timeout SECONDS"` for a session that ends by itself.
Config change: none.
Names: `phase4_`

## 2026-12-23 Overview: letter keys and Space in the expose mode

Last commit with them: 357e153.
Removed: in `expose` (today the `windows` style), `h/j/k/l` moved the selection and Space selected the window. They now go to
the search, as every character does. The `switcher` style keeps them.
Use instead: `ctrl+h/j/k/l` or the arrows, and Enter.
Config change: none.
Names: `Enter, Space or a click takes it`

## 2026-12-23 Permanent moves and merges for an unplugged monitor

Decision: roadmap.md, 2026-12-23. Last commit with them: 4d8bc83.
Removed: the policy `move_to_fallback` left a role's desktops on the fallback monitor after their own monitor was reconnected.
From then on it behaved like `collapse`, and a collapse no longer put windows into the other desktop's tree: the two desktops
were side by side. The event `role_move_to_fallback` is no longer sent. Roles and their policies were removed later, on the same
day.
Use instead: a list with the own monitor first and the fallback second, as in `workspace("1", {"desk", "laptop"})`.
Config change: none at the time; today see Roles, groups and desktop lists.
Names: `EVENT_ROLE_MOVE_TO_FALLBACK` `"role_move_to_fallback` `shale_monitor_hand_over` `shale_monitor_restore_home` `adopt_placeholders`

## 2026-12-23 Overview: the workspace carousel and the Activities view

Decision: roadmap.md, 2026-12-23. Last commit with them: 114063f.
Removed: the experimental `overview.mode` values `workspaces` and `activities`: a row of miniature workspaces, where a click or
a key went to a workspace, also to an empty one.
Use instead: `overview.style` (then `overview.arrangement`), whose `workspaces` style came later and is a different view with
the old name.
Config change: a config or a command with one of the two modes returned an error that named `expose` and `switch` (today
`windows` and `switcher`). Delete the four settings below: a config that still has one reports an error, and the rest applies.
Names: `overview.workspace_strip_height` `overview.workspace_background_color` `overview.activities_strip_height` `--mode activities` `workspace carousel` `Activities view` `shale_overview_workspace`

## 2026-12-23 EasyMotion, cairo and pango

Decision: roadmap.md, 2026-12-08, point 1. Last commit with it: e2c9c55.
Removed: the window labels drawn by shale, their style settings and the default key binding `super+space`. Shale no longer uses
cairo, pango, fontconfig, freetype and gobject.
Use instead: `latticectl labels [ACTION]`, with the same action. Another desktop shell can draw labels from each monitor's
`stack` in the event stream.
Config change: `shalec easymotion X` becomes `latticectl labels X`. Delete the `easymotion.*` settings: a config that still has
one reports an error, and the rest applies.
Names: `easymotion` `EasyMotion` `EASYMOTION`
Names here: `pango` `Pango` `cairo` `fontconfig` `freetype`

## 2026-12-22 Settings and options that had no effect

Last commit with them: 74e0af8.
Removed: nothing. `animation.workspace` (a setting with this name and a real effect exists since 2026-12-24),
`corner.sdf.enabled`, `corner.mask_color` and `bsp.overflow_policy` changed no pixel and no layout, `query --names` changed no
output, and no code acted on the `private` window flag. The `.scratch` filter of a node selector was always false, because a
scratchpad window is not in the tree.
Config change: delete the four settings, the `private` key of `rule()` and every key binding with `node -g private`. A config
that still has one reports an error, and the rest applies. Remove `.!scratch` from node selectors: a key binding that has it
fails.
Changed output: `query --effects` has no `corner.visual`; it and `query -T` have no `workspace` duration; and `query --roles`
has no `collapsed_onto_monitor_id`, which was always empty. `query --effects` has no `scenefx_version`: it was a fixed text, not
the version in use.
Names: `corner.sdf` `corner.mask_color` `overflow_policy` `-g private` `NODE_FLAG_PRIVATE` `collapsed_onto_monitor_id` `corner_mask` `shale_corner_update` `FILT_SCRATCH` `!scratch"` `scenefx_version`

## 2026-12-22 Settings for xdg-desktop-portal-wlr

Decision: roadmap.md, 2026-12-22, point 11. Last commit with it: 784a003.
Removed: nothing. The portal reads only `/etc/xdg` and the user config, and the file held only defaults.
Use instead: `~/.config/xdg-desktop-portal-wlr/config`.
Config change: the desktop name is `shale` alone. Remove your own D-Bus import and portal start from `autostart()`.
Names: `contrib/xdg-desktop-portal-wlr` `shale:wlroots` `wlroots:shale` `SHALE_SESSION=1`

## 2026-12-08 wm --load-state

Decision: roadmap.md, 2026-12-08. Last commit with it: 053a444.
Removed: restoring the config, rules, key bindings and desktop rings from a state dump.
Use instead: `init.lua`. The state dump itself was removed later, on 2026-12-23.
Names: `load-state` `load_state`

## 2026-11-18 The ./dev script

Decision: roadmap.md, 2026-11-18. Last commit with it: de62880.
Use instead: `make help`.
Names: `./dev `

## 2026-11-12 Desktop files in contrib/

Last commit with them: b195bb1.
Removed: the Quickshell desktop, the user config, the flameshot wrapper and the shell config example.
Use instead: a desktop shell from its own repository, and `contrib/reference-config.lua`.
Names: `contrib/quickshell` `contrib/user-config` `shale-flameshot` `shalerc`

## 2026-11-04 Patched SceneFX

Last commit with it: 7a66630.
Use instead: shale's own renderer, since 2026-12-23. Before that, upstream SceneFX.
Names: `packagefiles/scenefx` `SceneFX patch` `patched SceneFX`

## 2026-07-29 shale-hkd and sxhkdrc

Last commit with it: 447d772.
Use instead: `bind()` in `init.lua`, or `shalec wm --bind`.
Names: `shale-hkd` `sxhkdrc`

## 2026-07-27 external_rules_command

Use instead: `rule()` in `init.lua`.
Names: `external_rules_command`
