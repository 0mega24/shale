# Keyboards, touchpad and pen

Each input device can have its own settings. Shale recognizes a device by its vendor, product, name and serial number.

## A layout for each keyboard

Each keyboard can have layouts of its own: one types Russian while the other stays English, and a command switches between the layouts of a keyboard. Good for a second keyboard in another language.

[One keyboard types Russian while the other types English, a key switches the layout, and the bar shows its name](https://github.com/0mega24/shale/blob/media/n_layout-web.mp4)

```lua
config({["keyboard.layout"] = "us,ru", ["keyboard.options"] = "caps:escape"})  -- every keyboard
input("Corne", {layout = "ru"})  -- this one; shalec query --devices has the names
bind("super+space", "shalec wm --keyboard-layout next")  -- the next layout of the keyboards with two
```

Shows: [`keyboard.layout`](../settings.md#turning-devices-off), [`keyboard.options`](../settings.md#turning-devices-off),
[`wm --keyboard-layout`](../ipc.md#wm-for-shale-itself), [`input`](../configuration.md#the-calls)

## A laptop's pen on another monitor

A circle drawn with a laptop's pen stays round on a monitor of another shape, or covers one part of the monitor at its actual size. Good for drawing on the large monitor with the laptop's pen.

[A circle drawn with a pen is first too wide, then round, then small at its actual size](https://github.com/0mega24/shale/blob/media/n_pen-web.mp4)

```lua
input("type:tablet", {monitor = "DP-1", map_keep_shape = true})  -- a circle stays a circle
input("type:tablet", {map_size = "actual"})  -- 1 cm of the pen is 1 cm on the monitor
bind("super+shift+p", "shalec wm --map-position pointer")  -- that part of the monitor goes to the pointer
```

Shows: [`input.monitor`](../settings.md#turning-devices-off), [`input.map_keep_shape`](../settings.md#turning-devices-off),
[`input.map_size`](../settings.md#turning-devices-off), [`wm --map-position`](../ipc.md#wm-for-shale-itself)

## The touchpad pauses while a mouse is connected

The touchpad stops while a mouse is plugged in and works again without it. Good against a palm on the touchpad while you use the mouse.

[The touchpad stops working when a mouse is plugged in, and works again when the mouse is unplugged](https://github.com/0mega24/shale/blob/media/n_touchpad-web.mp4)

```lua
input("type:touchpad", {disable_with_mouse = true})
```

Shows: [`input.disable_with_mouse`](../settings.md#turning-devices-off)

## Lid, tablet mode and battery

Shale reports the lid, tablet mode and the battery in the event stream, and keys and hooks can react to them. Here closing the lid turns the laptop panel off, so its windows move to the desk monitor, and a hook turns the blur off on battery.

[A translucent window over a video loses its blur on battery, and a laptop window moves to the desk monitor when the lid closes](https://github.com/0mega24/shale/blob/media/n_power-web.mp4)

```lua
bind("lid_close", "shalec monitor eDP-1 --enabled false")
bind("lid_open", "shalec monitor eDP-1 --enabled true")
on("session", function(new, old)
    if old and new.on_battery ~= old.on_battery then
        shale.run("config", "blur.enabled", tostring(not new.on_battery))
    end
end)
```

Shows: [`on`](../configuration.md#the-calls), [`session`](../lua.md#hooks)

## The cursor

The cursor changes its size and theme. Good on a large monitor far away.

[The cursor grows, changes theme and returns](https://github.com/0mega24/shale/blob/media/cursor-web.mp4)

```lua
config({["cursor.size"] = 32, ["cursor.theme"] = "Adwaita"})
```

Shows: [`cursor.size`](../settings.md#turning-devices-off), [`cursor.theme`](../settings.md#turning-devices-off)

## Pointer feel and keymap details

These settings change how the pointer and the keys feel, which a clip cannot show. `shalec query --devices` lists each device and the settings that apply to it:

```lua
input("type:pointer", {accel_profile = "flat", accel_speed = 0.2, left_handed = false, middle_emulation = true})
input("type:touchpad", {click_method = "clickfinger", scroll_method = "two_finger", drag_lock = true, disable_while_typing = true})
config{["keyboard.repeat_delay_ms"] = 300, ["keyboard.repeat_rate"] = 30, ["keyboard.numlock"] = true,
       ["keyboard.model"] = "pc105", ["keyboard.rules"] = "evdev"}
```

[shalec query --devices](outputs/query-devices.json "show")

Shows: [`input.accel_profile`](../settings.md#turning-devices-off), [`input.accel_speed`](../settings.md#turning-devices-off),
[`input.click_method`](../settings.md#turning-devices-off), [`input.disable_while_typing`](../settings.md#turning-devices-off),
[`input.disable_with_mouse`](../settings.md#turning-devices-off), [`input.drag_lock`](../settings.md#turning-devices-off),
[`input.enabled`](../settings.md#turning-devices-off), [`input.left_handed`](../settings.md#turning-devices-off),
[`input.map_keep_shape`](../settings.md#turning-devices-off), [`input.map_position`](../settings.md#turning-devices-off),
[`input.map_size`](../settings.md#turning-devices-off), [`input.middle_emulation`](../settings.md#turning-devices-off),
[`input.monitor`](../settings.md#turning-devices-off), [`input.natural_scroll`](../settings.md#turning-devices-off),
[`input.scroll_method`](../settings.md#turning-devices-off), [`input.scroll_speed`](../settings.md#turning-devices-off),
[`input.tablet_monitor`](../settings.md#turning-devices-off), [`input.tap_to_click`](../settings.md#turning-devices-off),
[`keyboard.layout`](../settings.md#turning-devices-off), [`keyboard.model`](../settings.md#turning-devices-off),
[`keyboard.numlock`](../settings.md#turning-devices-off), [`keyboard.options`](../settings.md#turning-devices-off),
[`keyboard.repeat_delay_ms`](../settings.md#turning-devices-off), [`keyboard.repeat_rate`](../settings.md#turning-devices-off),
[`keyboard.rules`](../settings.md#turning-devices-off), [`keyboard.variant`](../settings.md#turning-devices-off),
[`query --devices`](../ipc.md#query-for-what-the-event-stream-does-not-have)

## Without a clip

A setting for one device at runtime, a pen chosen by name, and a hook for devices:

```sh
shalec config -i type:touchpad input.enabled false   # the touchpad off until it is set again
shalec wm -i "Wacom Pen" --map-position pointer
```

```lua
on("device", function(new, old)
    if new and not old then shale.spawn("notify-send 'A device is connected'") end
end)
```

Shows: [`config -i <DEVICE> <KEY> [VALUE]`](../ipc.md#config-for-settings), [`wm -i`](../ipc.md#wm-for-shale-itself), [`device`](../lua.md#hooks)

### A second keyboard with its own layout

```lua tab="Lua"
config("keyboard.layout", "us")
input("Corne", {layout = "de"})
```

```nix tab="Nix"
programs.shale = {
  settings.keyboard.layout = "us";
  inputs."Corne".layout = "de";
};
```

```sh tab="shalec"
shalec wm --keyboard-layout next
```

### A laptop pen on the monitor next to it

```lua tab="Lua"
input("Wacom HID 5256 Pen", {
    monitor = "DP-1",
    map_size = "actual",
})
bind("super+p", "shalec wm --map-position pointer",
     {label = "Pen to the pointer"})
```

```nix tab="Nix"
programs.shale = {
  inputs."Wacom HID 5256 Pen" = {
    monitor = "DP-1";
    map_size = "actual";
  };
  binds."super+p" = {
    command = "shalec wm --map-position pointer";
    label = "Pen to the pointer";
  };
};
```

```sh tab="shalec"
shalec config -i type:tablet input.map_keep_shape true
```

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
