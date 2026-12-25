# Removed features

Commits named here from before 2026-12-23 are in the branch `archive/main-before-squash`.

One entry for each feature that left, newest first. The reason is in the
[decision record](roadmap.md#decision-record). `scripts/check-removed.sh` (in `make quick`) fails
when a name from a `Names` line is still in the tree. Use names that are specific to the feature. A word that
other repos use for something else goes on a `Names here` line: only shale is searched for it.
Before a pin bump, search the repos that use shale too:

```sh
make docs-check USERS="../lattice ../dots"
```

## 2026-12-24 The old names

Last commit with them: b2632db7.
Lost: nothing but names. No old name works. A setting, a rule option, a flag, a filter and a layout give an error with the new name.
The two numbers of the messages are higher: `version` 6 in [`shalec query`](ipc.md) and `protocol` 3 in the
[event stream](stream.md).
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

These change without an error, so look for them in your config, your shell and your scripts:

| What | Before | Now |
|---|---|---|
| layout | `columns` of the plugin | `columns` is the layout that was `scroll`. Who changes only the names of the settings gets that one |
| plugin | `columns`, with the layout `columns` | `even_columns`, with the layout `even_columns` |
| plugin | `focus`, with `shalec lua focus` | `quiet`, with `shalec lua quiet` |
| plugin | `centred_master`, also the layout | `centered_master` |
| animation | `skippy` | `quick`. A name that no `animation()` has is the default animation |
| window in `layout()` | `share_x`, `share_y` | `weight_x`, `weight_y` |
| window in the stream and in Lua | `mode`, `scratch` | `state`, `scratchpad` |
| window in the stream and in Lua | `layer` | `level` |
| `flags` of a window | `hidden`, `locked` | `minimized`, `protected` |
| `layout` of a subspace | `tiled`, `scroll` | `tree`, `columns` |
| monitor in the stream and in Lua | `connected` | `in_use`: false too for a monitor that is off by `enabled`, or a mirror |
| monitor in the stream and in Lua | `on` | `awake` |
| kind in the stream | `panels`, `move` | `thumbnails`, `pick_place` |
| Overview in the stream | `mode`, `move` | `style`, `card_move_ms` |
| `session` in the stream | `chord` | `chain` |
| tree of `query -T` | `"type":"leaf"`, `client`, `rectangle` | `"type":"cell"`, `window`, `box` |
| tree of `query -T` | `"type":"container"`, `split_type` | `"type":"split"`, `split`: `horizontal` or `vertical` |
| tree of `query -T` | `layer`, and `state` with `fullscreen` or `maximized` | `level`, and `state` as in the stream, with `fullscreen` and `maximized` as fields of their own |
| Nix | `programs.shale.profiles`, `pos` of a monitor | `programs.shale.animations`, `position` |

An old copy of the plugin `columns` in `~/.config/shale/plugins/` is refused, because shale has a layout with this name now.
Copy `even_columns` from `contrib/plugins/`.
Names here: `shale_hkd_state` `shale_subspace_rule` `shale_move_chord` `shale_tiled_move` `shale_workspace_swipe` `shale_events_mark` `SHALE_LAYOUT_SCROLL` `SHALE_LAYOUT_FUNCTION` `NACT_CHORD` `NACT_INSERT_RECEPTACLE` `SACT_ADD_VOID`

## 2026-12-24 The letters of a move with the keys

Last commit with it: 80767d12.
Lost: shale drew the letters of `node --chord` on the windows and edges that a key takes, and a tint and bars below them. It
still has the mode with all its keys, and draws the preview that a drag with the mouse has.
Use instead: a shell that draws them, from [`move`](stream.md#objects) in the event stream.
Config change: none.
Names: `draw_glyph` `edge_bar` `hint_fill` `show_targets` `show_zones`

## 2026-12-23 The small numbers of the monitors

Last commit with it: b0f369d4.
Lost: a monitor had the id 2, 3 and so on in the [event stream](stream.md#objects). It has the id of core now, as a
subspace and a window: 65536, 65537 and so on. As before it stays while shale runs, also when the monitor goes and comes back.
Use instead: nothing changes for a client that takes the id from the stream. One that has a number in its code takes the
`connector`, the `name` or the `identity`.
Names: `next_monitor_id`

## 2026-12-23 SceneFX

Last commit with it: c7dc0fae.
Lost: nothing that a config or a command names. At scale 1.25, 1.5 and 1.75 the edges are where they belong, so windows look a
little different there.
Use instead: nothing to do. Shale draws its effects itself, on the scene of wlroots
([architecture](architecture.md#our-effects-on-the-scene-of-wlroots)). A package of shale needs no SceneFX, and libdrm to build.
Config change: none.
Names: `scenefx` `separate-wlroots.sh` `bundled_symbols`

## 2026-12-23 Second ways to use the scratchpad

Last commit with it: 26e13527.
Lost: to close, or to take out, a hidden scratchpad window without showing it. To close all windows of a profile at once. A
list of the profiles in the config. A command for the key `scratchpad toggle` without a profile.
Use instead:

| Before | Now |
|---|---|
| `scratchpad promote`, `demote [PROFILE]` | `scratchpad move [PROFILE]`: out when a scratchpad window is in front, else in |
| `scratchpad promote PROFILE` or `last` | `scratchpad move` when it shows. When it is hidden, `scratchpad toggle PROFILE` or `last` first: that hides one in front |
| `scratchpad hide_focused` | `scratchpad hide`: only one shows at a time |
| `scratchpad close` | `node -c`, or `node -k` to kill it. Before, both meant the tile behind it |
| `scratchpad close PROFILE` | `scratchpad hide`, `scratchpad toggle PROFILE`, then `node -c`. Only when it has a window, else `toggle` starts one |
| `scratchpad list-profiles` | the `scratchpad.profile_*` lines of the config |
| `scratchpad.spawn_command` | `scratchpad.default = "term"` and `scratchpad.profile_term` with the command |

Config change: a config that still has `scratchpad.spawn_command` gets a reported error, and the rest applies.
Names: `scratchpad promote` `scratchpad demote` `scratchpad hide_focused` `scratchpad close` `list-profiles` `scratchpad.spawn_command` `SCRATCH_PROMOTE` `SCRATCH_DEMOTE`

## 2026-12-23 The action of the Overview

Last commit with it: 26e13527.
Lost: another command than the focus for the window that the user takes in the Overview.
Use instead: nothing, a chosen window gets the focus. For a picker of your own, take the windows of the
[event stream](stream.md#objects) and send the command with the `id`.
Config change: a config that still has `overview.action` gets a reported error, and the rest applies.
Names: `overview.action` `overview --action` `shale_overview_dispatch_action`

## 2026-12-23 blur.exclude, animation.curve and the rule option animation_curve

Last commit with it: 26e13527.
Lost: one curve for all animations at once, and `exclude` and `excluded` in `query --effects`.
Use instead: for a window without blur `rule("mpv", {blur = false})`, above a `rule("*", {blur = true})`, because the first rule
that matches wins. For a curve a `profile()` with a `curve` for each kind, and `animation.profile` or the rule option
`animation` with its name.
Config change: a config that still has one of them gets a reported error, and the rest applies.
Names: `blur.exclude` `animation.curve` `animation_curve` `shale_toplevel_blur_excluded`

## 2026-12-23 The selectors that only rules had

Last commit with it: 26e13527.
Lost: nothing. `workspace` and `monitor` of a rule take the [selectors](ipc.md#4-selectors) of the commands. `last` is the one that
had the focus before, as in a command. In a rule it meant the focused one, and so did `newest`: leave the option out for that.
`desk/3` works now, as the docs said.
Config change: none.
Names: `rule_subspace` `rule_monitor`

## 2026-12-23 The drop on the middle in node -D

Last commit with it: 26e13527.
Lost: nothing. `node -D SEL` without a side is an error now.
Use instead: `node -s SEL`, which did the same. The drop with the pointer or with `--chord` still has the middle.
Names: `-D SEL center`

## 2026-12-23 The queries that the event stream has

Last commit with it: ec417896.
Lost: `shalec query` for windows, monitors, subspaces, workspaces, the stacking order and the focus history. The same state
had two formats, and one of them could not tell a change.
Use instead: `shalec watch --once`, one line with the state of the [event stream](stream.md#objects), or `shalec watch` for
the changes too. Its ids are numbers, as `node` takes them. For a subspace write the id in hex, as `subspace -f 0x1000a`.

| Before | Now, in the line of `shalec watch --once` |
|---|---|
| `query -M`, `query -M --json` | `monitors`. `identity` is one text, `rectangle` is `box`, `content_rectangle` is `area`, `enabled` is `on`. A monitor that sleeps is still `connected` |
| `mirror_of` of a monitor | `monitors` with `mirror_of` while a subspace waits for it, else `query --perf`, which has `mirror_region` too. Lost for a mirror that no subspace waits for: `identity`, `scale`, `transform` and `vrr` |
| `query -M -m focused` | `focus.monitor`, and its `name` in `monitors` |
| `query --subspaces` | `subspaces`, sorted by `monitor` and `order`. `monitor` is `null` for one that waits |
| `query --subspaces -w focused` | `focus.subspace`, and its `name` in `subspaces` |
| `query -W` | `workspaces` by their `order`, and the `subspaces` with that `workspace` |
| `query -N`, `query --windows` | `windows`. `rectangle` is `box`, `state` is `mode` with `fullscreen`, `focused` is `focus.window`, and `monitor` and `subspace` are ids. The windows in the scratchpad are there too, with the `mode` `scratch` |
| `content_size` of a window | `query -T -n ID` |
| `query -N -n SEL` | `root.id` of `query -T -n SEL`, or `focus.window` for the focused one |
| `query -S` | `stack.windows`, the front one first, and `stack` of each monitor |
| `query -H` | none. `focus` says each change, and `last` is a selector as before |
| `status` of a subspace, `live`, `parked` or `unopened` | `monitor` of the subspace, `null` for the last two |

Config change: none. `--json` did nothing for the queries that stay: they are JSON.
Names: `query -M` `query -N` `query -W` `query -S` `query -H` `query --json` `query --windows` `query --subspaces` `query --monitors` `query --nodes` `query --history` `query --stack` `query --workspaces` `content_rectangle` `ipc_json_monitors` `ipc_json_windows` `ipc_json_stack` `ipc_json_history` `ipc_json_workspaces`

## 2026-12-23 The command socket

Last commit with it: f1b4a081.
Lost: `$XDG_RUNTIME_DIR/shale-socket` and `SHALE_SOCKET`, with a length and bytes for each request and answer. One program
in C or Python could use it without JSON. The two kinds of error, 1 for the grammar and 2 for the rest, are one now, as they
were in `shalec`.
Use instead: `shalec` as before, or the socket of the [event stream](stream.md#commands), `SHALE_STREAM`. The line
`{"type":"do","args":["node","-f","west"]}` is `shalec node -f west`.

Changed limits: a command has at most 65535 bytes, before 1 MiB. An answer has any length, before at most 1 MiB.
Config change: none. Update `shalec` together with shale: an old one finds no socket.
Names: `shale-socket` `SHALE_SOCKET` `shale_ipc_init` `shale_ipc_connection` `IPC_MAX_MESSAGE_SIZE` `ipc_put_le32` `IPC_PARSE_ERROR` `ipc_second_instance`

## 2026-12-23 A split of two only

Last commit with it: f572733d.
Lost: `split_ratio`, `first_child` and `second_child` in `query -T`. `node --split east 3` no longer puts pairs into each
other: the three cells are children of one split. `node -r` no longer sets the share of the first child when you name the
second one.
Use instead: `children` with a `share` each. `-r` is the share of the node that you name: `node 12 -r 0.3` gives window 12
three tenths of its split. In a split of two, the old `-r 0.3` on
the second child is `-r 0.7` now. `node 12.parent -r` changed most: it was the share of the first child of the split that
window 12 is in, and is now the share of that split in the one above it. For the split at the top it is an error, `node is in
no split`. The old `12.parent -r 0.3` is `-r 0.3` on the first child.
Config change: none. The setting `split_ratio` stays: it is for a new window, which still splits one cell in two.
Names: `first_child` `second_child`

## 2026-12-23 overview.mode, and the mode expose

Last commit with it: ba706143.
Lost: nothing. The setting and the word `expose` have new names, because there are three forms of the Overview now.
Use instead: `overview.arrangement`, which is `workspaces`, `rows` (this was `expose`) or `switch`, and
`overview open --mode` with the same names. The `mode` of the Overview in the event stream has them too.
Config change: a config that still has `overview.mode` gets a reported error, and the rest applies.
Names: `overview.mode"` `--mode expose`

## 2026-12-23 The rule option above_overview

Last commit with it: ba706143.
Lost: a shell surface in the layer `top` or `overlay` that is below the open Overview. All of them are above it now, and
the pointer works on them.
Use instead: nothing. Delete the option: it is an unknown option now, and the rest of its rule still counts.
Names: `above_overview`

## 2026-12-23 overview.min_preview_short_edge

Last commit with it: ba706143.
Lost: nothing: the layout never came below it before it had to.
Use instead: `overview.min_scale` for the small workspaces.
Names: `min_preview_short_edge`

## 2026-12-23 The preselection that lies on its window

Last commit with it: f3ab039a.
Lost: `presel_feedback_mode = "overlay"`: the window kept its size, and the frame of the preselection lay on it. With one
mode left the setting went too. A preselection makes room at once, as with `retile`, the default.
Use instead: nothing. `presel_feedback_color` and `presel_feedback_fill_alpha` stay.
Config change: delete `presel_feedback_mode`. A config that still has it gets a reported error, and the rest applies.
Names: `presel_feedback_mode` `preselect_covers`

## 2026-12-23 `wm -d`, the dump of the state

Last commit with it: f3ab039a.
Lost: `wm -d`, `--dump-state`: one JSON text with the tree, all settings, the rules, the binds and the errors of the config.
Nothing lists all settings at once any more, and nothing tells a setting of one monitor from the value for all.
Use instead:

| Before | Now |
|---|---|
| `tree` | `query -T` |
| `config` | `config KEY`, and with `-m`, `-w` or `-i` for one monitor, workspace or device |
| `rules` | `rule -l` |
| `bindings` | `wm --binds`, which has the two repeat times now |
| `monitors` | the monitors and subspaces of the [stream](stream.md) |
| `config_errors`, `config_error_count` | `session.config` of the stream: `errors`, `error_count` |

Config change: none.
Names: `dump-state` `shale_wm_dump_state` `WM_DUMP_STATE` `ipc/state.c`

## 2026-12-23 The four animation durations

Last commit with them: 15e29e9e.
Lost: `animation.window_open`, `animation.window_close`, `animation.move` and `animation.resize`. They gave a duration
to a kind of the profile that had none, so with most profiles they did nothing.
Use instead: a profile of your own, and `animation.profile = "mine"`:

```lua
profile("mine", {open = {duration_ms = 140, tracks = {"opacity"}, opacity_from = 0}, geometry = {duration_ms = 90, tracks = {"scale"}}})
```

Config change: delete them: a config that still has one gets a reported error, and the rest applies.
Changed output: `query --effects` and `query -T` have only `profile` for the animation, and `enabled` of `--effects`
tells if the profile animates. Before it knew only these keys.
Names: `animation.window_open` `animation.window_close` `"animation.move"` `"animation.resize"` `legacy_duration`

## 2026-12-23 The rule option center

Last commit with it: 4c506953.
Lost: nothing. A floating window without `position` is always in the middle, so the option changed nothing. Now it is an
unknown option, and the rest of its rule still counts.
Use instead: `position = "50%,50%"`, where another rule gives the window a position.
Names: `center=on` `center = true`

## 2026-12-23 A second id for a window, and the id of a split

Last commit with them: f3ab039a.
Lost: `node` of a window in the event stream, and `id` of a split in `query -T`. A window has one id, the same on both
sockets ([selectors](ipc.md#4-selectors)).
Use instead: `id` of the window. For a split `.parent` of a window in it: `node 0x1c -F horizontal` is now
`node focused.parent -F horizontal`.
Names: `core_window`

## 2026-12-23 The words desktop, group, screen and section

Last commit with them: 1577ec67.
Lost: the old names. There is one word for each thing now: monitor, workspace, subspace, node
([style guide](STYLE_GUIDE.md#words)). An old name gives the error for something unknown. The answers in JSON have
`version` 4, and the stream has `protocol` 2.
Use instead:

| Before | Now |
|---|---|
| `shalec desktop`, or `shalec workspace` with `-f`, `-s`, `-l`, `--add-void` | `shalec subspace` |
| `shalec group -a NAME` | `shalec workspace -a NAME` |
| `node -d`, `--to-desktop` | `node -w`, `--to-workspace` |
| `query -D`, `--desktops` | `subspaces` of `shalec watch --once` |
| `query -G`, `--groups` | `workspaces` of `shalec watch --once` |
| `query -d SEL`, `config -d SEL` | `query -w SEL`, `config -w SEL` |
| `all-desktops`, `current-desktop` of `overview --filter` and `overview.filter` | `all-workspaces`, `current-workspace` |
| `overview.section_gap`, `overview.section_label_height` | `overview.subspace_gap`, `overview.subspace_label_height` |
| `desktop` in `rule()` | `workspace` |
| `sections` and `screens` of a workspace in the Nix module | `subspaces`, `monitors` |
| `desktop` of the plugin `focus` | `workspace` |
| the kinds `screen` and `section` of `on()` and `shale.get()` | `monitor`, `subspace` |
| `screens`, `sections`, `screen`, `section` in the stream | `monitors`, `subspaces`, `monitor`, `subspace` |
| `role` of a screen in the stream, always empty | nothing |
| `desktop` of a window and of the members of a group | `subspace` |
| `screens` in `query --perf` | `monitors` |
| `config.desktops`, and `desktops` of a monitor, in `wm -d` | `config.workspaces`, `subspaces` |

Config change: rename them, then `shale --check-config`.
Names: `shalec desktop` `shalec group` `current-desktop` `section_label_height` `query -D` `query -G` `SHALE_EVENTS_SCREENS` `shale_desktop` `shale_section_record` `shale_screen_record` `scoped_desktop`

## 2026-12-23 `subscribe`, its events and the status line

Last commit with them: 398f0c3.
Lost: `shalec subscribe` sent events, as text or as JSON, and `report`, the status line of bspwm, which
`wm -g` printed once. No event told the whole state, so a bar asked again after each one. The stream sends what an
object is now, not what was done to it. So nothing tells of a swap of two windows as such, of the start and the end of
a drag, or of a preselection.
Use instead: `shalec watch`, or the socket of the [event stream](stream.md), and [`on()`](lua.md#hooks)
in the config.

| Before | Now |
|---|---|
| `monitor_connect`, `monitor_disconnect`, `monitor_geometry`, `monitor_primary` | a monitor: `connected`, `box`, `area`, `scale`, `transform`, `primary` |
| `monitor_focus`, `desktop_focus`, `node_focus` | the focus: `monitor`, `subspace`, `window` |
| `desktop_layout` | a subspace: `layout` |
| `node_add`, `node_remove`, `node_transfer`, `node_swap` | a window that comes, is `null`, or has another `subspace`, `monitor` or `box` |
| `node_geometry`, `node_state`, `node_flag`, `node_stack` | a window: `box`, `mode`, `fullscreen`, `flags`, `layer` |
| `node_presel` | `query -T`: an empty leaf beside the window, with its `share` |
| `config_reload_error`, `idle_state` | the session: `config`, `idle` |
| `report`, `wm -g` | the subspaces of each monitor by `order`, with `shown` and `layout`. One with windows has a window with its id |

Config change: none. A bar or a script that runs `shalec subscribe` stops working: change it first.
Names: `shalec subscribe` `ipc_event_types` `shale_ipc_emit` `shale_ipc_build_report` `EVENT_NODE_` `EVENT_CONFIG_RELOAD` `WM_GET_STATUS` `--get-status` `wm -g` `subscribe_ready` `config_reload_error` `node_transfer` `node_geometry` `monitor_geometry`

## 2026-12-23 Roles, groups and desktop lists

Decision: roadmap.md, 2026-12-23. Last commit with them: 5ce8d4f.
Lost: `role()`, `group()` and the `desktop` list of `monitor()`, and each command that made, named, moved or
removed a desktop, a role or a group. The config alone says which workspaces there are and where. Also gone: the
policy `move_to_fallback`, settings for a role, the events of a role, and the requests of `ext-workspace-v1` to
create, assign or remove a workspace.
Use instead: `workspace()`, see [workspaces and monitors](monitors.md#workspaces-and-monitors), and a
reload.

| Before | Now |
|---|---|
| `role("desk", {identity = ID})` | `monitor(ID, {name = "desk"})`, and `desk` in `workspace()` |
| a role with `policy = "park"` | a list with only its own screen: `{"desk"}` |
| a role with `policy = "collapse", fallback = "laptop"` | its own screen, then the fallback: `{"desk", "laptop"}` |
| `collapse` without a fallback | `{"desk", "any"}` |
| `group("1", {desk = "1", laptop = "1"})` | `workspace("1", {"desk"}, {"laptop"})`, one list for each member |
| `monitor(ID, {desktop = {"1", "2"}})` | `workspace("1", {ID})` and `workspace("2", {ID})` |
| `config_for("ROLE", KEY, VALUE)` | the same with the name of the monitor |
| `shalec config -r ROLE KEY VALUE` | `shalec config -m MONITOR KEY VALUE` |
| `shalec group -r`, `--policy`, `--fallback`, `-g` | the lines above and a reload |
| `shalec group -m ROLE MONITOR`, `monitor -s`, `desktop -m` | change the lists and reload. `subspace A -s B` swaps the windows of two |
| `shalec monitor -d`, `-a`, `-o`, `desktop -n`, `-r` | add, order, name or delete `workspace()` lines and reload |
| `shalec desktop -R` | close the windows; an empty desktop has no layout to reset |
| `shalec query -R` | `subspaces` of `shalec watch --once`, with the monitor of each |

A setting of a desktop is now for the workspace with that name, so all its sections share it.
With Nix: `workspaces` in place of `roles`, `groups` and `monitors.<id>.desktop`.

Example 1, a laptop with a dock. The panel had `park`, the other screens `collapse` with the panel as fallback, and an
old television `park`. Each group had a desktop on each screen:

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

With the same workspaces on each external screen, `workspace(name, {"laptop"}, each("external", "laptop"))` is enough.

Example 2, a workstation with three screens. `primary` had `park`, the other two `collapse` with `primary` as fallback:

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

Config change: the two examples. A file that still calls `role()` or `group()` is an error, and a reload keeps the live config.
Names: `move_to_fallback` `role_park` `role_collapse` `role_restore` `query -R` `query --roles` `EVENT_ROLE_` `shale_role_` `shale_group_`

## 2026-12-23 The selector `newest` of a desktop and of a monitor

Lost: nothing. It gave the focused one, never the newest. `node` keeps it, where it gives the newest window.
Use instead: `last`, a name, or no selector for the focused one.
Config change: a command with it fails with `no such desktop` or `no such monitor`.
Names: `desktop -f newest` `desktop newest` `monitor -f newest` `monitor newest`

## 2026-12-23 The protocol wlr-export-dmabuf

Last commit with it: 20225b9.
Lost: a client could get the memory of the screen itself. It was for old recorders, and it was the only way that a
private window could come into a picture that a client already had.
Use instead: `ext-image-copy-capture-v1` or `wlr-screencopy-v1`. Both copy into a dmabuf of the client on the GPU.
Config change: none.
Names: `export_dmabuf` `export-dmabuf`

## 2026-12-23 Overview: the choice of the layout

Last commit with it: f762807.
Lost: the setting `overview.layout` and the option `--layout` of `overview`. The packed `grid` had no users as a
choice. `expose` always starts from the places of the windows, and packs them only when they do not fit so.
Use instead: nothing.
Config change: delete `overview.layout`: a config that still has it gets a reported error, and the rest applies.
Names: `"overview.layout"` `shale_overview_layout_grid` `--layout natural` `--layout grid`

## 2026-12-23 The restarts in place, and `-a` of a window and a desktop

Last commit with them: f762807.
Lost: `wm -r` dropped all settings, rules and binds, those of `init.lua` too, and `wm -R` ended each client and
started shale again in the same process. `node -a` raised a window and drew it as the focused one, without the
focus, and only it sent the event `node_activate`. `desktop -a` was the same as `desktop -f`.
Use instead: `SIGUSR1` for a reload, `rule -r all` for the rules, `wm -q` and a new login for a new process,
`node -f` and `desktop -f`. `group -a` stays.
Config change: a bind with one of them gets an error. Change it as above.
Names: `wm -r` `wm -R` `wm --restart` `--restart-hard` `WM_RESTART` `restart_argv` `shale_lua_forget` `shale_config_reset` `shale_bindings_remove_all` `node -a` `desktop -a` `NACT_ACTIVATE` `DACT_ACTIVATE` `node_activate` `NODE_ACTIVATE`

## 2026-12-23 The scripts of phase 4

Last commit with them: f762807.
Lost: `phase4_bspc_path.sh` made a `bspc` that calls `shalec`, for binds of an old bspwm config, and
`phase4_tty_daily_drive_release.sh` ran a long session on a TTY with a release build. No test ran them.
Use instead: `make run-release ARGS="--timeout SECONDS"` for a session that ends by itself.
Config change: none.
Names: `phase4_`

## 2026-12-23 Overview: letters and Space as keys of the mode `expose`

Last commit with them: 357e153.
Lost: in `expose`, `h/j/k/l` moved the choice and Space took it. They go to the search now, as each character does.
The mode `switch` keeps them.
Use instead: `ctrl+h/j/k/l` or the arrows, and Enter.
Config change: none.
Names: `Enter, Space or a click takes it`

## 2026-12-23 The permanent move and the merge of an unplugged monitor

Decision: roadmap.md, 2026-12-23. Last commit with them: 4d8bc83.
Lost: the policy `move_to_fallback` left the desktops of a role on the fallback monitor when its own came back.
It is now the same as `collapse`. A collapse no longer puts windows into the tree of the other desktop: the two
desktops are side by side. The event `role_move_to_fallback` is not sent any more.
Use instead: a change of the lists in `workspace()`.
Config change: none.
Names: `EVENT_ROLE_MOVE_TO_FALLBACK` `"role_move_to_fallback` `shale_monitor_hand_over` `shale_monitor_restore_home` `adopt_placeholders`

## 2026-12-23 Overview: the workspace carousel and the Activities view

Decision: roadmap.md, 2026-12-23. Last commit with them: 114063f.
Lost: `overview.mode` `workspaces` and `activities`, both experimental: the row of miniature workspaces, and a
click or a key in it that goes to a workspace, also to an empty one.
Use instead: `overview.arrangement`, whose `workspaces` came later and is another view with the old name.
Config change: a config or a command with one of the two modes gets an error that names `expose` and `switch`.
Delete the four settings below: a config that still has one gets a reported error, and the rest applies.
Names: `overview.workspace_strip_height` `overview.workspace_background_color` `overview.activities_strip_height` `--mode activities` `workspace carousel` `Activities view` `shale_overview_workspace`

## 2026-12-23 EasyMotion, cairo and pango

Decision: roadmap.md, 2026-12-08, point 1. Last commit with it: e2c9c55.
Lost: the window labels inside shale, their style settings and the default bind `super+space`. shale no longer uses cairo, pango,
fontconfig, freetype and gobject.
Use instead: `latticectl labels [ACTION]`, with the same action. Another shell can do it with `stack` of a
screen in the event stream.
Config change: `shalec easymotion X` becomes `latticectl labels X`. Delete the `easymotion.*` settings: a
config that still has one gets a reported error, and the rest applies.
Names: `easymotion` `EasyMotion` `EASYMOTION`
Names here: `pango` `Pango` `cairo` `fontconfig` `freetype`

## 2026-12-22 Settings and options without an effect

Last commit with them: 74e0af8.
Lost: nothing. `animation.workspace` (since 2026-12-24 there is a setting of this name with an effect), `corner.sdf.enabled`, `corner.mask_color` and
`bsp.overflow_policy` changed no pixel and no layout, `query --names` changed no output, and no code
acted on the `private` window flag. The `.scratch` filter of a node selector was always false, because
a scratchpad window is not in the tree.
Config change: delete the four settings, the `private` key of `rule()` and each bind with
`node -g private`. A config that still has one gets a reported error, and the rest applies. Drop
`.!scratch` from node selectors: a bind that has it fails.
Changed output: `query --effects` has no `corner.visual`, it and `query -T` have no `workspace`
duration, and `query --roles` has no `collapsed_onto_monitor_id`, which was always empty.
`query --effects` has no `scenefx_version`: it was a fixed text, not the version in use.
Names: `corner.sdf` `corner.mask_color` `overflow_policy` `-g private` `NODE_FLAG_PRIVATE` `collapsed_onto_monitor_id` `corner_mask` `shale_corner_update` `FILT_SCRATCH` `!scratch"` `scenefx_version`

## 2026-12-22 Settings for xdg-desktop-portal-wlr

Decision: roadmap.md, 2026-12-22, point 11. Last commit with it: 784a003.
Lost: nothing. The portal reads only `/etc/xdg` and the user config, and the file held defaults.
Use instead: `~/.config/xdg-desktop-portal-wlr/config`.
Config change: the desktop name is `shale` alone. Drop your own D-Bus import and portal start from
`autostart()`.
Names: `contrib/xdg-desktop-portal-wlr` `shale:wlroots` `wlroots:shale` `SHALE_SESSION=1`

## 2026-12-08 wm --load-state

Decision: roadmap.md, 2026-12-08. Last commit with it: 053a444.
Lost: the restore of config, rules, bindings and desktop rings from a state dump.
Use instead: `init.lua`. The dump of the whole state left later, on 2026-12-23.
Names: `load-state` `load_state`

## 2026-11-18 The ./dev script

Decision: roadmap.md, 2026-11-18. Last commit with it: de62880.
Use instead: `make help`.
Names: `./dev `

## 2026-11-12 Desktop files in contrib/

Last commit with them: b195bb1.
Lost: the Quickshell desktop, the user config, the flameshot wrapper and the shell config example.
Use instead: a shell from its own repo, and `contrib/reference-config.lua`.
Names: `contrib/quickshell` `contrib/user-config` `shale-flameshot` `shalerc`

## 2026-11-04 Patched SceneFX

Last commit with it: 7a66630.
Use instead: the renderer of shale, since 2026-12-23. Before that it was upstream SceneFX.
Names: `packagefiles/scenefx` `SceneFX patch` `patched SceneFX`

## 2026-07-29 shale-hkd and sxhkdrc

Last commit with it: 447d772.
Use instead: `bind()` in `init.lua`, or `shalec wm --bind`.
Names: `shale-hkd` `sxhkdrc`

## 2026-07-27 external_rules_command

Use instead: `rule()` in `init.lua`.
Names: `external_rules_command`
