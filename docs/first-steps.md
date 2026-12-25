# First steps

Shale is [installed](building.md), and you chose **Shale** in the login manager or ran `shale-session` on a text console.
Until you have a config of your own, a terminal opens with the first keys in it. The rest of the monitor is black: shale draws windows,
and all else is a program that you choose.

## The keys

Without a config of your own, shale runs [contrib/init.lua](../contrib/init.lua), which is built in. To begin:

- Super+Enter opens a terminal: the first of `foot`, `ghostty`, `kitty`, `alacritty`, `konsole` and `xterm` that is installed.
- Super+D opens a launcher: `fuzzel`, `wmenu-run` or `bemenu-run`.
- Super+Q closes the window, and Super+Shift+E, twice within a second, quits shale.

The [key map](keys.md) has all keys, and those of the [examples](keys.md#more-keys-and-features) that you can add.

With the mouse: Super and the left button drags a window, Super and the right button changes its size.

When no terminal is installed, `shale-session` says so, and the monitor stays empty. Go to another text console with Ctrl+Alt+F3,
log in and install one. Ctrl+Alt+F1, or the console that you came from, brings you back.

## Your own config

```sh
mkdir -p ~/.config/shale
cp /usr/local/share/shale/init.lua ~/.config/shale/    # with another prefix: PREFIX/share/shale
```

With Nix the first config is in the package, where each file is read-only. This makes a copy that you can write:

```sh
install -Dm644 "$(dirname "$(readlink -f "$(command -v shalec)")")/../share/shale/init.lua" ~/.config/shale/init.lua
```

It has a comment for each part. Change a line, save, and press Super+Shift+R. Two settings to try are in it already:
`outer_gap` and `border_width`. `shale --check-config` names each mistake with its line.

Start from this copy, not from an empty file: with one key of your own, only the keys in your file are there. A file with no working
key gets those above, so you can always open a terminal and repair it. A mistake costs only the line that it is in. When a file that
worked breaks, a reload changes nothing.

- [Settings](settings.md) has every key of `config()`. `reference-config.lua`, in the same folder as the first config, has them as a file.
- [Configuration](configuration.md) says how the file loads, and lists the other calls.
- With NixOS or home-manager you can also [write the config in Nix](building.md#the-configuration-in-nix).

## A bar, a wallpaper, notifications

The programs for wlroots compositors work here. Install the ones that you want, and this line starts them with the session:

```lua
autostart({"waybar", "mako", "swaybg -i ~/wallpaper.png"})
```

A bar that asks for the workspaces by `ext-workspace-v1` shows those of shale; in Waybar that is the module `ext/workspaces`. A shell
of your own can read [the event stream](stream.md), which has all windows, workspaces and monitors, and each change.

## When you are away

```lua
idle({
    {timeout_ms = 300000, action = "dim"},          -- after 5 minutes
    {timeout_ms = 330000, action = "swaylock -f"},
    {timeout_ms = 600000, action = "off"},          -- the monitors
})
bind("super+Escape", "swaylock -f")
```

Any locker with `ext-session-lock-v1` works. If it crashes, the session stays locked: log in on another console and start it again
with the `WAYLAND_DISPLAY` of the session. A [hook](lua.md#hooks) can start it again by itself.

## Monitors

```sh
shalec watch --once | python3 -m json.tool | grep '"identity"'    # what each monitor is called
```

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk", mode = "2560x1440@144", scale = 1.25, position = {0, 0}})
workspace("web", {"desk", "eDP-1"})   -- on the desk while it is there, else on the laptop
```

The identity stays the same on another connector. More is in [Monitors and workspaces](monitors.md): mirrors, a workspace on several
monitors, zoom and HDR.

## A look

```lua
config({
    ["corner.radius"] = 10,
    ["blur.enabled"] = true,
    ["opacity.default"] = 0.9,
    focused_border_color = "#5CC4C4,#C678DD,45deg",
})
rule("*", {blur = true})
```

## Make it your own

- **Another layout:** `config("layout.default", "columns")` for [columns side by side](windows.md#the-columns), or `"canvas"` for
  [a plane without an end](windows.md#the-canvas). `shalec subspace -l monocle` changes only the one in front of you.
- **Rules:** `rule("mpv", {state = "floating"})`, see [Windows](windows.md). The name of each open window:
  `shalec watch --once | python3 -m json.tool | grep app_id`.
- **A plugin:** copy its folder, and write `plugin("smart_gaps")` in the config:

  ```sh
  mkdir -p ~/.config/shale/plugins
  cp -r /usr/local/share/shale/plugins/smart_gaps ~/.config/shale/plugins/
  ```

  [Lua](lua.md#plugins) says what each one does, and how to write a hook, a command, a layout or a plugin.
- **A script:** [`shalec`](ipc.md) can do all that a key can.

## When something is wrong

- `shale-doctor` names what is missing for screen sharing, passwords and X11 programs ([the session](session-integration.md)).
- A key opens no program: the log has `found no program` with the names that shale looked for.
- The log is `~/.local/state/shale/shale.log`. `shalec watch --once` has the mistakes of the config, under `config`.
- [Known issues](known-issues.md) has what we know of drivers and programs. Otherwise open an issue.
