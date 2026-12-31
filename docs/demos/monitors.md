# Monitors

[Monitors and workspaces](../monitors.md) has the details.

## Unplug a monitor and reconnect it

Unplug a monitor and its workspace moves to the next monitor in its list; reconnect it and the workspace returns. Good for a laptop that you dock and undock.

[The right monitor is unplugged and its workspace moves to the left one. When it is reconnected, the workspace returns](https://github.com/0mega24/shale/blob/media/m_unplug-web.mp4)

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk"})
-- With a workspace() line, only the workspaces that the config names exist: name them all.
for i = 1, 9 do workspace(tostring(i), {"any"}) end
workspace("web", {"desk", "eDP-1"})  -- on desk, and on the laptop while desk is away
```

Shows: [`workspace`](../configuration.md#the-calls)

## One workspace across two monitors

A spanning workspace covers two monitors as one area: a new window fills the empty monitor first. Good for one task that needs both monitors.

[A spanning workspace covers two monitors. A new window fills the empty monitor first, and the focus crosses the edge between them](https://github.com/0mega24/shale/blob/media/m_span-web.mp4)

```lua
for i = 1, 9 do workspace(tostring(i), {"any"}) end
workspace("code", {"eDP-1"}, {"DP-1"})  -- a subspace on each monitor
config_for("code", "layout.span", true)
```

Shows: [`layout.span`](../settings.md#tree-layout-navigation-and-pointer)

## Columns across two monitors

With the columns layout, one strip continues across the edge between two monitors. Good for a long row of windows over a desk of monitors.

[One strip of columns continues across the edge between two monitors](https://github.com/0mega24/shale/blob/media/m_row-web.mp4)

```lua
for i = 1, 9 do workspace(tostring(i), {"any"}) end
workspace("row", {"eDP-1"}, {"DP-1"})
config_for("row", "layout.span", true)
config_for("row", "layout.default", "columns")
```

Shows: [`layout.span`](../settings.md#tree-layout-navigation-and-pointer)

## One canvas across two monitors

Two monitors show parts of the same canvas and pan together. Good for a large canvas that both monitors look into.

[Two monitors show parts of the same canvas and pan together](https://github.com/0mega24/shale/blob/media/m_canvas-web.mp4)

```lua
for i = 1, 9 do workspace(tostring(i), {"any"}) end
workspace("board", {"eDP-1"}, {"DP-1"})
config_for("board", "layout.span", true)
config_for("board", "layout.default", "canvas")
```

Shows: [`layout.span`](../settings.md#tree-layout-navigation-and-pointer)

## Move a window to another monitor

A window moves to the other monitor, by direction or by name. A workspace can show on another monitor without taking the focus, and two monitors can swap what they show. Good to send a video to the second monitor in one key.

[A window moves to the other monitor, by direction and by name. Then workspace 3 shows on the other monitor while the focus stays, and the two monitors swap what they show](https://github.com/0mega24/shale/blob/media/m_move-web.mp4)

```lua
bind("super+shift+period", "shalec node -m east")
bind("super+ctrl+3", "shalec node -w 3")
bind("super+alt+3", "shalec workspace -a 3")
bind("super+alt+s", "shalec subspace -s east")
```

Shows: [`node --to-monitor`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --to-workspace`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`monitor --focus`](../ipc.md#monitor-for-the-monitors),
[`workspace --show`](../ipc.md#workspace-for-a-workspace-on-all-its-monitors), [`subspace --swap`](../ipc.md#subspace-for-the-subspaces-of-a-monitor)

## Mirror

One monitor shows the image of another. Good for a projector in a meeting room.

[The right monitor shows the same image as the left one](https://github.com/0mega24/shale/blob/media/m_mirror-web.mp4)

```sh
shalec monitor HDMI-A-1 --mirror eDP-1
shalec monitor HDMI-A-1 --mirror off
```

Shows: [`monitor --mirror`](../ipc.md#monitor-for-the-monitors)

## Monitor settings

Commands change the scale, rotation and name of a monitor while it runs, and turn it off and on; `monitor()` sets the same at login. Good to try a setting before you write it down.

[Commands change the scale, rotation and name of the right monitor, and turn it off and on again](https://github.com/0mega24/shale/blob/media/m_settings-web.mp4)

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk", mode = "2560x1440@144", scale = 1.25, position = {0, 0}})
for i = 1, 8 do workspace(tostring(i), {"any"}) end
workspace("9", each("external"))  -- a subspace on each external monitor
```

Shows: [`position`](../monitors.md#monitor-settings), [`mode`](../monitors.md#monitor-settings), [`scale`](../monitors.md#monitor-settings),
[`vrr`](../monitors.md#monitor-settings), [`transform`](../monitors.md#monitor-settings), [`enabled`](../monitors.md#monitor-settings),
[`name`](../monitors.md#monitor-settings), [`monitor`](../configuration.md#the-calls), [`each`](../configuration.md#the-calls),
[`programs.shale.monitors`](../install.md#the-configuration-in-nix), [`monitor --scale`](../ipc.md#monitor-for-the-monitors),
[`monitor --transform`](../ipc.md#monitor-for-the-monitors), [`monitor --rename`](../ipc.md#monitor-for-the-monitors),
[`monitor --enabled`](../ipc.md#monitor-for-the-monitors), [`monitors.lua`](examples.md#monitorslua)

### Mode, position and the primary monitor

The same command sets the mode and the place of a monitor in the layout, and makes it the primary monitor, the one that shows the lock prompt.

```sh
shalec monitor desk --mode 2560x1440@144
shalec monitor desk --position 1920,0
shalec monitor desk --primary
```

Shows: [`monitor --mode`](../ipc.md#monitor-for-the-monitors), [`monitor --position`](../ipc.md#monitor-for-the-monitors),
[`monitor --primary`](../ipc.md#monitor-for-the-monitors), [`monitor.primary`](../settings.md#monitors-and-zoom)

## Keep the edges free

Windows keep away from each edge of the monitor by an amount of their own. Good for a screen that hides the edges of its image, such as a CRT or a television.

[The windows move inward from each edge of the monitor by a different amount](https://github.com/0mega24/shale/blob/media/m_edges-web.mp4)

```lua
config_for("DEL:U2720Q:ABC123", "underscan.left", 24)
config_for("DEL:U2720Q:ABC123", "underscan.bottom", 32)
```

Shows: [`underscan.bottom`](../settings.md#monitors-and-zoom), [`underscan.left`](../settings.md#monitors-and-zoom),
[`underscan.right`](../settings.md#monitors-and-zoom), [`underscan.top`](../settings.md#monitors-and-zoom)

## Straighten a crooked image

The image of a monitor turns by a few degrees, from -5 to 5 in steps as small as 0.1, and clicks reach what the pointer shows. Good for a projector that does not stand straight.

[The image of a monitor rotates by a few degrees, and the pointer follows](https://github.com/0mega24/shale/blob/media/tilt-web.mp4)

```lua
config_for("DEL:U2720Q:ABC123", "tilt", -1.5)
```

Shows: [`tilt`](../settings.md#monitors-and-zoom)

A screen recording shows the image without the tilt.

## Zoom

The monitor zooms in steps and the view follows the pointer. Good for reading small text, or showing a detail to others.

[The monitor zooms in steps and the view follows the pointer](https://github.com/0mega24/shale/blob/media/zoom-web.mp4)

```lua
config({["zoom.max"] = 8, ["zoom.follow"] = "center"})
bind("super+equal", "shalec monitor --zoom +")
bind("super+minus", "shalec monitor --zoom -")
```

Shows: [`zoom.max`](../settings.md#monitors-and-zoom), [`zoom.follow`](../settings.md#monitors-and-zoom),
[`monitor --zoom`](../ipc.md#monitor-for-the-monitors), [`zoom.lua`](examples.md#zoomlua)

## HDR

Shale can send HDR to a monitor that supports it, and SDR windows keep their brightness. Screenshots and recordings show the desktop without HDR, so there is no clip. HDR has not yet been tested on a real HDR monitor.

```lua
config_for("DEL:U2720Q:ABC123", "hdr", true)
config_for("DEL:U2720Q:ABC123", "sdr_brightness", 203)
```

Shows: [`hdr`](../settings.md#monitors-and-zoom), [`sdr_brightness`](../settings.md#monitors-and-zoom)

## Border states of the monitors

A window that is recorded, private, maximized or keeping the computer awake gets a border color of its own. Each is unset until you set it.

[Border colors for a window that is recorded, private, maximized, or keeping the computer awake](https://github.com/0mega24/shale/blob/media/m_states-web.mp4)

```lua
config({recording_border_color = "#F43F5E", private_border_color = "#A78BFA"})
```

Shows: [`recording_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`private_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`maximized_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`keeps_awake_border_color`](../settings.md#tree-layout-navigation-and-pointer)

## Tearing and variable refresh rate

`render.allow_tearing` lets a fullscreen game that asks for it show frames at once. `vrr` is a monitor option, also at runtime with `shalec monitor desk --vrr fullscreen`. The event stream reports `vrr` for each monitor:

```lua
config("render.allow_tearing", true)
monitor("DEL:U2720Q:ABC123", {vrr = "fullscreen"})
```

[shalec watch --once](outputs/watch-once.json "show")

Shows: [`render.allow_tearing`](../settings.md#monitors-and-zoom), [`monitor --vrr`](../ipc.md#monitor-for-the-monitors)

## Without a clip

Settings of the clips above that do not show in them:

```lua
config({monitor_focused_border_color = "#9FD0E2", keyboard_grabbed_border_color = "#F43F5E", unresponsive_border_color = "#FACC15"})
config("mirror.HDMI-A-1", "primary")  -- a projector shows what the primary monitor shows
config({["zoom.duration_ms"] = 150, ["zoom.curve"] = "ease-out", ["zoom.smoothing"] = 80})
on("monitor", function(new, old)
    if new and not old then shale.spawn("notify-send 'A monitor is connected'") end
end)
```

Shows: [`monitor_focused_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`keyboard_grabbed_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`unresponsive_border_color`](../settings.md#tree-layout-navigation-and-pointer), [`mirror.<MONITOR>`](../monitors.md#mirrors),
[`zoom.duration_ms`](../settings.md#monitors-and-zoom), [`zoom.curve`](../settings.md#monitors-and-zoom),
[`zoom.smoothing`](../settings.md#monitors-and-zoom), [`monitor`](../lua.md#hooks)

### Name each monitor once, and say where each workspace goes

```lua tab="Lua"
monitor("DEL:U2720Q:ABC123", {
    name = "desk", mode = "2560x1440@144",
    scale = 1.25, position = {0, 0},
})
monitor("BOE:0x0BCA:eDP-1", {name = "laptop"})
-- Only the workspaces that a workspace() line names exist.
workspace("web", {"desk", "laptop"})
workspace("code", {"laptop"}, {"desk", "laptop"})
```

```nix tab="Nix"
programs.shale = {
  monitors."DEL:U2720Q:ABC123" = {
    name = "desk";
    mode = "2560x1440@144";
    scale = 1.25;
    position = [ 0 0 ];
  };
  monitors."BOE:0x0BCA:eDP-1".name = "laptop";
  # Only the workspaces in this list exist.
  workspaces = [
    { name = "web"; subspaces = [ [ "desk" "laptop" ] ]; }
    { name = "code"; subspaces = [ [ "laptop" ] [ "desk" "laptop" ] ]; }
  ];
};
```

```sh tab="shalec"
shalec monitor desk --scale 1.25
```

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
