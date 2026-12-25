# Keys

Every key is a line in your config, so each can be another one, or none. Without a config of your own you have the keys of
[the first table](#the-first-config-initlua). `shalec wm --binds` has the keys of the running session with their labels, for a
panel in your shell.

- **Another key:** [copy the first config](first-steps.md#your-own-config) and change its line, for example
  `bind("super+w", "shalec node -c", {label = "Close the window"})`. The [names of the keys](ipc.md#wm--shale-itself) are those of
  XKB, and also the mouse, the wheel, the lid and gestures have one.
- **With the mouse:** Super and the left button moves a window, the right one changes its size
  ([`pointer.*`](settings.md#tree-layout-navigation-and-pointer)).
- **In the Overview:** it has [keys of its own](ipc.md#overview--all-windows-at-a-glance). Super+Tab opens it with each config that
  does not bind that key.

## More keys and features

The examples add them, one short file for each. No key is in two of them, so all of them go together, but of the three looks take
one. Copy a file beside your `init.lua`, load it with one line, and change in it what you like:

```sh
cp /usr/local/share/shale/examples/zoom.lua ~/.config/shale/
```

```lua
require("zoom") -- at the end of init.lua
```

A mistake in such a file costs only that file. With Nix:

```nix
programs.shale = {
  luaModules.zoom = "${config.programs.shale.package}/share/shale/examples/zoom.lua";
  extraLua = ''
    dofile("${config.programs.shale.package}/share/shale/init.lua")
    require("zoom")
  '';
};
```

The `dofile` line is for the keys of the first config, which are gone [with the first bind of another file](building.md#the-configuration-in-nix).
Leave it out when your config has all keys that you need.

## The first config: init.lua

| Key | What it does |
|---|---|
| Super+Enter | Terminal |
| Super+D | Launcher |
| Super+Q | Close the window |
| Super+Ctrl+Q | Kill a program that hangs |
| Super+F | Fullscreen, and back |
| Super+M | Maximize to the space below the bar, and back |
| Super+Space | Let the window float |
| Super+T | Put a floating window back into its tile |
| Super+O | Overview: all windows and workspaces |
| Super+H or Super+Left | Focus left |
| Super+J or Super+Down | Focus down |
| Super+K or Super+Up | Focus up |
| Super+L or Super+Right | Focus right |
| Super+Shift+H or Super+Shift+Left | Move the window left |
| Super+Shift+J or Super+Shift+Down | Move the window down |
| Super+Shift+K or Super+Shift+Up | Move the window up |
| Super+Shift+L or Super+Shift+Right | Move the window right |
| Super+0 to 9 | Go to workspace 0 to 9 |
| Super+Shift+0 to 9 | Move the window to workspace 0 to 9 |
| Super+Shift+R | Load the config again |
| Super+Shift+E, twice | Quit |

## [borders.lua](../contrib/examples/borders.lua)

The border shows what is special about a window: recorded, private, protected, on all workspaces and more.

| Key | What it does |
|---|---|
| Super+A | Show the window on all workspaces, or on one |
| Super+P | Protect the window from closing, or not |

## [floating.lua](../contrib/examples/floating.lua)

Places for a floating window: Super+W, and then a direction for that half of the monitor.

| Key | What it does |
|---|---|
| Super+W, then H or Super+W, then Left | Floating window: left half |
| Super+W, then J or Super+W, then Down | Floating window: lower half |
| Super+W, then K or Super+W, then Up | Floating window: upper half |
| Super+W, then L or Super+W, then Right | Floating window: right half |
| Super+W, then V | Floating window: corner, small, as for a video |
| Super+W, then Space | Floating window: middle |

## [laptop.lua](../contrib/examples/laptop.lua)

A laptop: the touchpad, gestures, the lid, the battery, and a layout for each keyboard.

| Key | What it does |
|---|---|
| XF86TouchpadToggle | Touchpad off, and on |
| Swipe up with 4 fingers | Overview |
| Swipe down with 4 fingers | Close the Overview |
| The lid closes or Super+Escape | Lock |

## [layouts.lua](../contrib/examples/layouts.lua)

Columns side by side that are wider than the monitor, and a canvas: a plane without an end.

| Key | What it does |
|---|---|
| Super+C | Columns |
| Super+Shift+C | Canvas |
| Super+Shift+T | Tiles |
| Super+comma | Narrower column or window of the canvas |
| Super+period | Wider column or window of the canvas |
| Super+Alt+H or Super+Alt+Left | Canvas: look further left |
| Super+Alt+J or Super+Alt+Down | Canvas: look further down |
| Super+Alt+K or Super+Alt+Up | Canvas: look further up |
| Super+Alt+L or Super+Alt+Right | Canvas: look further right |

## [look-flat.lua](../contrib/examples/look-flat.lua)

The flat look: no gaps, no corners, a thin border, and nothing moves.

## [look-glass.lua](../contrib/examples/look-glass.lua)

The glass look: the wallpaper shows through the windows, blurred, and the border has two colors.

## [look-soft.lua](../contrib/examples/look-soft.lua)

The soft look: room between the windows, round corners, a shadow, and short animations.

## [media.lua](../contrib/examples/media.lua)

The keys for the volume, the music and the brightness.

| Key | What it does |
|---|---|
| XF86AudioRaiseVolume | Louder |
| XF86AudioLowerVolume | Quieter |
| XF86AudioMute | Sound off, and on |
| XF86AudioMicMute | Microphone off, and on |
| XF86AudioPlay or XF86AudioPause | Play, and pause |
| XF86AudioStop | Stop the music |
| XF86AudioNext | Next track |
| XF86AudioPrev | Track before |
| XF86MonBrightnessUp | Brighter |
| XF86MonBrightnessDown | Darker |

## [monitors.lua](../contrib/examples/monitors.lua)

More than one monitor: names, places, which workspace is where, and keys to go from one to the other.

| Key | What it does |
|---|---|
| Super+Ctrl+H or Super+Ctrl+Left | Focus the monitor on the left |
| Super+Ctrl+J or Super+Ctrl+Down | Focus the monitor below |
| Super+Ctrl+K or Super+Ctrl+Up | Focus the monitor above |
| Super+Ctrl+L or Super+Ctrl+Right | Focus the monitor on the right |
| Super+Ctrl+Shift+H or Super+Ctrl+Shift+Left | Take the window to the monitor on the left |
| Super+Ctrl+Shift+J or Super+Ctrl+Shift+Down | Take the window to the monitor below |
| Super+Ctrl+Shift+K or Super+Ctrl+Shift+Up | Take the window to the monitor above |
| Super+Ctrl+Shift+L or Super+Ctrl+Shift+Right | Take the window to the monitor on the right |

## [plugins.lua](../contrib/examples/plugins.lua)

The plugins that come with shale, and keys for two more layouts.

| Key | What it does |
|---|---|
| Super+G | One large window at the left |
| Super+Shift+G | One large window in the middle |
| Super+Ctrl+G | Tiles, without a large one |

## [private.lua](../contrib/examples/private.lua)

Windows that no screenshot, recording or shared monitor shows. You see them as always.

| Key | What it does |
|---|---|
| Super+I | Keep the window out of all pictures, or not |

## [scratchpads.lua](../contrib/examples/scratchpads.lua)

Scratchpads: a key shows a window above all others, and the same key hides it.

| Key | What it does |
|---|---|
| Super+S | Terminal in a scratchpad |
| Super+V | Sound settings in a scratchpad |
| Super+Shift+S | Put the window into the scratchpad, or take it out |
| Super+Ctrl+S | Next window of the scratchpad |

## [workspaces.lua](../contrib/examples/workspaces.lua)

Workspaces: the next one, the last one, and all windows of one minimized or closed at once.

| Key | What it does |
|---|---|
| Super+Page_Down | Next workspace |
| Super+Page_Up | Workspace before |
| Super+B | Back to the last workspace |
| Super+X | Minimize the window |
| Super+Shift+X | Minimize all windows of the workspace |
| Super+Ctrl+X | Show a minimized window of the workspace again |
| Super+Shift+Q, twice | Close all windows of the workspace |

## [zoom.lua](../contrib/examples/zoom.lua)

Zoom: a part of the monitor larger, around the pointer.

| Key | What it does |
|---|---|
| Super+wheel up or Super+= | Zoom in |
| Super+wheel down or Super+- | Zoom out |
| Super+Z | No zoom |
