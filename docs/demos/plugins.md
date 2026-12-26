# Plugins

A Lua plugin is a folder of Lua; seven come with shale, all off until your config names one. Copy the folders next to your config once:

```sh
mkdir -p ~/.config/shale
cp -r /usr/share/shale/plugins ~/.config/shale/   # from source: /usr/local/share/shale/plugins
```

## `swallow`

A video started from a terminal takes the terminal's tile, and the terminal returns when the video closes. `terminals` replaces the built-in list of terminals, and `skip` names programs that need the terminal visible beside them.

[A video started from a terminal takes the terminal's tile, and the terminal returns when the video closes](https://github.com/0mega24/shale/blob/media/swallow-web.mp4)

```lua
plugin("swallow", {terminals = {"foot", "kitty"}, skip = {"wev"}})
```

Shows: [`swallow`](../lua.md#included-plugins), [`plugin`](../configuration.md#the-calls), [`swallow terminals`](../lua.md#swallow),
[`swallow skip`](../lua.md#swallow)

## `smart_gaps`

A window alone on its workspace loses its gaps, and gets them back when a second window opens. The plugin sets `outer_gap` of each workspace itself, so its option `gap` (8) takes the place of your `outer_gap`.

[A window alone on its workspace loses its gaps, and gets them back when a second window opens](https://github.com/0mega24/shale/blob/media/smart_gaps-web.mp4)

```lua
plugin("smart_gaps", {gap = 12})
```

Shows: [`smart_gaps`](../lua.md#included-plugins), [`plugin`](../configuration.md#the-calls), [`smart_gaps gap`](../lua.md#included-plugins)

## `quiet`

During a focus timer all windows but the focused one dim, and new windows wait on the workspace `later`, which the config must name. Start it with `shalec lua quiet MINUTES`.

[During a focus timer, all windows but the focused one dim, and new windows wait on another workspace](https://github.com/0mega24/shale/blob/media/quiet-web.mp4)

```lua
-- With a workspace() line, only the workspaces that the config names exist: name them all.
for i = 1, 9 do workspace(tostring(i), {"any"}) end
workspace("later", {"any"})
plugin("quiet", {minutes = 25, dim = 0.5, workspace = "later", done = "notify-send 'Time is up'"})
bind("super+n", "shalec lua quiet", {label = "Toggle quiet time"})
```

Shows: [`quiet`](../lua.md#included-plugins), [`plugin`](../configuration.md#the-calls), [`quiet minutes`](../lua.md#quiet),
[`quiet dim`](../lua.md#quiet), [`quiet workspace`](../lua.md#quiet), [`quiet done`](../lua.md#quiet)

## `restore`

After a new login the applications of the last session start again, and each window returns to its workspace and state; the splits do not come back. `programs` names the command of an application without a desktop file, `skip` the ones that start anyway, and `wait` and `give_up` are seconds.

[After a new login the applications of the last session start again and each window returns to its workspace and state](https://github.com/0mega24/shale/blob/media/restore-web.mp4)

```lua
plugin("restore", {programs = {["foot"] = "foot"}, skip = {"waybar"}, wait = 3, give_up = 60})
```

Shows: [`restore`](../lua.md#included-plugins), [`plugin`](../configuration.md#the-calls), [`restore programs`](../lua.md#restore),
[`restore skip`](../lua.md#restore), [`restore wait`](../lua.md#restore), [`restore give_up`](../lua.md#restore)

## Layouts: `even_columns`, `master_stack`, `centered_master`

Each adds a layout of its name; `master_stack` and `centered_master` take `ratio`, the share of the main window.

[The same windows in the even_columns, master_stack and centered_master layouts](https://github.com/0mega24/shale/blob/media/layouts-web.mp4)

```lua
plugin("even_columns")
plugin("master_stack", {ratio = 0.6})
plugin("centered_master", {ratio = 0.5})
config("layout.default", "master_stack")
```

Shows: [`even_columns`](../lua.md#included-plugins), [`master_stack`](../lua.md#included-plugins), [`centered_master`](../lua.md#included-plugins),
[`master_stack ratio`](../lua.md#included-plugins), [`centered_master ratio`](../lua.md#included-plugins)

## In Nix

With the NixOS or home-manager module, one line copies the folder and enables it:

```nix
programs.shale.plugins.smart_gaps.src = "${config.programs.shale.package}/share/shale/plugins/smart_gaps";
```

Shows: [`programs.shale.plugins`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
