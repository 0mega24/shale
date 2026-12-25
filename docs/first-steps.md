# First steps

This page is for your first session in shale. It assumes shale is [installed](building.md) and running: you chose **Shale** in
your login manager or ran `shale-session` on a text console (TTY).

Until you have a config of your own, shale opens a terminal that lists the default key bindings. The rest of the screen stays
black. Shale only manages and draws windows; the wallpaper, bar and notifications come from programs you choose, as described below.

## Default keys

Without a config of your own, shale runs the default config, [contrib/init.lua](../contrib/init.lua), which is built in. To
begin:

- Super+Enter opens a terminal: the first one installed of `foot`, `ghostty`, `kitty`, `alacritty`, `konsole` and `xterm`.
- Super+D opens a launcher: `fuzzel`, `wmenu-run` or `bemenu-run`.
- Super+Q closes the window. Super+Shift+E, pressed twice within a second, quits shale.

The [key reference](keys.md) lists every key binding and the [examples](keys.md#more-keys-and-features) that you can add.

With the mouse, Super and the left button drag a window, and Super and the right button resize it.

If no terminal is installed, `shale-session` reports it and the screen stays empty. Switch to another text console with
Ctrl+Alt+F3, log in and install one. Ctrl+Alt+F1, or the console you came from, brings you back.

## Your own config

```sh
mkdir -p ~/.config/shale
cp /usr/local/share/shale/init.lua ~/.config/shale/    # with another prefix: PREFIX/share/shale
```

With Nix, the default config is inside the package, where every file is read-only. This command makes a copy that you can
edit:

```sh
install -Dm644 "$(dirname "$(readlink -f "$(command -v shalec)")")/../share/shale/init.lua" ~/.config/shale/init.lua
```

The copy has a comment for each section. Change a line, save, and press Super+Shift+R to reload. Two settings to try are
already in it: `outer_gap` and `border_width`. `shale --check-config` reports each mistake with its line number.

Start from this copy rather than an empty file. As soon as your config binds one key, none of the default key bindings apply;
only Super+Tab, which opens the Overview, stays until you bind that key yourself. If your config binds no working key at all,
shale adds the default bindings, so you can always open a terminal and fix it.

Most mistakes skip only the item they are in. A syntax error on reload keeps the running config unchanged.
[Configuration](configuration.md#load-and-reload) lists what each kind of error does.

- [Settings](settings.md) lists every setting of `config()`. `reference-config.lua`, in the same folder as the default config,
  contains all of them as a file.
- [Configuration](configuration.md) explains how the file loads, and lists the other calls.
- With NixOS or home-manager you can also [write the config in Nix](building.md#the-configuration-in-nix).

## Bar, wallpaper and notifications

The usual programs for wlroots compositors work with shale. Install the ones you want, and this line starts them with the
session:

```lua
autostart({"waybar", "mako", "swaybg -i ~/wallpaper.png"})
```

A bar that reads workspaces through `ext-workspace-v1` shows shale's workspaces; in Waybar that is the `ext/workspaces`
module. A desktop shell of your own can read [the event stream](stream.md), which reports every window, workspace and monitor,
and each change.

## Idle and lock

```lua
idle({
    {timeout_ms = 300000, action = "dim"},          -- after 5 minutes
    {timeout_ms = 330000, action = "swaylock -f"},
    {timeout_ms = 600000, action = "off"},          -- the monitors
})
bind("super+Escape", "swaylock -f")
```

Any screen locker that supports `ext-session-lock-v1` works. If the locker crashes, the session stays locked. To recover, log
in on another console and restart the locker with the session's `WAYLAND_DISPLAY`. A [hook](lua.md#hooks) can restart it for
you.

## Monitors

```sh
shalec watch --once | python3 -m json.tool | grep '"identity"'    # the identity of each monitor
```

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk", mode = "2560x1440@144", scale = 1.25, position = {0, 0}})
workspace("web", {"desk", "eDP-1"})   -- on the desk monitor while it is connected, otherwise on the laptop
```

A monitor's identity stays the same on any connector. [Monitors and workspaces](monitors.md) covers mirrors, spanning
workspaces (one workspace across several monitors), zoom and HDR.

## Effects

```lua
config({
    ["corner.radius"] = 10,
    ["blur.enabled"] = true,
    ["opacity.default"] = 0.9,
    focused_border_color = "#5CC4C4,#C678DD,45deg",
})
rule("*", {blur = true})
```

## Layouts, rules and plugins

- **Layouts:** `config("layout.default", "columns")` selects [scrolling columns](windows.md#columns-layout), and `"canvas"`
  selects [a canvas](windows.md#canvas-layout) that you pan in any direction. `shalec subspace -l monocle` changes the layout of
  the current workspace on this monitor only.
- **Rules:** `rule("mpv", {state = "floating"})`; see [Windows](windows.md). To list the app ID of each open window:
  `shalec watch --once | python3 -m json.tool | grep app_id`.
- **Lua plugins:** copy the plugin's folder, and add `plugin("smart_gaps")` to your config:

  ```sh
  mkdir -p ~/.config/shale/plugins
  cp -r /usr/share/shale/plugins/smart_gaps ~/.config/shale/plugins/   # from source: /usr/local/share
  ```

  [Lua](lua.md#plugins) describes each plugin, and how to write a hook, a command, a layout or a plugin.
- **Scripts:** [`shalec`](ipc.md) can do everything a key binding can.

## Troubleshooting

- `shale-doctor` reports what is missing for screen sharing, passwords and X11 applications ([session setup](session-integration.md)).
- If a key starts no program, search the log for `program not found`. That line names the programs that shale tried.
- The log is `~/.local/state/shale/shale.log`. `shalec watch --once` lists config errors under `config`.
- [Known issues](known-issues.md) lists known problems with drivers and applications. For anything else, open an issue.
