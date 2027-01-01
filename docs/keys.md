# Keys

This page lists the key bindings of the default config and of the examples that come with shale. Super is the logo key.

Every key binding is a line in your config, so you can change or remove any of them. Without a config of your own, shale uses the
bindings in [the first table](#default-keys-initlua). `shalec wm --binds` lists the bindings of the running session with their
labels, for a desktop shell that shows them.

- **Change a key:** [copy the default config](first-steps.md#your-own-config) and edit its line, for example
  `bind("super+w", "shalec node -c", {label = "Close the window"})`. Key names are those of XKB, and the mouse buttons, the wheel,
  the lid and gestures have [names](ipc.md#wm-for-shale-itself) too.
- **Mouse:** Super and the left button move a window, and Super and the right button resize it
  ([`pointer.*`](settings.md#tree-layout-navigation-and-pointer)).
- **Overview:** it has [keys of its own](ipc.md#overview-for-all-windows-at-a-glance). Super+Tab opens it in every config that does
  not bind that key itself.

## More keys and features

Each example is a short Lua file that adds one feature. No two examples bind the same key, so you can load them all together, but
load only one of the three `look-*` files. Copy a file next to your `init.lua`, load it with one line, and edit it as you like:

```sh
cp /usr/local/share/shale/examples/zoom.lua ~/.config/shale/
```

```lua
require("zoom") -- at the end of init.lua
```

Shale reports each error in an example. A bad value skips only its item. An error that stops the file while it loads drops what
the file set before it; the rest of your config still applies, and on a reload the last working version of the file stays in
effect ([errors in the config](configuration.md#errors-in-the-config)). With Nix:

```nix
programs.shale = {
  extendFirstConfig = true;
  luaModules.zoom = "${config.programs.shale.package}/share/shale/examples/zoom.lua";
  extraLua = "require('zoom')";
};
```

`extendFirstConfig` keeps the key bindings of the default config. Without it they disappear
[as soon as another file calls `bind()`](install.md#the-configuration-in-nix), and only Super+Tab stays. Leave it out when your
config binds every key you need.

## Default keys: init.lua

| Key | What it does |
|---|---|
| Super+Enter | Terminal |
| Super+D | Launcher |
| Super+Q | Close the window |
| Super+Ctrl+Q | Kill the application; unsaved work is lost |
| Super+F | Toggle fullscreen |
| Super+M | Toggle maximize |
| Super+Space | Make the window float |
| Super+T | Tile the window |
| Super+O | Toggle the Overview |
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
| Super+Shift+R | Reload the config |
| Super+Shift+E, twice | Quit |

## [borders.lua](../contrib/examples/borders.lua)

Border colors that show a window's state: recorded, private, protected, sticky and more.

| Key | What it does |
|---|---|
| Super+A | Toggle sticky: show on all workspaces |
| Super+P | Toggle protected from closing |

## [floating.lua](../contrib/examples/floating.lua)

Places for a floating window: Super+W, then a direction for that half of the monitor.

| Key | What it does |
|---|---|
| Super+W, then H or Super+W, then Left | Place: left half |
| Super+W, then J or Super+W, then Down | Place: bottom half |
| Super+W, then K or Super+W, then Up | Place: top half |
| Super+W, then L or Super+W, then Right | Place: right half |
| Super+W, then V | Place: small, in a corner, for video |
| Super+W, then Space | Place: center |

## [laptop.lua](../contrib/examples/laptop.lua)

A laptop: the touchpad, gestures, the lid, the battery, and a keyboard layout for each keyboard.

| Key | What it does |
|---|---|
| XF86TouchpadToggle | Toggle the touchpad |
| Swipe up with 4 fingers | Open the Overview |
| Swipe down with 4 fingers | Close the Overview |
| The lid closes or Super+Escape | Lock the session |

## [layouts.lua](../contrib/examples/layouts.lua)

The columns and canvas layouts, keys to switch between them and the tree layout, and keys to resize and pan.

| Key | What it does |
|---|---|
| Super+C | Use the columns layout |
| Super+Shift+C | Use the canvas layout |
| Super+Shift+T | Use the tree layout |
| Super+comma | Narrow the column or canvas window |
| Super+period | Widen the column or canvas window |
| Super+Alt+H or Super+Alt+Left | Pan the canvas left |
| Super+Alt+J or Super+Alt+Down | Pan the canvas down |
| Super+Alt+K or Super+Alt+Up | Pan the canvas up |
| Super+Alt+L or Super+Alt+Right | Pan the canvas right |

## [look-flat.lua](../contrib/examples/look-flat.lua)

The flat look: no gaps, square corners, a thin border and no animations.

## [look-glass.lua](../contrib/examples/look-glass.lua)

The glass look: the wallpaper shows blurred through the windows, and the border has a two-color gradient.

## [look-soft.lua](../contrib/examples/look-soft.lua)

The soft look: gaps between the windows, rounded corners, a shadow and short animations.

## [look-sunset.lua](../contrib/examples/look-sunset.lua)

The sunset look: light blue and coral on dark blue, on borders, tabs, the preselection, the drop preview and the Overview.

## [media.lua](../contrib/examples/media.lua)

Media keys for volume, playback and screen brightness.

| Key | What it does |
|---|---|
| XF86AudioRaiseVolume | Volume up |
| XF86AudioLowerVolume | Volume down |
| XF86AudioMute | Toggle mute |
| XF86AudioMicMute | Toggle microphone mute |
| XF86AudioPlay or XF86AudioPause | Play or pause |
| XF86AudioStop | Stop playback |
| XF86AudioNext | Next track |
| XF86AudioPrev | Previous track |
| XF86MonBrightnessUp | Brightness up |
| XF86MonBrightnessDown | Brightness down |

## [monitors.lua](../contrib/examples/monitors.lua)

Several monitors: names, positions, which workspace goes where, and keys to move between monitors.

| Key | What it does |
|---|---|
| Super+Ctrl+H or Super+Ctrl+Left | Focus the monitor on the left |
| Super+Ctrl+J or Super+Ctrl+Down | Focus the monitor below |
| Super+Ctrl+K or Super+Ctrl+Up | Focus the monitor above |
| Super+Ctrl+L or Super+Ctrl+Right | Focus the monitor on the right |
| Super+Ctrl+Shift+H or Super+Ctrl+Shift+Left | Move the window to the monitor on the left |
| Super+Ctrl+Shift+J or Super+Ctrl+Shift+Down | Move the window to the monitor below |
| Super+Ctrl+Shift+K or Super+Ctrl+Shift+Up | Move the window to the monitor above |
| Super+Ctrl+Shift+L or Super+Ctrl+Shift+Right | Move the window to the monitor on the right |

## [plugins.lua](../contrib/examples/plugins.lua)

The Lua plugins that come with shale, and keys for two more layouts.

| Key | What it does |
|---|---|
| Super+G | Use the master-stack layout |
| Super+Shift+G | Use the centered-master layout |
| Super+Ctrl+G | Use the tree layout |

## [private.lua](../contrib/examples/private.lua)

Private windows: hidden in supported screenshots, recordings and screen sharing, but shown as usual on your monitor.

| Key | What it does |
|---|---|
| Super+I | Toggle private window |

## [scratchpads.lua](../contrib/examples/scratchpads.lua)

Scratchpads: one key shows a window above all others, and the same key hides it again.

| Key | What it does |
|---|---|
| Super+S | Toggle the terminal scratchpad |
| Super+V | Toggle the sound settings scratchpad |
| Super+Shift+S | Move the window into or out of the scratchpad |
| Super+Ctrl+S | Show the next scratchpad window |

## [workspaces.lua](../contrib/examples/workspaces.lua)

Workspaces: next, previous and last used, and keys that minimize or close all windows of a workspace.

| Key | What it does |
|---|---|
| Super+Page_Down | Next workspace |
| Super+Page_Up | Previous workspace |
| Super+B | Back to the last used workspace |
| Super+X | Minimize the window |
| Super+Shift+X | Minimize all windows of the workspace |
| Super+Ctrl+X | Restore the newest minimized window |
| Super+Shift+Q, twice | Close all windows of the workspace |

## [zoom.lua](../contrib/examples/zoom.lua)

Zoom: magnify the desktop around the pointer, on all monitors.

| Key | What it does |
|---|---|
| Super+wheel up or Super+= | Zoom in |
| Super+wheel down or Super+- | Zoom out |
| Super+Z | Reset zoom |
