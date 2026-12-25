# Settings

Every key of `config()`, with its default. **Also for** says whether `config_for()` and `shalec config -m` or `-w` can set it for a
part: `workspace` for one workspace or one monitor, `monitor` only for one monitor, and `-` for neither, which is an error.
[Configuration](configuration.md) says which value counts. `make docs-check` compares this page with the code.

## Types

Every key has a type and a default. An unknown key, or a value that does not fit the type, changes nothing: in `init.lua` the
line is reported and skipped, and `shalec config` returns an error.

| Type | Accepted values |
|---|---|
| integer | decimal digits, 0 or more, in the 32-bit range, or empty. `border_width`, `outer_gap` and `inner_gap` go up to 10000, `tabs.height` to 200, `shadow.offset_x` and `shadow.offset_y` from -10000 to 10000. |
| number | a decimal number (no `nan`, `inf` or hex), or empty |
| boolean | `true`, `false`, `on`, `off`, `1`, `0`, or empty |
| color | `#RRGGBB` or `#RRGGBBAA`; for "color or none" also empty |
| colors | 1 to 8 colors with `,` between them, and after them the angle of the gradient, `0deg` to `360deg`: `#5CC4C4,#C678DD,45deg` |
| widths | 1 to 16 shares of the subspace with spaces between them, more than 0 and up to 1: `1/3 0.5 1` |
| list of monitors | `{"desk", "laptop"}` in Lua, a list in Nix, and one text with `;` between the names over IPC |
| text | any value |

An empty number or boolean is the default. The keys with a name of yours in them (`mirror.<monitor>`, `scratchpad.command.<name>`,
`animation.layer.<namespace>`) take text, the last one the name of an [animation](lua.md#animations). "Clamped" in the tables
below means that a value outside the range counts as the nearest one in it.

## Keyboard and input devices

A change holds for the devices that are connected and for later ones. A keymap that does not compile is refused, and the old
one stays. Virtual keyboards keep their own keymap. `keyboard.repeat_*` is the repeat in applications; binds have
`bindings.repeat_*`. A name in `input.tablet_monitor` that is not there means the whole layout.

An `input.*` setting counts only where the device has the option. An empty value is the default of the device.
`input()` sets them for one device or one type, except `input.tablet_monitor`. With several touch screens or tablets each
one can have its monitor. While that monitor is not there, its touch screen does nothing and its tablet has the whole layout:

```lua
config("input.natural_scroll", true)
input("type:touchpad", {disable_while_typing = true, scroll_speed = 0.6})
input("Logitech G Pro", {accel_profile = "flat", natural_scroll = false})
input("ELAN Touchscreen", {monitor = "eDP-1"})
```

The first word is one of these. The first one that has the option counts:

1. The identity, `VENDOR:PRODUCT:NAME:SERIAL`, as `identity` in `shalec query --devices`. A device without a serial number has
   none at the end. Over Bluetooth it is the address.
2. The `name` in the same list.
3. The name without what the kernel adds for a part of a keyboard, such as `Consumer Control`. The identity has this name too.
4. `type:` and the type.

A keyboard can have its own `layout`, `variant`, `options`, `model` and `rules`. What it does not set is that of `keyboard.*`:

```lua
config("keyboard.layout", "us")
input("3434:0100:Keychron Keychron Q1", {layout = "de"})
input("ZMK Project Corne", {layout = "us,es", options = "grp:alt_shift_toggle"}) -- over USB
input("Corne", {layout = "us,es", options = "grp:alt_shift_toggle"})             -- the same over Bluetooth
```

- One keyboard is often several devices: with QMK the letters come from another one when more than six keys are down. The
  identity and the short name reach all of them.
- All keyboards with ZMK have the same vendor and product number, so the name tells them apart. Over Bluetooth such a keyboard
  has another name and another serial number than over USB. It needs a line for each.
- Two keyboards of one model have a line each when they have a serial number, else they share one. With QMK they have one when
  the firmware sets `SERIAL_NUMBER` or `SERIAL_NUMBER_USE_HARDWARE_ID`.

#### A tablet for another monitor

`input.monitor` sends the pen or the touch of a laptop to the monitor beside it. Two things then differ from drawing on the
panel, and each has a setting:

```lua
local PEN = "Wacom HID 5256 Pen"
input(PEN, {monitor = "DP-1", map_keep_shape = true})               -- a circle stays a circle
input(PEN, {monitor = "DP-1", map_size = "actual"})                 -- 1 cm of the hand is 1 cm on the monitor
input(PEN, {monitor = "DP-1", map_size = "50%x50%", map_position = "0,0"})
bind("super+p", "shalec wm --map-position pointer")                 -- takes the part to where you draw
```

- `map_keep_shape` uses the largest part of the device with the shape of the monitor, or of its part, from the upper left corner.
  All of the monitor stays within reach. The strip that is left over holds the pen at the edge. Leave it off for the touch
  screen of the monitor itself: the finger has to reach what is under it.
- `map_size = "actual"` takes the mm of the device and of the monitor. A device or a monitor that does not say them is refused by
  `shalec config -i`, and after a load the log says it and the device covers all of its monitor. With this size the shape is right
  too. A device that is larger than the monitor reaches all of it from its upper left part.
- [`wm --map-position`](ipc.md#wm--shale-itself) puts the part around the pointer or the focused window. That place wins over
  `map_position` until `config`, also over a reload, an unplug, another mode or another scale, but not over a new start of shale.
- The part shows for a second when it changes, in `drop_preview.color`, and never while somebody draws.
- A line that has begun stays where it is: a change counts when the pen comes near again, or when all fingers were up.
- A part needs one monitor: that of `input.monitor` or `input.tablet_monitor`, or the only one there is. A tablet for the whole
  layout has no part. `map_keep_shape` takes the shape of the whole layout there: refused, it would come and go with a monitor.
- On a monitor with a `transform` the device turns with it.

#### Devices that are off

`input.enabled = false` turns a device off, and `input.disable_with_mouse` only while a mouse is there. A device with keys stays
on, also a mouse whose receiver is a keyboard too. A keyboard with mouse keys counts as a mouse. This key turns the touchpad off
and on:

```lua
bind("XF86TouchpadToggle", function()
    local off = shale.run("config", "-i", "type:touchpad", "input.enabled") == "false"
    shale.run("config", "-i", "type:touchpad", "input.enabled", tostring(off))
end)
```

The types are `keyboard`, `pointer`, `touchpad`, `touch`, `tablet`, `tablet_pad` and `switch`; a pointer that knows taps
is a `touchpad`. `shalec query --devices` has the name and the type of each device. An option of `input()` that the
device lacks is in its `unsupported` list, and once in the log.

The cursor changes at once, also over an X11 window that sets none and in a remote desktop. Programs that run keep their
own cursor, and later ones get `XCURSOR_THEME` and `XCURSOR_SIZE`.

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `keyboard.rules` | XKB string | empty | - | XKB rules; empty inherits `XKB_DEFAULT_RULES` |
| `keyboard.model` | XKB string | empty | - | XKB model; empty inherits the environment |
| `keyboard.layout` | XKB string | empty | - | Comma-separated layouts, e.g. `us,de` |
| `keyboard.variant` | XKB string | empty | - | Per-layout variants |
| `keyboard.options` | XKB string | empty | - | XKB options, e.g. `caps:escape` |
| `keyboard.repeat_rate` | integer Hz | `25` | - | How fast a held key repeats in a program; `0`: not at all |
| `keyboard.numlock` | boolean | `false` | - | Turn Num Lock on when a keyboard appears (at the start, or when it is plugged in); a reload does not |
| `keyboard.repeat_delay_ms` | integer ms | `600` | - | How long a key is held before it repeats in a program |
| `input.tap_to_click` | boolean | `true` | - | A tap on the touchpad is a click |
| `input.drag_lock` | boolean | empty | - | A drag that began with a tap goes on for a moment after the finger lifts |
| `input.natural_scroll` | boolean | empty | - | The content follows the fingers or the wheel |
| `input.left_handed` | boolean | empty | - | Swap the left and the right button |
| `input.accel_speed` | number | empty | - | Pointer acceleration, -1 to 1 |
| `input.accel_profile` | enum | empty | - | `adaptive` or `flat` |
| `input.scroll_method` | enum | empty | - | What scrolls: `none`, `two_finger`, `edge` or `on_button_down` |
| `input.scroll_speed` | number | `1` | - | Factor for the distance of each scroll, 0 to 100 |
| `input.click_method` | enum | empty | - | Which button a press of the touchpad is: `button_areas` (by place), `clickfinger` (by the number of fingers) or `none` |
| `input.middle_emulation` | boolean | empty | - | The left and the right button together are the middle button |
| `input.disable_while_typing` | boolean | empty | - | The touchpad does nothing while you type |
| `input.monitor` | monitor name | empty | - | The monitor that a touch screen or a tablet belongs to, by its name, its connector or its identity. Empty: what the device says, else the only monitor or the one of a laptop for a touch screen, and `input.tablet_monitor` for a tablet |
| `input.map_keep_shape` | boolean | `false` | - | A circle on a tablet or a touch screen is one on a monitor of another shape; see [a tablet for another monitor](#a-tablet-for-another-monitor) |
| `input.map_size` | size | empty | - | How much of its monitor the device covers: `actual` for as large as it really is, or `WIDTHxHEIGHT`, each in px or % of the monitor. Empty: all of it. A larger size is cut to the monitor |
| `input.map_position` | position | `50%,50%` | - | Where that part is, as `position` of a [rule](windows.md): `X,Y`, each in px or % of the free room. `-20,-40` is from the right and bottom edge |
| `input.enabled` | boolean | `true` | - | A mouse, a touchpad, a touch screen or a tablet works |
| `input.disable_with_mouse` | boolean | `false` | - | The device does nothing while a mouse is plugged in or connected. A mouse itself has no such option |
| `gestures.follow_fingers` | boolean | `false` | - | Three fingers to the side pull the next workspace in, or move the [columns](windows.md#the-columns) or the view of a [canvas](windows.md#the-canvas); see [gestures](ipc.md) |
| `input.tablet_monitor` | monitor name | empty | - | The monitor that a tablet draws on, by its name, its connector or its identity; empty: all of them |
| `cursor.theme` | XCursor theme | empty | - | The theme of the cursor. Programs that start later get it as `XCURSOR_THEME`. Empty: the default of libxcursor |
| `cursor.size` | integer px | `24` | - | The size of the cursor, 8 to 256. Programs that start later get it as `XCURSOR_SIZE` |
| `render.allow_tearing` | boolean | `false` | workspace | A fullscreen program that asks for tearing gets it: its picture shows at once, also in the middle of a refresh |

## Tree, layout, navigation, and pointer

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `border_width` | integer px | `2` | workspace | Width of the border of a window and of the drop preview; `0`: no border |
| `zoom.max` | number | `1` | - | The largest level of the zoom, 1 to 8; with 1 there is none |
| `zoom.duration_ms` | integer ms | `0` | - | How long the zoom takes to a new level, 0 to 10000; `0`: it is there at once |
| `zoom.curve` | curve | `ease-out` | - | How the zoom goes to a new level: `linear`, `ease-out` or `cubic-bezier(X1,Y1,X2,Y2)`, as the `curve` of an `animation()` |
| `zoom.follow` | `edge`, `center` | `edge` | - | What the zoom shows: it moves when the pointer is near its edge, or keeps the pointer in the middle |
| `zoom.smoothing` | integer ms | `0` | - | How long the zoom takes to come after the pointer, 0 to 10000; `0`: it moves with it |
| `underscan.top` | integer px | `0` | monitor | Free room at the top edge of the monitor, above the bars |
| `underscan.right` | integer px | `0` | monitor | Free room at the right edge |
| `underscan.bottom` | integer px | `0` | monitor | Free room at the bottom edge |
| `underscan.left` | integer px | `0` | monitor | Free room at the left edge |
| `tilt` | number | `0` | monitor | Turns the picture of a monitor clockwise, -5 to 5 degrees |
| `hdr` | boolean | `false` | monitor | Drives a monitor in HDR, if it can |
| `sdr_brightness` | number | `203` | monitor | Light of white on a monitor in HDR in nits, 80 to 1000. A window with HDR keeps its own |
| `outer_gap` | integer px | `0` | workspace | Gap between the windows and the edge of the monitor. At the first and the last column of the layout `columns` it is at least half of `inner_gap`. Gaps get smaller where a window has no room |
| `inner_gap` | integer px | `0` | workspace | Gap between two windows side by side |
| `split_ratio` | number | `0.5` | - | Share that the first of two windows gets in a new split |
| `borderless_monocle` | boolean | `true` | workspace | No border in the layout `monocle` |
| `gapless_monocle` | boolean | `true` | workspace | No gap at the edge of the monitor in the layout `monocle` |
| `focused_border_color` | colors | `#5CC4C4` | workspace | Border of the focused window: one color or a [gradient](windows.md#borders) |
| `unfocused_border_color` | colors | `#2F4256` | workspace | Border of the other windows |
| `urgent_border_color` | colors | `#E5533D` | workspace | Border of an urgent window |
| `marked_border_color` | color or none | empty | workspace | Shown in the border of a marked window, beside the color of the focus |
| `protected_border_color` | color or none | empty | workspace | The same for a protected window |
| `sticky_border_color` | color or none | empty | workspace | The same for a sticky window |
| `floating_border_color` | color or none | empty | workspace | The same for a floating window |
| `recording_border_color` | color or none | empty | workspace | The same for a window that a program records, itself or with its monitor |
| `private_border_color` | color or none | empty | workspace | The same for a [private window](windows.md#private-windows) |
| `keyboard_grabbed_border_color` | color or none | empty | workspace | The same for a window that gets the keys of the bindings too |
| `maximized_border_color` | color or none | empty | workspace | The same for a maximized window |
| `keeps_awake_border_color` | color or none | empty | workspace | The same for a window that keeps the session awake |
| `monitor_focused_border_color` | color or none | empty | workspace | In place of `unfocused_border_color`, for the window that gets the focus when you go to its monitor |
| `unresponsive_border_color` | color or none | empty | workspace | In place of the color of the focus, for a window whose program does not answer |
| `border.fade_ms` | integer ms | `0` | workspace | How long a border takes to other colors, 0 to 10000; `0`: at once |
| `border.turn_ms` | integer ms | `0` | workspace | How long one turn of the gradient of the focused window takes, 0 to 600000; `0`: it stands still |
| `preselect.color` | color | `#5CC4C4` | workspace | Color of the space that a preselection keeps |
| `preselect.fill_alpha` | number | `0.12` | workspace | How solid the inside of that space is, 0 to 1 |
| `floating.width_ratio` | number | `0.5` | workspace | Width of a window that floats for the first time, as a share of the subspace. A wrong value counts as the default |
| `floating.height_ratio` | number | `0.6` | workspace | Height of a window that floats for the first time, as a share of the subspace. A wrong value counts as the default |
| `floating.snap` | boolean | `false` | workspace | A floating window that is dragged to an edge of the monitor [fills that half](windows.md#half-of-the-monitor) |
| `tabs.enabled` | boolean | `false` | workspace | Windows can share a cell as [tabs](windows.md#tabs) |
| `tabs.new_window` | `join`, `beside` | `join` | workspace | A new window becomes a tab of the row with the focus, or gets a cell beside it |
| `tabs.height` | integer px | `18` | workspace | Height of the row of tabs, 0 to 200. With `0` there is no row, and the tabs work as before |
| `tabs.drawn_by` | `shale`, `shell` | `shale` | workspace | Who draws the row. With `shell` shale keeps its space free and draws nothing there |
| `tabs.focused_color` | color or none | empty | workspace | The tab with the focus. Empty: the first color of `focused_border_color` |
| `tabs.shown_color` | color or none | empty | workspace | The tab that shows, without the focus. Empty: the first color of `unfocused_border_color` |
| `tabs.hidden_color` | color or none | empty | workspace | The other tabs. Empty: the first color of `unfocused_border_color`, half as solid |
| `tabs.urgent_color` | color or none | empty | workspace | The tab of an urgent window. Empty: the first color of `urgent_border_color` |
| `layout.default` | `tree`, `monocle`, `columns`, `canvas` or a name | `tree` | workspace | The layout of a subspace: a tree of tiles, one window at a time, [columns side by side](windows.md#the-columns), [a plane without an end](windows.md#the-canvas), or a [`layout()`](lua.md#layouts) of the config |
| `layout.span` | boolean | `false` | workspace | The monitors of a workspace [are one](monitors.md#workspaces-and-monitors): a new window takes an empty one, and the columns of `columns` [go over all of them](windows.md#columns-over-several-monitors), the windows of `canvas` on [one plane](windows.md#one-canvas-over-several-monitors) |
| `columns.width` | number | `0.5` | workspace | Width of a new column as a share of the subspace, 0.05 to 1 |
| `columns.widths` | widths | `1/3 1/2 2/3 1` | workspace | The steps of `node -r next` and `prev` |
| `canvas.width` | number | `0.5` | workspace | Width of a new window on a [canvas](windows.md#the-canvas) as a share of the subspace, 0.05 to 1 |
| `canvas.height` | number | `1` | workspace | Height of a new window on a [canvas](windows.md#the-canvas) as a share of the subspace, 0.05 to 1 |
| `canvas.free_placement` | boolean | `false` | workspace | A window on a [canvas](windows.md#the-canvas) stays where you drop it, and `node -v DX DY` and `node --place` move it. Off: it goes to a side of another one |
| `layout.min_window_width` | integer px | `80` | workspace | The least width of a tile, clamped to 0–10000. A split that would make a smaller one is refused, and a new window without room floats |
| `layout.min_window_height` | integer px | `60` | workspace | The least height of a tile, clamped to 0–10000 |
| `layout.min_window_width_ratio` | number | `0.10` | workspace | The least width of a tile as a share of the monitor. The larger of the two counts |
| `layout.min_window_height_ratio` | number | `0.10` | workspace | The least height of a tile as a share of the monitor |
| `navigation.cross_monitor` | boolean | `false` | workspace | `node -f DIR` goes on to the next monitor when no window is on that side |
| `focus_follows_pointer` | boolean | `false` | - | The pointer gives keyboard focus to a window it enters |
| `pointer_follows_focus` | boolean | `false` | - | A keyboard focus change moves the pointer to the center of the focused window |
| `pointer_follows_monitor` | boolean | `false` | - | A monitor focus change moves the pointer to the center of that monitor |
| `pointer.modifier` | enum | `super` | - | `super`/`hyper`/`mod4`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod3` or `mod5`. A bind of the same button wins over the three `pointer.*_drag` |
| `pointer.left_drag` | enum | `move` | - | Modifier and the left button: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer.middle_drag` | enum | `resize_side` | - | Modifier and the middle button, the same words |
| `pointer.right_drag` | enum | `resize_corner` | - | Modifier and the right button, the same words |
| `drop_preview.color` | color | `#5CC4C4` | workspace | Color of the preview that shows where a dragged window goes |
| `drop_preview.fill_alpha` | number | `0.35` | workspace | How solid the preview is over a window, clamped to 0–1 |
| `drop_preview.empty_fill_alpha` | number | `0.14` | workspace | How solid it is on an empty subspace, clamped to 0–1 |
| `drop_preview.empty_scale` | number | `0.72` | workspace | How large it is on an empty subspace, as a share of it, clamped to 0.1–1 |
| `drop_preview.fade_duration_ms` | integer ms | `100` | workspace | How long the preview takes to appear, clamped to 0–500 |
| `drop_preview.duration_ms` | integer ms | `120` | workspace | How long the preview takes to its next place, clamped to 0–500 |
| `move_step` | integer px | `20` | workspace | How far `node -v DIR` moves a floating window, clamped to 0–10000 |

A click, a touch or a pen tap never moves the pointer, and a pointer that a focus change moved
gives no focus. When the window and the monitor change together, `pointer_follows_focus` wins. The
three keys do nothing while the session is locked, the Overview is open, or a button, a touch or pen
drag, or a grab (a popup menu, a drag and drop) is held.

## Effects and animations

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `opacity.enabled` | boolean | `true` | workspace | Whether windows can be translucent at all |
| `opacity.default` | number | `1.0` | workspace | Opacity of the windows, clamped to 0–1 |
| `blur.enabled` | boolean | `false` | workspace | Enable the blur behind windows. A window also needs a rule: `rule("*", {blur = true})` for all of them |
| `blur.strength` | number | `-1` | workspace | How strong the blur is, 0 to 10. `-1` is full strength |
| `blur.xray` | boolean | `false` | workspace | Each blur shows only the wallpaper, not the windows between. That costs less |
| `blur.tiled_backdrop` | enum | `wallpaper` | - | `wallpaper`: a tile blurs only the wallpaper, as in SwayFX, also while it moves over others. That is calculated once, so a change of a window beside it costs nothing. `exact`: the colors of the tiles beside it are in its edge too, and the blur is calculated again in each frame in which they change |
| `blur.ignore_transparent` | boolean | `false` | workspace | No blur where a window is fully transparent |
| `blur.passes` | integer | `3` | - | How often the blur runs, for all windows; more is softer, clamped to 0–10 |
| `blur.radius` | integer | `5` | - | Radius of the blur, for all windows, clamped to 0–10 |
| `blur.noise` | number | `0.02` | - | Blur noise, clamped to 0–1 |
| `blur.brightness` | number | `0.9` | - | Blur brightness, clamped to 0–2 |
| `blur.contrast` | number | `0.9` | - | Blur contrast, clamped to 0–2 |
| `blur.saturation` | number | `1.1` | - | Blur saturation, clamped to 0–2 |
| `shadow.enabled` | boolean | `false` | workspace | Enable window shadows. A tile and its shadow end at the edge of the monitor; a floating window and its shadow can lie over the next one |
| `shadow.blur_sigma` | number | `20` | workspace | How soft the edge of the shadow is; less than 0 counts as 0 |
| `shadow.offset_x` | integer px | `0` | workspace | How far the shadow is to the right |
| `shadow.offset_y` | integer px | `0` | workspace | How far the shadow is down |
| `shadow.color` | color | `#0000007F` | workspace | Color of the shadow |
| `dim_unfocused.strength` | number | `0.0` | workspace | How much the windows without the focus are dimmed, clamped to 0–1 |
| `dim_unfocused.fade_ms` | integer ms | `0` | workspace | How long the dimming takes to change, for example when the focus goes, 0 to 10000; `0`: at once |
| `dim_unfocused.color` | color | `#000000FF` | workspace | The color of the dimming |
| `dim_unfocused.urgent_color` | color | `#900000FF` | workspace | The same for an urgent window |
| `corner.radius` | integer px | `0` | workspace | Radius of the corners; `0`: square |
| `animation.profile` | animation name | `default` | workspace | The [animation](lua.md#animations) of the windows |
| `animation.workspace_change` | enum | `none` | - | How a key or a command changes the workspace. `none`: each window by its own animation. `slide`: the old and the new workspace move to the side as one picture. `fade`: one fades into the other. See [a change of the workspace](monitors.md#a-change-of-the-workspace) |

`animation.layer.<namespace>` is the animation of a bar or a menu, by the namespace of its layer surface. It can be a glob:
`animation.layer.lattice-*` is for all parts of lattice, the bar and launcher that the maintainer uses with shale.

## Scratchpad, bindings, session, and idle

| Key | Type | Default | Also for | Meaning / effective constraints |
| --- | --- | --- | --- | --- |
| `scratchpad.default` | name | empty | - | The scratchpad that `scratchpad toggle` without a name takes |
| `scratchpad.width_ratio` | number | `0.5` | workspace | Width of a scratchpad as a share of the subspace |
| `scratchpad.height_ratio` | number | `0.5` | workspace | Height of a scratchpad as a share of the subspace |
| `bindings.chain_timeout_ms` | integer ms | `1000` | - | How long a chain waits for its next key |
| `bindings.repeat_delay_ms` | integer ms | `0` | - | How long the key of a bind is held before the bind repeats; `0`: it does not repeat |
| `bindings.repeat_interval_ms` | integer ms | `40` | - | Time between two repeats; `0`: no repeat |
| `overview.style` | enum | `workspaces` | - | `workspaces`: each workspace is a small copy of its monitor; `windows`: all windows in lines, those of a workspace together; `switcher`: one line in the middle, for a held key ([pictures of each](ipc.md#overview--all-windows-at-a-glance)) |
| `overview.min_scale` | number | `0.5` | - | The least size of a small workspace, as a part of its monitor (0.05 to 1). When all of them fit larger than this they are larger, so one workspace alone is as large as fits. When they do not fit, the ones at the ends are past the edge |
| `overview.direction` | enum | `horizontal` | - | The small workspaces from left to right, or `vertical`: from top to bottom, with the names beside them |
| `overview.empty_workspaces` | boolean | `false` | - | Show each empty workspace. Without it only the current one, and one after the last window as a place to drop a window |
| `overview.filter` | enum | `all-workspaces` | - | `all-workspaces`, `current-workspace`, or `current-app`. `current-workspace` is what each monitor shows, and in the style `switcher` only the workspace of the focused monitor |
| `overview.animation` | animation name | `quick` | - | How the Overview opens and closes, and how its cards move |
| `overview.blur` | boolean | `false` | - | Blur behind cards |
| `overview.select_on_hover` | boolean | `true` | - | The pointer selects the card that it is on |
| `overview.switcher_release_key` | keysym | `Super_L` | - | The release of this key takes the selected window in the style `switcher` |
| `overview.outer_gap` | integer px | `32` | - | Distance to the edge of the monitor, and to the bar |
| `overview.inner_gap` | integer px | `20` | - | Gap between the windows, where they are not in their own places |
| `overview.workspace_gap` | integer px | `32` | - | Gap between the workspaces |
| `overview.workspace_label_height` | integer px | `40` | - | Room for the name of a workspace, which a shell draws ([`label`](stream.md#objects)), and in the style `switcher` for that of a window below its card |
| `overview.max_card_scale` | number | `1.0` | - | The largest scale of a window in the styles `windows` and `switcher` |
| `overview.dim_color` | color | `#000000A0` | - | What darkens the wallpaper behind the cards; in the style `switcher`, the desktop |
| `overview.selection_color` | color | `#5CC4C4FF` | - | The line around the selected card |
| `overview.selection_width` | integer px | `4` | - | Width of that line, clamped to 1–32 |
| `overview.card_fps` | integer | `30` | - | Frames per second of a hidden window whose card the Overview shows (1 to 1000). A recording of the window has no such limit |
| `session.vt_switching` | boolean | `true` | - | Ctrl+Alt+F1 to F12 go to another text console |
| `xwayland.enabled` | boolean | `true` | - | X11 programs can run |
| `monitor.primary` | list of monitors | empty | - | Primary monitor, the best one first, each by name, connector or `MAKE:MODEL:SERIAL`: `{"desk", "laptop"}`, and over IPC `"desk; laptop"`. The first one in use is primary. When none is, or without a list, it is the top-left monitor (position order). A monitor that sleeps stays primary, a mirror never is. When shale starts it is also the first `wl_output`, which some programs take for fullscreen |
| `idle.dim_color` | color | `#00000090` | - | The color that `dim` of `idle()` puts over everything |
| `idle.fade_ms` | integer ms | `500` | - | How long `dim` takes, and its end, up to `60000`; `0`: at once |
| `idle.power_fade_ms` | integer ms | `500` | - | How long a monitor fades to black before it sleeps, and back when it wakes, also by a program such as wlopm, up to `60000`; `0`: at once |

`scratchpad.command.<name>` is the command that starts the scratchpad of that name.
