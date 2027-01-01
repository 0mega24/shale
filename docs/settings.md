# Settings

This page lists every setting of `config()` with its type, default and scope, grouped by topic.
[Configuration](configuration.md) explains how settings load and which value wins when several are set.

The **Also for** column says where a setting can override its global value, with `config_for()` or `shalec config -m` / `-w`:

| Also for | Can be set |
|---|---|
| `workspace` | globally, for one workspace, or for one monitor |
| `monitor` | globally or for one monitor |
| `-` | only globally; setting it for a monitor or workspace is an error |

## Types

Every setting has a type and a default. An unknown setting, or a value that does not fit the type, changes nothing: in `init.lua`
the line is reported and skipped, and `shalec config` returns an error.

| Type | Accepted values |
|---|---|
| integer | a whole decimal number, 0 or more, in the 32-bit range, or empty. `border_width`, `outer_gap` and `inner_gap` go up to 10000, `tabs.height` up to 200, and `shadow.offset_x` and `shadow.offset_y` from -10000 to 10000. |
| number | a decimal number (no `nan`, `inf` or hex), or empty |
| boolean | `true`, `false`, `on`, `off`, `1`, `0`, or empty |
| color | `#RRGGBB` or `#RRGGBBAA`; for "color or none" also empty |
| colors | 1 to 8 colors separated by `,`, followed by the angle of the gradient, `0deg` to `360deg`: `#5CC4C4,#C678DD,45deg` |
| widths | 1 to 16 shares of the subspace separated by spaces, each more than 0 and at most 1: `1/3 0.5 1` |
| list of monitors | `{"desk", "laptop"}` in Lua, a list in Nix, and one string with `;` between the names over IPC |
| text | any value |

An empty number or boolean means the default. The settings with a name of your own in them (`mirror.<monitor>`,
`scratchpad.command.<name>`, `animation.layer.<namespace>`) take text; the last one takes the name of an
[animation](lua.md#animations). "Clamped" in the tables below means that a value outside the range counts as the nearest value in
it.

## Keyboard and input devices

Keyboard and input settings apply to the connected devices and to devices connected later. A keymap that does not compile is
rejected, and the old one stays. Virtual keyboards keep their own keymap. `keyboard.repeat_*` controls key repeat in applications;
key bindings use `bindings.repeat_*`. A monitor in `input.tablet_monitor` that is not connected means the whole layout.

An `input.*` setting applies only to devices that have that option. An empty value means the device's own default. `input()` sets
these settings for one device or one type, except `input.tablet_monitor`. With several touchscreens or drawing tablets, each one can
have its own monitor. While that monitor is not connected, its touchscreen does nothing and its tablet covers the whole layout:

```lua
config("input.natural_scroll", true)
input("type:touchpad", {disable_while_typing = true, scroll_speed = 0.6})
input("Logitech G Pro", {accel_profile = "flat", natural_scroll = false})
input("ELAN Touchscreen", {monitor = "eDP-1"})
```

The first argument of `input()` selects devices in one of these ways. For each option, shale uses the first of them that sets it:

1. The identity, `VENDOR:PRODUCT:NAME:SERIAL`, as `identity` in `shalec query --devices`. For a device without a serial number the
   identity ends without one. Over Bluetooth the serial number is the device's address.
2. The `name` in the same list.
3. The name without the suffix that the kernel adds for part of a keyboard, such as `Consumer Control`. The identity uses this short
   name too.
4. `type:` followed by the device type.

A keyboard can have its own `layout`, `variant`, `options`, `model` and `rules`. What it does not set comes from `keyboard.*`:

```lua
config("keyboard.layout", "us")
input("3434:0100:Keychron Keychron Q1", {layout = "de"})
input("ZMK Project Corne", {layout = "us,es", options = "grp:alt_shift_toggle"}) -- over USB
input("Corne", {layout = "us,es", options = "grp:alt_shift_toggle"})             -- the same keyboard over Bluetooth
```

- One keyboard is often several devices: with QMK firmware, the letters come from another device when more than six keys are down.
  The identity and the short name reach all of them.
- All keyboards with ZMK firmware share one vendor and product number, so the name tells them apart. Over Bluetooth such a keyboard
  has a different name and serial number than over USB, so it needs a line for each.
- Two keyboards of the same model get a line each if they have a serial number; otherwise they share one. With QMK they have one
  when the firmware sets `SERIAL_NUMBER` or `SERIAL_NUMBER_USE_HARDWARE_ID`.

### A tablet for another monitor

`input.monitor` maps the pen or the touchscreen of a laptop to the monitor beside it. Two things then differ from drawing on the
panel itself, and each has a setting:

```lua
local PEN = "Wacom HID 5256 Pen"
input(PEN, {monitor = "DP-1", map_keep_shape = true})               -- a circle stays a circle
input(PEN, {monitor = "DP-1", map_size = "actual"})                 -- 1 cm of hand movement is 1 cm on the monitor
input(PEN, {monitor = "DP-1", map_size = "50%x50%", map_position = "0,0"})
bind("super+p", "shalec wm --map-position pointer")                 -- moves the area to where you draw
```

- `map_keep_shape` uses the largest area of the device that has the shape of the monitor, or of its mapped area, starting from the
  top-left corner. All of the monitor stays within reach. In the strip left over, the pen stays at the edge. Leave it off for the
  touchscreen of the monitor itself: your finger must reach what is under it.
- `map_size = "actual"` uses the physical size in mm of the device and of the monitor. `shalec config -i` rejects it for a device or
  monitor that does not report its size; after a config load, the log says so and the device covers its whole monitor. With this
  size the shape is right too. A device that is larger than the monitor reaches all of it from its top-left area.
- [`wm --map-position`](ipc.md#wm-for-shale-itself) moves the area around the pointer or the focused window. That position wins over
  `map_position` until `map_position` is set again. It survives a reload, a disconnect, a mode change and a scale change, but not a
  restart of shale.
- The area is shown for one second when it changes, in `drop_preview.color`, but never while you draw.
- A stroke in progress stays where it is: a change applies when the pen next comes near, or after all fingers have lifted.
- A mapped area needs one monitor: that of `input.monitor` or `input.tablet_monitor`, or the only one connected. A tablet mapped to
  the whole layout has no area. There, `map_keep_shape` uses the shape of the whole layout; rejecting it instead would make the
  setting come and go with a monitor.
- On a monitor with a `transform`, the device rotates with it.

### Turning devices off

`input.enabled = false` turns a device off, and `input.disable_with_mouse` turns it off only while a mouse is connected. A device
with keys stays on, including a mouse whose receiver is also a keyboard. A keyboard with mouse keys counts as a mouse. This binding
turns the touchpad off and on:

```lua
bind("XF86TouchpadToggle", function()
    local off = shale.run("config", "-i", "type:touchpad", "input.enabled") == "false"
    shale.run("config", "-i", "type:touchpad", "input.enabled", tostring(off))
end)
```

The device types are `keyboard`, `pointer`, `touchpad`, `touch`, `tablet`, `tablet_pad` and `switch`; a pointer that supports
tapping is a `touchpad`. `shalec query --devices` shows the name and type of each device. An `input()` option that the device lacks
appears in its `unsupported` list, and once in the log.

A cursor change applies immediately, also over an X11 window that sets no cursor and in a remote desktop. Running applications keep
their own cursor, and applications started later get `XCURSOR_THEME` and `XCURSOR_SIZE`.

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `keyboard.rules` | XKB string | empty | - | XKB rules; empty uses `XKB_DEFAULT_RULES` |
| `keyboard.model` | XKB string | empty | - | XKB model; empty uses the environment |
| `keyboard.layout` | XKB string | empty | - | Comma-separated XKB layouts, such as `us,de` |
| `keyboard.variant` | XKB string | empty | - | XKB variants, one per layout |
| `keyboard.options` | XKB string | empty | - | XKB options, such as `caps:escape` |
| `keyboard.repeat_rate` | integer Hz | `25` | - | Repeats per second of a held key in applications; `0` turns key repeat off |
| `keyboard.numlock` | boolean | `false` | - | Turns Num Lock on when a keyboard appears, at startup or when it is connected; a reload does not |
| `keyboard.repeat_delay_ms` | integer ms | `600` | - | How long a key is held before it repeats in applications |
| `input.tap_to_click` | boolean | `true` | - | A tap on the touchpad is a click |
| `input.drag_lock` | boolean | empty | - | A drag started with a tap continues for a moment after the finger lifts |
| `input.natural_scroll` | boolean | empty | - | Natural scrolling: the content moves with the fingers or the wheel |
| `input.left_handed` | boolean | empty | - | Swaps the left and right buttons |
| `input.accel_speed` | number | empty | - | Pointer acceleration, -1 to 1 |
| `input.accel_profile` | enum | empty | - | Pointer acceleration profile: `adaptive` or `flat` |
| `input.scroll_method` | enum | empty | - | How the device scrolls: `none`, `two_finger`, `edge` or `on_button_down` |
| `input.scroll_speed` | number | `1` | - | Multiplier for the distance of each scroll, 0 to 100 |
| `input.click_method` | enum | empty | - | Which button a touchpad press is: `button_areas` (by position), `clickfinger` (by the number of fingers) or `none` |
| `input.middle_emulation` | boolean | empty | - | Pressing the left and right buttons together is a middle click |
| `input.disable_while_typing` | boolean | empty | - | The touchpad is ignored while you type |
| `input.monitor` | monitor name | empty | - | The monitor that a touchscreen or drawing tablet maps to, by name, connector or identity. Empty: the monitor that the device reports; otherwise the only monitor, or the laptop panel for a touchscreen, and `input.tablet_monitor` for a tablet |
| `input.map_keep_shape` | boolean | `false` | - | Keeps the device's shape when it maps to a monitor of another shape, so a circle stays a circle; see [a tablet for another monitor](#a-tablet-for-another-monitor) |
| `input.map_size` | size | empty | - | How much of its monitor a touchscreen or tablet covers: `actual` for its physical size, or `WIDTHxHEIGHT`, each in px or % of the monitor. Empty: the whole monitor. A larger size is cut to the monitor |
| `input.map_position` | position | `50%,50%` | - | Where the mapped area of a touchscreen or tablet lies on its monitor, in the form of the `position` of a [rule](windows.md): `X,Y`, each in px or % of the free space. `-20,-40` counts from the right and bottom edges |
| `input.enabled` | boolean | `true` | - | Whether a mouse, touchpad, touchscreen or drawing tablet works |
| `input.disable_with_mouse` | boolean | `false` | - | The device is ignored while a mouse is connected. A mouse itself has no such option |
| `gestures.follow_fingers` | boolean | `false` | - | A three-finger swipe to the side pulls in the next workspace, or moves the [columns](windows.md#columns-layout) or the view of a [canvas](windows.md#canvas-layout), following the fingers; see [gestures](ipc.md) |
| `input.tablet_monitor` | monitor name | empty | - | The monitor that drawing tablets map to, by name, connector or identity; empty: all monitors |
| `cursor.theme` | XCursor theme | empty | - | XCursor theme of the cursor. Applications started later get it as `XCURSOR_THEME`. Empty: the libxcursor default |
| `cursor.size` | integer px | `24` | - | Cursor size, 8 to 256. Applications started later get it as `XCURSOR_SIZE` |

## Monitors and zoom

[Monitors and workspaces](monitors.md) explains these settings in context, and `monitor()` for mode, scale and position.

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `monitor.primary` | list of monitors | empty | - | Primary monitor candidates, best first, each by name, connector or `MAKE:MODEL:SERIAL`: `{"desk", "laptop"}`, or `"desk; laptop"` over IPC. The first connected one is primary. When none is connected, or without a list, the top-left monitor (by position) is primary. A sleeping monitor stays primary; a mirror never is. At startup the primary monitor is also the first `wl_output`, which some applications use for fullscreen |
| `zoom.max` | number | `1` | - | Highest zoom level, 1 to 8; `1` turns zoom off |
| `zoom.duration_ms` | integer ms | `0` | - | Duration of a change to a new zoom level, 0 to 10000; `0`: immediate |
| `zoom.curve` | curve | `ease-out` | - | Easing curve of a zoom level change: `linear`, `ease-out` or `cubic-bezier(X1,Y1,X2,Y2)`, as the `curve` of an `animation()` |
| `zoom.follow` | `edge`, `center` | `edge` | - | How the zoomed view follows the pointer: `edge` moves it when the pointer nears its edge, `center` keeps the pointer in the middle of the monitor nearest the middle of the layout |
| `zoom.smoothing` | integer ms | `0` | - | How long the zoomed view takes to catch up with the pointer, 0 to 10000; `0`: it moves with the pointer |
| `underscan.top` | integer px | `0` | monitor | Free space at the top edge of the monitor, above the bars |
| `underscan.right` | integer px | `0` | monitor | Free space at the right edge of the monitor |
| `underscan.bottom` | integer px | `0` | monitor | Free space at the bottom edge of the monitor |
| `underscan.left` | integer px | `0` | monitor | Free space at the left edge of the monitor |
| `tilt` | number | `0` | monitor | Rotates the image of a monitor clockwise, -5 to 5 degrees |
| `hdr` | boolean | `false` | monitor | Drives a monitor in HDR, if it supports it |
| `sdr_brightness` | number | `203` | monitor | Brightness of SDR white on an HDR monitor, in nits, 80 to 1000. HDR windows keep their own brightness |
| `render.allow_tearing` | boolean | `false` | workspace | A fullscreen application that asks for tearing gets it: each frame shows immediately, even in the middle of a refresh |

## Tree, layout, navigation, and pointer

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `border_width` | integer px | `2` | workspace | Width of window borders and of the drop preview; `0`: no border |
| `outer_gap` | integer px | `0` | workspace | Gap between the windows and the edge of the monitor. At the first and last column of the columns layout it is at least half of `inner_gap`. Gaps shrink where a window has no room |
| `inner_gap` | integer px | `0` | workspace | Gap between two adjacent windows |
| `split_ratio` | number | `0.5` | - | Share of a new split that the first of its two windows gets |
| `borderless_monocle` | boolean | `true` | workspace | No border in the `monocle` layout |
| `gapless_monocle` | boolean | `true` | workspace | No gap at the edge of the monitor in the `monocle` layout |
| `focused_border_color` | colors | `#5CC4C4` | workspace | Border color of the focused window: one color or a [gradient](windows.md#borders) |
| `unfocused_border_color` | colors | `#2F4256` | workspace | Border color of windows without focus |
| `urgent_border_color` | colors | `#E5533D` | workspace | Border color of an urgent window |
| `marked_border_color` | color or none | empty | workspace | Color added to the border of a marked window, beside its focus color |
| `protected_border_color` | color or none | empty | workspace | Color added to the border of a protected window, beside its focus color |
| `sticky_border_color` | color or none | empty | workspace | Color added to the border of a sticky window, beside its focus color |
| `floating_border_color` | color or none | empty | workspace | Color added to the border of a floating window, beside its focus color |
| `recording_border_color` | color or none | empty | workspace | Color added to the border of a window that an application records, alone or with its monitor, beside its focus color |
| `private_border_color` | color or none | empty | workspace | Color added to the border of a [private window](windows.md#private-windows), beside its focus color |
| `keyboard_grabbed_border_color` | color or none | empty | workspace | Color added to the border of a window that also receives the keys of key bindings, beside its focus color |
| `maximized_border_color` | color or none | empty | workspace | Color added to the border of a maximized window, beside its focus color |
| `keeps_awake_border_color` | color or none | empty | workspace | Color added to the border of a window that keeps the session awake, beside its focus color |
| `monitor_focused_border_color` | color or none | empty | workspace | Replaces `unfocused_border_color` for the window that gets the focus when you switch to its monitor |
| `unresponsive_border_color` | color or none | empty | workspace | Replaces the focus color for a window whose application does not respond |
| `border.fade_ms` | integer ms | `0` | workspace | Duration of a border color transition, 0 to 10000; `0`: immediate |
| `border.turn_ms` | integer ms | `0` | workspace | Duration of one rotation of the focused window's gradient, 0 to 600000; `0`: the gradient stands still |
| `preselect.color` | color | `#5CC4C4` | workspace | Color of the area that a preselection reserves |
| `preselect.fill_alpha` | number | `0.12` | workspace | Opacity of the inside of a preselected area, 0 to 1 |
| `floating.width_ratio` | number | `0.5` | workspace | Width of a window that floats for the first time, as a share of the subspace. An invalid value counts as the default |
| `floating.height_ratio` | number | `0.6` | workspace | Height of a window that floats for the first time, as a share of the subspace. An invalid value counts as the default |
| `floating.snap` | boolean | `false` | workspace | A floating window dragged to an edge of the monitor [fills that half of it](windows.md#snapping-to-half-of-the-monitor) |
| `tabs.enabled` | boolean | `false` | workspace | Windows can share a tile as [tabs](windows.md#tabs) |
| `tabs.new_window` | `join`, `beside` | `join` | workspace | Where a new window goes: `join` makes it a tab in the focused tab row, `beside` gives it a tile beside the row |
| `tabs.height` | integer px | `18` | workspace | Height of the tab row, 0 to 200. `0` hides the row, and the tabs still work |
| `tabs.drawn_by` | `shale`, `shell` | `shale` | workspace | Who draws the tab row: `shale`, or `shell`, which leaves the space free for the desktop shell to draw |
| `tabs.focused_color` | color or none | empty | workspace | Color of the focused tab. Empty: the first color of `focused_border_color` |
| `tabs.shown_color` | color or none | empty | workspace | Color of the visible tab in a tab row without focus. Empty: the first color of `unfocused_border_color` |
| `tabs.hidden_color` | color or none | empty | workspace | Color of hidden tabs. Empty: the first color of `unfocused_border_color` at half opacity |
| `tabs.urgent_color` | color or none | empty | workspace | Color of the tab of an urgent window. Empty: the first color of `urgent_border_color` |
| `layout.default` | `tree`, `monocle`, `columns`, `canvas` or a name | `tree` | workspace | Layout of a subspace: `tree` (tiles in a split tree), `monocle` (one window at a time), [`columns`](windows.md#columns-layout) (scrolling columns), [`canvas`](windows.md#canvas-layout) (windows on an area larger than the monitor), or the name of a [Lua layout](lua.md#layouts) |
| `layout.span` | boolean | `false` | workspace | Makes the workspace a [spanning workspace](monitors.md#spanning-workspaces): a new window goes to an empty monitor, the columns of the `columns` layout [run across all monitors](windows.md#columns-over-several-monitors), and the windows of the `canvas` layout share [one canvas](windows.md#one-canvas-over-several-monitors) |
| `columns.width` | number | `0.5` | workspace | Width of a new column, as a share of the subspace, 0.05 to 1 |
| `columns.widths` | widths | `1/3 1/2 2/3 1` | workspace | Column widths that `node -r next` and `node -r prev` step through |
| `canvas.width` | number | `0.5` | workspace | Width of a new window on a [canvas](windows.md#canvas-layout), as a share of the subspace, 0.05 to 1 |
| `canvas.height` | number | `1` | workspace | Height of a new window on a [canvas](windows.md#canvas-layout), as a share of the subspace, 0.05 to 1 |
| `canvas.free_placement` | boolean | `false` | workspace | A window on a [canvas](windows.md#canvas-layout) stays where you drop it, and `node -v DX DY` and `node --place` move it freely. Off: it goes to a side of another window |
| `layout.min_window_width` | integer px | `80` | workspace | Minimum tile width, clamped to 0 to 10000. A split that would make a narrower tile is rejected, and a new window without room floats |
| `layout.min_window_height` | integer px | `60` | workspace | Minimum tile height, clamped to 0 to 10000 |
| `layout.min_window_width_ratio` | number | `0.10` | workspace | Minimum tile width as a share of the monitor. The larger of this and `layout.min_window_width` applies |
| `layout.min_window_height_ratio` | number | `0.10` | workspace | Minimum tile height as a share of the monitor. The larger of this and `layout.min_window_height` applies |
| `navigation.cross_monitor` | boolean | `false` | workspace | `node -f DIR` moves on to the next monitor when no window is on that side |
| `focus_follows_pointer` | boolean | `false` | - | The pointer gives keyboard focus to the window it enters |
| `pointer_follows_focus` | boolean | `false` | - | A keyboard focus change moves the pointer to the center of the focused window |
| `pointer_follows_monitor` | boolean | `false` | - | A change of the focused monitor moves the pointer to the center of that monitor |
| `pointer.modifier` | enum | `super` | - | Modifier for dragging windows with the mouse: `super`/`hyper`/`mod4`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod3` or `mod5`. A key binding of the same button takes precedence over the three `pointer.*_drag` settings |
| `pointer.left_drag` | enum | `move` | - | What the modifier and the left button do: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer.middle_drag` | enum | `resize_side` | - | What the modifier and the middle button do: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer.right_drag` | enum | `resize_corner` | - | What the modifier and the right button do: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `drop_preview.color` | color | `#5CC4C4` | workspace | Color of the preview that shows where a dragged window will land |
| `drop_preview.fill_alpha` | number | `0.35` | workspace | Opacity of the drop preview over a window, clamped to 0 to 1 |
| `drop_preview.empty_fill_alpha` | number | `0.14` | workspace | Opacity of the drop preview on an empty subspace, clamped to 0 to 1 |
| `drop_preview.empty_scale` | number | `0.72` | workspace | Size of the drop preview on an empty subspace, as a share of the subspace, clamped to 0.1 to 1 |
| `drop_preview.fade_duration_ms` | integer ms | `100` | workspace | How long the drop preview takes to appear, clamped to 0 to 500 |
| `drop_preview.duration_ms` | integer ms | `120` | workspace | How long the drop preview takes to move to its next position, clamped to 0 to 500 |
| `move_step` | integer px | `20` | workspace | How far `node -v DIR` moves a floating window, clamped to 0 to 10000 |

A click, a touch or a pen tap never moves the pointer, and a pointer moved by a focus change gives no focus. When the window and
the monitor change together, `pointer_follows_focus` wins. The three settings `focus_follows_pointer`, `pointer_follows_focus` and
`pointer_follows_monitor` do nothing while the session is locked, the Overview is open, a button, touch or pen drag is held, or a
grab (a popup menu, a drag and drop) is active.

## Effects and animations

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `opacity.enabled` | boolean | `true` | workspace | Whether windows can be translucent at all |
| `opacity.default` | number | `1.0` | workspace | Opacity of windows, clamped to 0 to 1 |
| `blur.enabled` | boolean | `false` | workspace | Turns on blur behind windows. A window also needs a rule, such as `rule("*", {blur = true})` for all windows |
| `blur.strength` | number | `-1` | workspace | Blur strength, 0 to 10; `-1` is full strength |
| `blur.xray` | boolean | `false` | workspace | Each blur shows only the wallpaper, not the windows in between. This costs less |
| `blur.tiled_backdrop` | enum | `wallpaper` | - | What the blur behind a tile shows. `wallpaper`: only the wallpaper, as in SwayFX, also while the tile moves over others; it is computed once, so a change in a neighboring window costs nothing. `exact`: the colors of neighboring tiles also show at its edge, and the blur is computed again in each frame in which they change |
| `blur.ignore_transparent` | boolean | `false` | workspace | No blur where a window is fully transparent |
| `blur.passes` | integer | `3` | - | Number of blur passes, for all windows; more is softer, clamped to 0 to 10 |
| `blur.radius` | integer | `5` | - | Blur radius, for all windows, clamped to 0 to 10 |
| `blur.noise` | number | `0.02` | - | Noise added to the blur, clamped to 0 to 1 |
| `blur.brightness` | number | `0.9` | - | Brightness of the blur, clamped to 0 to 2 |
| `blur.contrast` | number | `0.9` | - | Contrast of the blur, clamped to 0 to 2 |
| `blur.saturation` | number | `1.1` | - | Saturation of the blur, clamped to 0 to 2 |
| `shadow.enabled` | boolean | `false` | workspace | Turns on window shadows. A tile and its shadow end at the edge of the monitor; a floating window and its shadow can extend over the next monitor |
| `shadow.blur_sigma` | number | `20` | workspace | Softness of the shadow's edge; less than 0 counts as 0 |
| `shadow.offset_x` | integer px | `0` | workspace | Horizontal offset of the shadow; positive values move it to the right |
| `shadow.offset_y` | integer px | `0` | workspace | Vertical offset of the shadow; positive values move it down |
| `shadow.color` | color | `#0000007F` | workspace | Color of window shadows |
| `dim_unfocused.strength` | number | `0.0` | workspace | How much windows without focus are dimmed, clamped to 0 to 1 |
| `dim_unfocused.fade_ms` | integer ms | `0` | workspace | Duration of a change in dimming, such as when the focus moves, 0 to 10000; `0`: immediate |
| `dim_unfocused.color` | color | `#000000FF` | workspace | Color used to dim windows without focus |
| `dim_unfocused.urgent_color` | color | `#900000FF` | workspace | Color used to dim an urgent window without focus |
| `corner.radius` | integer px | `0` | workspace | Corner radius of windows; `0`: square corners |
| `animation.profile` | animation name | `default` | workspace | The [animation](lua.md#animations) used for windows |
| `animation.workspace_change` | enum | `none` | - | How the display changes when a key or a command switches the workspace. `none`: each window uses its own animation. `slide`: the old and new workspace slide sideways as one image. `fade`: one fades into the other. See [workspace change animation](monitors.md#workspace-change-animation) |

`animation.layer.<namespace>` sets the animation of a bar or a menu, by the namespace of its layer surface. It can be a glob:
`animation.layer.quickshell-*` applies to all parts of Lattice, the desktop shell with bar and launcher that the maintainer uses with
shale. Lattice is a separate project.

## Scratchpad, bindings, session, and idle

A scratchpad is a window that one key shows above all others and hides again, such as a drop-down terminal.
`scratchpad.command.<name>` is the command that starts the scratchpad of that name.

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `scratchpad.default` | name | empty | - | Scratchpad that `scratchpad toggle` acts on when no name is given |
| `scratchpad.width_ratio` | number | `0.5` | workspace | Width of a scratchpad as a share of the subspace |
| `scratchpad.height_ratio` | number | `0.5` | workspace | Height of a scratchpad as a share of the subspace |
| `bindings.chain_timeout_ms` | integer ms | `1000` | - | How long a key chain waits for its next key |
| `bindings.repeat_delay_ms` | integer ms | `0` | - | How long the keys of a key binding are held before the binding repeats; `0`: no repeat |
| `bindings.repeat_interval_ms` | integer ms | `40` | - | Time between two repeats of a held key binding; `0`: no repeat |
| `overview.style` | enum | `workspaces` | - | Layout of the Overview. `workspaces`: each workspace as a thumbnail of its monitor; `windows`: all windows in lines, grouped by workspace; `switcher`: one line in the middle, for use with a held key. Each window appears as a card, a live preview of the window ([images of each](ipc.md#overview-for-all-windows-at-a-glance)) |
| `overview.min_scale` | number | `0.5` | - | Smallest size of a thumbnail in the Overview, as a share of its monitor (0.05 to 1). When all thumbnails fit at a larger size they are shown larger, so a single workspace is as large as fits. When they do not fit, those at the ends extend past the edge |
| `overview.direction` | enum | `horizontal` | - | Direction of the thumbnails in the Overview: `horizontal` from left to right, or `vertical` from top to bottom, with the names beside them |
| `overview.empty_workspaces` | boolean | `false` | - | The Overview shows every empty workspace. Off: only the current one, plus one after the last window as a place to drop a window |
| `overview.filter` | enum | `all-workspaces` | - | Which windows the Overview shows: `all-workspaces`, `current-workspace` or `current-app`. `current-workspace` is what each monitor shows, and in the `switcher` style only the workspace of the focused monitor |
| `overview.animation` | animation name | `quick` | - | How the Overview opens and closes, and how the window cards in it move |
| `overview.blur` | boolean | `false` | - | Blur behind the window cards in the Overview |
| `overview.select_on_hover` | boolean | `true` | - | The pointer selects the window card in the Overview that it is over |
| `overview.switcher_release_key` | keysym | `Super_L` | - | Releasing this key switches to the selected window in the `switcher` style of the Overview |
| `overview.outer_gap` | integer px | `32` | - | Distance of the Overview from the edge of the monitor and from the bar |
| `overview.inner_gap` | integer px | `20` | - | Gap between windows in the Overview, where they are not shown at their own positions |
| `overview.workspace_gap` | integer px | `32` | - | Gap between the thumbnails in the Overview |
| `overview.workspace_label_height` | integer px | `40` | - | Space in the Overview for the name of a workspace, which a shell draws ([`label`](stream.md#objects)), and in the `switcher` style for the name of a window below its card |
| `overview.max_card_scale` | number | `1.0` | - | Largest scale of a window card in the `windows` and `switcher` styles of the Overview |
| `overview.dim_color` | color | `#000000A0` | - | Color that darkens the wallpaper behind the Overview; in the `switcher` style, the desktop |
| `overview.selection_color` | color | `#5CC4C4FF` | - | Color of the outline around the selected window card in the Overview |
| `overview.selection_width` | integer px | `4` | - | Width of the outline around the selected window card in the Overview, clamped to 1 to 32 |
| `overview.card_fps` | integer | `30` | - | Frames per second of a hidden window whose card the Overview shows (1 to 1000). A recording of the window has no such limit |
| `session.vt_switching` | boolean | `true` | - | Ctrl+Alt+F1 to F12 switch to another text console (TTY) |
| `xwayland.enabled` | boolean | `true` | - | X11 applications can run |
| `idle.dim_color` | color | `#00000090` | - | Color that the `dim` action of `idle()` lays over everything |
| `idle.fade_ms` | integer ms | `500` | - | Duration of the fade of the `dim` action of `idle()`, in and out, up to `60000`; `0`: immediate |
| `idle.power_fade_ms` | integer ms | `500` | - | How long a monitor fades to black before it sleeps, and back when it wakes, also when a program such as wlopm turns it off, up to `60000`; `0`: immediate |
