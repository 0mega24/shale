# Settings

Every key of `config()`, with its default. `config_for()` sets one for a monitor or a workspace, and
[Configuration](configuration.md) says which value counts. `make docs-check` compares this page with the code.

## Types

Every key has a type and a default. An unknown key, or a value that does not fit the type, changes nothing: in `init.lua` the
line is reported and skipped, and `shalec config` returns an error.

| Type | Accepted values |
|---|---|
| integer | decimal digits, 0 or more, in the 32-bit range, or empty. `border_width`, `window_gap` and `window_gap_inner` go up to 10000, `shadow.offset_x` and `shadow.offset_y` from -10000 to 10000. |
| number | a decimal number (no `nan`, `inf` or hex), or empty |
| boolean | `true`, `false`, `on`, `off`, `1`, `0`, or empty |
| color | `#RRGGBB` or `#RRGGBBAA`; for "color or none" also empty |
| colors | 1 to 8 colors with `,` between them, and after them the angle of the gradient, `0deg` to `360deg`: `#5CC4C4,#C678DD,45deg` |
| widths | 1 to 16 shares of the subspace with spaces between them, more than 0 and up to 1: `1/3 0.5 1` |
| list of monitors | `{"desk", "laptop"}` in Lua, a list in Nix, and one text with `;` between the names over IPC |
| text | any value |

An empty number or boolean is the default. The keys with a name of yours in them (`mirror.<monitor>`, `scratchpad.profile_<name>`,
`animation.layer.<namespace>`) take text. "Clamped" in the tables below means that a value outside the range counts as the
nearest one in it.

## Keyboard and input devices

A change holds for the devices that are connected and for later ones. A keymap that does not compile is refused, and the old
one stays. Virtual keyboards keep their own keymap. `keyboard.repeat_*` is the repeat in applications; binds have
`bindings.repeat_*`. An output name in `input.tablet_output` that is not there means the whole layout.

An `input.*` setting counts only where the device has the option. An empty value is the default of the device.
`input()` sets them for one device or one type, except `input.tablet_output`:

```lua
config("input.natural_scroll", true)
input("type:touchpad", {disable_while_typing = true, scroll_speed = 0.6})
input("Logitech G Pro", {accel_profile = "flat", natural_scroll = false})
```

The types are `keyboard`, `pointer`, `touchpad`, `touch`, `tablet`, `tablet_pad` and `switch`; a pointer that knows taps
is a `touchpad`. `shalec query --devices` has the name and the type of each device. An option of `input()` that the
device lacks is in its `unsupported` list, and once in the log.

The cursor changes at once, also over an X11 window that sets none and in a remote desktop. Programs that run keep their
own cursor, and later ones get `XCURSOR_THEME` and `XCURSOR_SIZE`.

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `keyboard.rules` | XKB string | empty | XKB rules; empty inherits `XKB_DEFAULT_RULES` |
| `keyboard.model` | XKB string | empty | XKB model; empty inherits the environment |
| `keyboard.layout` | XKB string | empty | Comma-separated layouts, e.g. `us,de` |
| `keyboard.variant` | XKB string | empty | Per-layout variants |
| `keyboard.options` | XKB string | empty | XKB options, e.g. `caps:escape` |
| `keyboard.repeat_rate` | integer Hz | `25` | Application key repeat rate; `0` disables client repeat |
| `keyboard.numlock` | boolean | `false` | Turn Num Lock on when a keyboard appears (startup and hotplug); reloads leave it alone |
| `keyboard.repeat_delay_ms` | integer ms | `600` | Application key repeat delay |
| `input.tap_to_click` | boolean | `true` | A tap on the touchpad is a click |
| `input.drag_lock` | boolean | empty | A drag that began with a tap goes on for a moment after the finger lifts |
| `input.natural_scroll` | boolean | empty | The content follows the fingers or the wheel |
| `input.left_handed` | boolean | empty | Swap the left and the right button |
| `input.accel_speed` | number | empty | Pointer acceleration, -1 to 1 |
| `input.accel_profile` | enum | empty | `adaptive` or `flat` |
| `input.scroll_method` | enum | empty | What scrolls: `none`, `two_finger`, `edge` or `on_button_down` |
| `input.scroll_speed` | number | `1` | Factor for the distance of each scroll, 0 to 100 |
| `input.click_method` | enum | empty | Which button a press of the touchpad is: `button_areas` (by place), `clickfinger` (by the number of fingers) or `none` |
| `input.middle_emulation` | boolean | empty | The left and the right button together are the middle button |
| `input.disable_while_typing` | boolean | empty | The touchpad does nothing while you type |
| `gestures.follow` | boolean | `false` | Three fingers to the side pull the next workspace in, or move a [row of columns](windows.md#the-scrolling-layout) or the view of a [canvas](windows.md#the-canvas); see [gestures](ipc.md) |
| `input.tablet_output` | output name | empty | Map tablets to one output; empty uses the whole layout |
| `cursor.theme` | XCursor theme | empty | Compositor cursor theme, exported as `XCURSOR_THEME` to clients started later; empty uses the libxcursor default |
| `cursor.size` | integer px | `24` | Cursor size, 8 to 256, exported as `XCURSOR_SIZE` to clients started later |
| `render.allow_tearing` | boolean | `false` | Let fullscreen tearing hints request asynchronous commits |

## Tree, layout, navigation, and pointer

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `border_width` | integer px | `2` | Window and feedback border width; `0` hides the border |
| `zoom.max` | number | `1` | The largest level of the zoom, 1 to 8; with 1 there is none |
| `zoom.duration_ms` | integer ms | `0` | How long the zoom takes to a new level, 0 to 10000; `0`: it is there at once |
| `zoom.curve` | curve | `ease-out` | How the zoom goes to a new level: `linear`, `ease-out` or `cubic-bezier(X1,Y1,X2,Y2)`, as the `curve` of a `profile()` |
| `zoom.follow` | `edge`, `center` | `edge` | What the zoom shows: it moves when the pointer is near its edge, or keeps the pointer in the middle |
| `zoom.smoothing` | integer ms | `0` | How long the zoom takes to come after the pointer, 0 to 10000; `0`: it moves with it |
| `underscan.top` | integer px | `0` | Top output inset, before panel reservations |
| `underscan.right` | integer px | `0` | Right output inset |
| `underscan.bottom` | integer px | `0` | Bottom output inset |
| `underscan.left` | integer px | `0` | Left output inset |
| `tilt` | number | `0` | Turns the picture of a monitor clockwise, -5 to 5 degrees |
| `hdr` | boolean | `false` | Drives a monitor in HDR, if it can |
| `sdr_brightness` | number | `203` | Light of white on a monitor in HDR in nits, 80 to 1000. A window with HDR keeps its own |
| `window_gap` | integer px | `0` | Outer edge gap. At the ends of a row in the layout `scroll` it is at least half of `window_gap_inner`. Gaps get smaller where a window has no room |
| `window_gap_inner` | integer px | `0` | Total gap across a sibling split fence |
| `split_ratio` | number | `0.5` | Initial split ratio for newly created nodes |
| `borderless_monocle` | boolean | `true` | Remove borders in monocle |
| `gapless_monocle` | boolean | `true` | Remove outer gaps in monocle |
| `focused_border_color` | colors | `#5CC4C4` | Focused window border: one color or a [gradient](windows.md#borders) |
| `normal_border_color` | colors | `#2F4256` | Unfocused window border |
| `urgent_border_color` | colors | `#E5533D` | Urgent window border |
| `marked_border_color` | color or none | empty | Shown in the border of a marked window, beside the color of the focus |
| `locked_border_color` | color or none | empty | The same for a locked window |
| `sticky_border_color` | color or none | empty | The same for a sticky window |
| `floating_border_color` | color or none | empty | The same for a floating window |
| `border.fade_ms` | integer ms | `0` | How long a border takes to other colors, 0 to 10000; `0`: at once |
| `border.turn_ms` | integer ms | `0` | How long one turn of the gradient of the focused window takes, 0 to 600000; `0`: it stands still |
| `presel_feedback_color` | color | `#5CC4C4` | Preselection outline/fill base |
| `presel_feedback_fill_alpha` | number | `0.12` | Preselection fill alpha |
| `floating.width_ratio` | number | `0.5` | Initial floating width; invalid ratios fall back to default |
| `floating.height_ratio` | number | `0.6` | Initial floating height; invalid ratios fall back to default |
| `layout.mode` | `tiled`, `monocle`, `scroll`, `canvas` or a name | `tiled` | The layout of a subspace: a tree of tiles, one window at a time, [a row of columns](windows.md#the-scrolling-layout), [a plane without an end](windows.md#the-canvas), or a [`layout()`](lua.md#layouts) of the config |
| `layout.span` | boolean | `false` | The monitors of a workspace [are one](monitors.md#workspaces-and-monitors): a new window takes an empty one, and the columns of `scroll` are [one row](windows.md#one-row-over-several-monitors) over all of them, the windows of `canvas` on [one plane](windows.md#one-canvas-over-several-monitors) |
| `scroll.width` | number | `0.5` | Width of a new column as a share of the subspace, 0.05 to 1 |
| `scroll.widths` | widths | `1/3 1/2 2/3 1` | The steps of `node -r next` and `prev` |
| `canvas.width` | number | `0.5` | Width of a new window on a [canvas](windows.md#the-canvas) as a share of the subspace, 0.05 to 1 |
| `canvas.height` | number | `1` | Height of a new window on a [canvas](windows.md#the-canvas) as a share of the subspace, 0.05 to 1 |
| `layout.min_window_width` | integer px | `80` | Absolute minimum used by split feasibility, clamped to 0–10000 |
| `layout.min_window_height` | integer px | `60` | Absolute minimum used by split feasibility, clamped to 0–10000 |
| `layout.min_window_width_ratio` | number | `0.10` | Output-relative width floor |
| `layout.min_window_height_ratio` | number | `0.10` | Output-relative height floor |
| `navigation.cross_monitor` | boolean | `false` | Allow unqualified directional focus to cross outputs |
| `focus_follows_pointer` | boolean | `false` | The pointer gives keyboard focus to a window it enters |
| `pointer_follows_focus` | boolean | `false` | A keyboard focus change moves the pointer to the center of the focused window |
| `pointer_follows_monitor` | boolean | `false` | A monitor focus change moves the pointer to the center of that monitor |
| `pointer_modifier` | enum | `super` | `super`/`hyper`/`mod4`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod3` or `mod5`. A bind of the same button wins over `pointer_action1/2/3` |
| `pointer_action1` | enum | `move` | Modifier + button 1: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer_action2` | enum | `resize_side` | Modifier + button 2, the same words |
| `pointer_action3` | enum | `resize_corner` | Modifier + button 3, the same words |
| `pointer_move_preview_color` | color | `#5CC4C4` | Tiled drag/drop preview color |
| `pointer_move_preview_fill_alpha` | number | `0.35` | Occupied-target preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_fill_alpha` | number | `0.14` | Empty-subspace preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_scale` | number | `0.72` | Empty target size, clamped to 0.1–1 |
| `pointer_move_preview_fade_duration_ms` | integer ms | `100` | Initial preview fade, clamped to 0–500 |
| `pointer_move_preview_duration_ms` | integer ms | `120` | Preview geometry transition, clamped to 0–500 |
| `move_step` | integer px | `20` | Distance `node -v DIR` moves a floating window, clamped to 0–10000 |

A click, a touch or a pen tap never moves the pointer, and a pointer that a focus change moved
gives no focus. When the window and the monitor change together, `pointer_follows_focus` wins. The
three keys do nothing while the session is locked, the Overview is open, or a button, a touch or pen
drag, or a grab (a popup menu, a drag and drop) is held.

Pointer actions other than `move`, `resize_side`, and `resize_corner` resolve
to no action.

## Effects and animations

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `opacity.enabled` | boolean | `true` | Master per-window opacity switch |
| `opacity.default` | number | `1.0` | Window opacity, clamped to 0–1 |
| `blur.enabled` | boolean | `false` | Enable the blur behind windows. A window also needs a rule: `rule("*", {blur = true})` for all of them |
| `blur.strength` | number | `-1` | `-1` means full/default; otherwise 0–10 mapped to 0–1 |
| `blur.xray` | boolean | `false` | Use optimized bottom-layer blur sampling |
| `blur.tiled_backdrop` | enum | `wallpaper` | `wallpaper`: tiled windows blur only the cached background, like SwayFX, so content changes never re-blur (neighbouring tiles no longer tint the outer edge of a window's blur). A tile that moves across others keeps to that too. `exact`: also sample neighbours within the kernel's reach, which keeps those windows on the per-frame live blur path |
| `blur.ignore_transparent` | boolean | `false` | Mask transparent client pixels out of blur |
| `blur.passes` | integer | `3` | Pass count of the blur, for all windows, clamped to 0–10 |
| `blur.radius` | integer | `5` | Radius of the blur, for all windows, clamped to 0–10 |
| `blur.noise` | number | `0.02` | Blur noise, clamped to 0–1 |
| `blur.brightness` | number | `0.9` | Blur brightness, clamped to 0–2 |
| `blur.contrast` | number | `0.9` | Blur contrast, clamped to 0–2 |
| `blur.saturation` | number | `1.1` | Blur saturation, clamped to 0–2 |
| `shadow.enabled` | boolean | `false` | Enable window shadows. A tile and its shadow end at the edge of the monitor; a floating window and its shadow can lie over the next one |
| `shadow.blur_sigma` | number | `20` | Shadow blur sigma; negative becomes zero |
| `shadow.offset_x` | integer px | `0` | Horizontal shadow offset |
| `shadow.offset_y` | integer px | `0` | Vertical shadow offset |
| `shadow.color` | color | `#0000007F` | Shadow color and alpha |
| `dim_inactive.default` | number | `0.0` | Unfocused dim strength, clamped to 0–1 |
| `dim_inactive.fade_ms` | integer ms | `0` | How long the dimming takes to change, for example when the focus goes, 0 to 10000; `0`: at once |
| `dim_inactive.unfocused_color` | color | `#000000FF` | Ordinary inactive overlay color |
| `dim_inactive.urgent_color` | color | `#900000FF` | Urgent inactive overlay color |
| `corner.radius` | integer px | `0` | Rounded-corner radius; `0` gives square corners |
| `animation.profile` | profile name | `default` | Default named animation profile |
| `animation.workspace` | enum | `none` | How a key or a command changes the workspace. `none`: each window by its own profile. `slide`: the old and the new workspace move to the side as one picture. `fade`: one fades into the other. See [a change of the workspace](monitors.md#a-change-of-the-workspace) |

Dynamic key `animation.layer.<namespace-glob>` selects a named animation
profile for matching layer-shell namespaces. It has no compiled entry because
the namespace suffix is user-defined.

The backend-wide blur grading keys (`passes`, `radius`, `noise`, `brightness`,
`contrast`, `saturation`) are global in practice. Per-window effect defaults
and animation selection can be for a monitor or a workspace.

## Scratchpad, bindings, session, and idle

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `scratchpad.default` | profile name | empty | Default named scratchpad profile |
| `scratch.width_ratio` | number | `0.5` | Centered scratchpad width ratio |
| `scratch.height_ratio` | number | `0.5` | Centered scratchpad height ratio |
| `bindings.chain_timeout_ms` | integer ms | `1000` | One-shot chain timeout |
| `bindings.repeat_delay_ms` | integer ms | `0` | Key-repeat initial delay; disabled by default, positive enables repeat globally |
| `bindings.repeat_interval_ms` | integer ms | `40` | Repeat interval; `0` disables repeat |
| `overview.arrangement` | enum | `workspaces` | `workspaces`: each workspace is a small copy of its monitor; `rows`: all windows in rows, those of a workspace together; `switch`: one row in the middle, for a held key ([pictures of each](ipc.md#overview--all-windows-at-a-glance)) |
| `overview.min_scale` | number | `0.5` | The least size of a small workspace, as a part of its monitor (0.05 to 1). When all of them fit larger than this they are larger, so one workspace alone is as large as fits. When they do not fit, the ones at the ends are past the edge |
| `overview.direction` | enum | `horizontal` | The small workspaces from left to right, or `vertical`: from top to bottom, with the names beside them |
| `overview.empty_workspaces` | boolean | `false` | Show each empty workspace. Without it only the current one, and one after the last window as a place to drop a window |
| `overview.filter` | enum | `all-workspaces` | `all-workspaces`, `current-workspace`, or `current-app` |
| `overview.animation` | profile | `skippy` | Open, close, and geometry animation profile |
| `overview.blur` | boolean | `false` | Blur behind cards |
| `overview.focus_follows_mouse` | boolean | `true` | Hover changes the stable selection |
| `overview.switch_release_key` | keysym | `Super_L` | Release-to-commit key in switch mode |
| `overview.outer_gap` | integer px | `32` | Distance to the edge of the monitor, and to the bar |
| `overview.inner_gap` | integer px | `20` | Gap between the windows, where they are not in their own places |
| `overview.subspace_gap` | integer px | `32` | Gap between the workspaces |
| `overview.subspace_label_height` | integer px | `40` | Room for the name of a workspace, which a shell draws ([`label`](stream.md#objects)) |
| `overview.max_preview_scale` | number | `1.0` | The largest scale of a window in the rows and in the switch row |
| `overview.dim_color` | color | `#000000A0` | What darkens the wallpaper behind the cards; in the switch row, the desktop |
| `overview.selection_color` | color | `#5CC4C4FF` | The mark of the chosen card: a ring around its border |
| `overview.selection_width` | integer px | `4` | Selected-card outline width, clamped to 1–32 |
| `preview.max_fps` | integer | `30` | Frames per second of a hidden window whose card the Overview shows (1 to 1000). A recording of the window has no such limit |
| `session.vt_switching` | boolean | `true` | Permit compositor-handled VT switching |
| `xwayland.enabled` | boolean | `true` | Start/stop Xwayland; global-only |
| `monitor.primary` | list of monitors | empty | Primary monitor, the best one first, each by name, connector or `MAKE:MODEL:SERIAL`: `{"desk", "laptop"}`, and over IPC `"desk; laptop"`. The first connected one is primary. When none is connected, or without a list, it is the top-left monitor (position order). A monitor that sleeps stays primary, a mirror never is. When shale starts it is also the first `wl_output`, which some programs take for fullscreen |
| `idle.dim_color` | color | `#00000090` | Internal full-scene idle dim overlay |
| `idle.fade_duration_ms` | integer ms | `500` | Smooth dim and undim transition; `0` makes it immediate, maximum `60000` |
| `idle.power_fade_duration_ms` | integer ms | `500` | Fade to black before output power-off and fade in after power-on, including output-power protocol requests; `0` makes it immediate, maximum `60000` |

Dynamic key `scratchpad.profile_<NAME>` defines the spawn command for a named
scratchpad profile.
