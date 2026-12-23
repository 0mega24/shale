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
`node -f` and `desktop -f`. `group -a` and `monitor -a` stay.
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
Use instead: `group -m ROLE MONITOR` for a permanent move.
Config change: none.
Names: `EVENT_ROLE_MOVE_TO_FALLBACK` `"role_move_to_fallback` `shale_monitor_hand_over` `shale_monitor_restore_home` `adopt_placeholders`

## 2026-12-23 Overview: the workspace carousel and the Activities view

Decision: roadmap.md, 2026-12-23. Last commit with them: 114063f.
Lost: `overview.mode` `workspaces` and `activities`, both experimental: the row of miniature workspaces, and a
click or a key in it that goes to a workspace, also to an empty one. The Overview needs a window to open.
Use instead: `expose`, which shows the windows of all workspaces, and `desktop -f` or `group -a` for an empty one.
Config change: a config or a command with one of the two modes gets an error that names `expose` and `switch`.
Delete the four settings below: a config that still has one gets a reported error, and the rest applies.
Names: `overview.workspace_gap` `overview.workspace_strip_height` `overview.workspace_background_color` `overview.activities_strip_height` `--mode workspaces` `--mode activities` `workspace carousel` `Activities view` `shale_overview_workspace`

## 2026-12-23 EasyMotion, cairo and pango

Decision: roadmap.md, 2026-12-08, point 1. Last commit with it: e2c9c55.
Lost: the window labels inside shale, their style settings and the default bind `super+space`. The hints of
`node --chord` keep their letters, now built in, with a fixed look. shale no longer uses cairo, pango,
fontconfig, freetype and gobject.
Use instead: `latticectl labels [ACTION]`, with the same action. Another shell can do it with `stack` of a
screen in the event stream.
Config change: `shalec easymotion X` becomes `latticectl labels X`. Delete the `easymotion.*` settings: a
config that still has one gets a reported error, and the rest applies.
Names: `easymotion` `EasyMotion` `EASYMOTION`
Names here: `pango` `Pango` `cairo` `fontconfig` `freetype`

## 2026-12-22 Settings and options without an effect

Last commit with them: 74e0af8.
Lost: nothing. `animation.workspace`, `corner.sdf.enabled`, `corner.mask_color` and
`bsp.overflow_policy` changed no pixel and no layout, `query --names` changed no output, and no code
acted on the `private` window flag. The `.scratch` filter of a node selector was always false, because
a scratchpad window is not in the tree.
Config change: delete the four settings, the `private` key of `rule()` and each bind with
`node -g private`. A config that still has one gets a reported error, and the rest applies. Drop
`.!scratch` from node selectors: a bind that has it fails.
Changed output: `query --effects` has no `corner.visual`, it and `query -T` have no `workspace`
duration, and `query --roles` has no `collapsed_onto_monitor_id`, which was always empty.
`query --effects` has no `scenefx_version`: it was a fixed text, not the version in use.
Names: `animation.workspace` `corner.sdf` `corner.mask_color` `overflow_policy` `-g private` `NODE_FLAG_PRIVATE` `collapsed_onto_monitor_id` `corner_mask` `shale_corner_update` `FILT_SCRATCH` `!scratch"` `scenefx_version`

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
Use instead: `init.lua`. `wm --dump-state` stays.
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
Use instead: upstream SceneFX, pinned in `subprojects/scenefx.wrap`.
Names: `packagefiles/scenefx` `SceneFX patch` `patched SceneFX`

## 2026-07-29 shale-hkd and sxhkdrc

Last commit with it: 447d772.
Use instead: `bind()` in `init.lua`, or `shalec wm --bind`.
Names: `shale-hkd` `sxhkdrc`

## 2026-07-27 external_rules_command

Use instead: `rule()` in `init.lua`.
Names: `external_rules_command`
