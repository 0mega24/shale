# Monitors and workspaces

This page covers how to set up monitors, how workspaces are placed on them, and the per-monitor features: mirrors, zoom, underscan,
tilt and HDR. A workspace is a set of windows that you switch to as a whole, for example with Super and a number key. It has one
or more subspaces, and each subspace is shown on one monitor at a time.

## Monitor settings

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk", mode = "2560x1440@144", scale = 1.25, position = {0, 0}})
```

The first argument is the monitor's identity, `MAKE:MODEL:SERIAL`, read from its EDID. It stays the same on any connector. A monitor
without a serial number has its connector in place of `SERIAL`, so its identity changes with the port.
`shalec watch --once` shows the identity of each connected monitor. `name` is a name of your own, which all other lines and commands
can use. The options:

| Field | Type | Values |
| --- | --- | --- |
| `position` | `{x, y}` | Position of the top-left corner in the layout, in whole pixels from -1000000 to 1000000 |
| `mode` | string | `WIDTHxHEIGHT`, `WIDTHxHEIGHT@RATE` or `WIDTHxHEIGHT@RATEHz`. Shale selects the nearest advertised rate within 0.5 Hz, and otherwise tries a custom mode |
| `scale` | number | From 0.5 to 8; fractions such as 1.5 are allowed |
| `vrr` | string | Variable refresh rate: `off` (default), `on`, or `fullscreen` for only while a fullscreen window is on the monitor. A monitor without support logs a line instead of an error. See `--vrr` on [the IPC page](ipc.md) |
| `transform` | string | `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` |
| `enabled` | boolean | Whether the monitor is on. The last monitor that is on cannot be turned off |
| `name` | string | Your name for the monitor |

## Workspaces and monitors

`workspace()` takes a list of monitors for each subspace, and the subspace goes to the first monitor in the list that is connected:

```lua
-- One monitor: the subspace waits until that monitor is connected again.
workspace("mail", {"laptop"})
-- One subspace: on the desk monitor while it is connected, otherwise on the laptop.
workspace("web", {"desk", "laptop"})
-- Two subspaces, on two monitors at once. Without the desk monitor they are side by side on the laptop.
workspace("code", {"laptop"}, {"desk", "laptop"})
-- One subspace on the laptop, and one on each other external monitor that no line names.
workspace("music", {"laptop"}, each("external", "laptop"))
```

A monitor in a list is the `name` that `monitor()` gave it, its connector, its identity, or `any`. Without any `workspace()` line
there are the workspaces `1` to `9` and `0`, each `{"any"}`.

- **`any`** matches every monitor. When it is first in a list, the workspace has no monitor until you open it. It then opens on the
  focused monitor and stays there.
- **Disconnecting a monitor** changes no list. Its subspaces move to the next connected monitor in their list, and return when the
  monitor is reconnected. A subspace with no other connected monitor waits, and `subspace -f` refuses it. On a
  [spanning workspace](#spanning-workspaces) with columns or a canvas, its windows stay reachable on the remaining monitors.
- **Sharing a monitor:** only subspaces of the same workspace share a monitor, side by side. An empty subspace takes no space.
- **A monitor that no line names** stays blank until you open a workspace on it. The first window there opens on a hidden workspace
  without windows. When only such monitors are connected, each list acts as if it ended with `any`, so a laptop with its lid closed,
  connected to an unfamiliar projector, still shows its windows.
- **`each("external", ...)`** covers the monitors on every connector except the built-in ones: eDP, LVDS and DSI. A monitor that a
  line names gets no subspace from it: in the example, `desk` gets none of `music`.
- **Order:** the order of the lines is the order of the workspaces.
- **The same name twice** adds subspaces to the workspace. Two subspaces of one workspace whose lists start with the same monitor
  are an error.
- **Reload:** a reload matches a subspace by its workspace and the text of its first monitor, and keeps its windows, layout and
  position. The windows of a subspace that is gone move to another subspace of its workspace, otherwise to the workspace before it.

### Spanning workspaces

`layout.span` makes a spanning workspace, which treats all of its monitors as one area. It is set per workspace:
`config_for("code", "layout.span", true)`.

- When the focused monitor already has a tile, a new tiled window goes to an empty monitor of the workspace, the nearest in the
  order of its line, and gets the focus. It opens beside the focus when no monitor is empty, or when you chose its place with a
  preselection or a slot.
- A rule with a monitor or a workspace takes precedence over all of this.
- `node -f DIR` moves on to the next monitor of the workspace, and `node -B` and `subspace -l` act on all of its monitors.
- Each monitor keeps a tree of its own, because monitors differ in size, scale and position, and every tile must stay whole when one
  monitor is disconnected. So no tile lies across the bezel between two monitors. The exception is the columns layout: there
  [the columns](windows.md#columns-over-several-monitors) run across all the monitors, and a new window opens beside the focus.

### Workspace change animation

`animation.workspace_change` sets how the display changes when a key, a bar or a command switches the workspace:

```lua
config{["animation.workspace_change"] = "slide"} -- none, slide or fade, for all workspaces
```

- With `slide`, the next workspace comes in from the right and an earlier one from the left. All monitors that change move the same
  way, in the same frame. It looks like [the swipe that follows the fingers](ipc.md).
- It lasts as long as `show` of the animation in `animation.profile`. With no duration there, as in `none`, nothing moves. `fade`
  uses the curve of `show` too. A slide starts and ends slowly.
- Focus, bars and the event stream change immediately; only the display takes its time. The next key press continues from what is
  on the screen, at its current speed. A click, a tap or a pen ends a slide, so the input reaches the window at that position.
- On [columns that span several monitors](windows.md#columns-over-several-monitors), only the part on the monitor that changes
  slides or fades.
- Sticky windows and scratchpads stay in place. Hidden windows get no more frames once the motion has ended.
- Locking the session, opening the Overview, disconnecting a monitor and starting a swipe end a slide immediately.

## Mirrors

```lua
config("mirror.HDMI-A-1", "primary")   -- a projector shows what the primary monitor shows
```

`mirror.<MONITOR>` names the mirroring monitor by connector or identity. Its value is `primary`, or the source monitor by name,
connector or identity. The mirror applies whenever both monitors are connected. Without the line, the monitor is an ordinary one
again. Mirrors set with [`monitor --mirror`](ipc.md) are separate from these.

**Mirroring part of a monitor.** A monitor that you place over another one (with `position`, `monitor --position` or a program such
as kanshi) becomes a mirror of the part it covers, and is black where it extends past the edge. The larger monitor is the source;
of two monitors of equal size it is the primary one, then the one connected first. Move it away, and it is an ordinary monitor
again.

## Zoom

Zoom magnifies the whole desktop around the pointer. All monitors zoom together and show one magnified image. It is off until
`zoom.max` is more than 1:

```lua
config("zoom.max", 8)
bind("super+scroll_up", "shalec monitor --zoom +")
bind("super+scroll_down", "shalec monitor --zoom -")
bind("super+z", "shalec monitor --zoom off")
```

- What is under the pointer stays under it, and the view moves when the pointer comes near its edge.
- All monitors zoom together, by the same level, around the pointer, and show one magnified image of the desktop. The view
  pans over the whole layout and crosses the edges between monitors without a stop or a jump, so a window over two monitors
  stays continuous. Monitors may differ in scale, size and position. The command zooms all monitors, also when you name one.
- A gap in the layout is black. When the pointer would be in it, the view moves until the pointer is on a monitor again.
- Focus, new windows and key bindings follow the desktop content under the pointer, as without the zoom, even if the pointer
  is drawn on another monitor. Clicks and touches reach what the image shows on each monitor. A touch on a gap does nothing.
- By default each change of level is immediate. These lines make it smooth:

  ```lua
  config("zoom.duration_ms", 200)   -- to a new level
  config("zoom.smoothing", 300)     -- the view glides after the pointer
  config("zoom.follow", "center")   -- and keeps it in the middle of a monitor
  ```

  A held key or a scroll wheel continues without stopping: each new level starts from the current magnification, at its current
  speed. For a slow, calm zoom, use 1500 for both. The view never lags so far that the pointer leaves it, so a fast pointer pulls
  it along.
- The cursor is part of the magnified image. Clicks and touches reach what the image shows. A pen moves the pointer over the whole
  monitor, so on a pen display the tip is not at the pointer while the monitor is zoomed in.
- Windows are not told about the zoom and keep their size, so text gets larger but not sharper.
- Screenshots, recordings and mirrors of a monitor show the magnified image. A [private window](windows.md#private-windows)
  on the monitor's own desktop stays hidden or black in a capture, as its rule says. A private window on another monitor's
  desktop is black, also with `private = "hide"`. What another monitor shows appears in the image about one frame later.
- A capture of a single window does not include the zoom. To record without the zoom, capture the window.
- Locking the session turns the zoom off immediately. When a monitor is connected, disconnected, turned off or made a mirror,
  the zoom continues on the others. A monitor that is asleep is black in the image of the others.

## CRT underscan

`underscan.*` keeps the edges of a monitor free, for a monitor such as a CRT that does not show them. The values are in logical
pixels. They can be set for a monitor, not for a workspace, and a pair that is too large leaves one pixel.

```lua
local CRT = "Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000" -- `identity` in shalec watch --once
monitor(CRT, {name = "crt"}) -- a name for the commands below
for _, edge in ipairs({"top", "right", "bottom", "left"}) do
    config_for(CRT, "underscan." .. edge, 40)
end
```

Try one edge live with `shalec config -m crt underscan.left 48`. Windows, including maximized and fullscreen ones, and layer
surfaces such as bars stay inside. The pointer and the lock screen use the whole monitor. The image is not scaled. The
[event stream](stream.md#objects) has the inner area of a monitor as `area`.

## Tilt

`tilt` rotates the whole image of a monitor slightly, to correct a CRT whose image is a little crooked: from -5 to 5 degrees,
clockwise as you face the monitor, in steps as small as 0.1. It can be set for a monitor, not for a workspace.

```lua
config_for("Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000", "tilt", -1.5)
```

Find the angle live with `shalec config -m crt tilt -1.5`. Screenshots, recordings and mirrors show the image without the
tilt.

- The image keeps its size. What the rotation moves past the edge of the screen is lost, and the other corners are black.
  `underscan.*` keeps the windows out of both areas: at 5 degrees and 1280x720 that takes 40 pixels at the sides and 70 at the top
  and bottom.
- The cursor is part of the rotated image, so clicks reach what it points at. Touches and a pen reach what the screen shows at that
  point.
- Text gets slightly softer. The lock screen is rotated too.
- Screenshots, recordings and mirrors of the monitor are straight, and always include the cursor. A monitor that is itself a mirror
  is not rotated.
- At 0 it costs nothing. At any other angle each frame needs one more pass on the GPU. A fullscreen game goes through that pass too,
  so it is not scanned out directly, and `render.allow_tearing` has no effect there.

## HDR

`hdr` drives a monitor in HDR: PQ transfer function, BT.2020 colors, 10 bits per channel. It has been tested at the driver level on
an NVIDIA GPU, but not on a real HDR monitor; see [Known issues](known-issues.md).

```lua
config_for("Acme Corporation:Bright 27:0x00010000", "hdr", true)
config_for("Acme Corporation:Bright 27:0x00010000", "sdr_brightness", 250) -- the white of the desktop, in nits
```

- The desktop is drawn as usual and converted at the end. `sdr_brightness` sets how bright its white is.
- A fullscreen window that uses PQ and BT.2020 goes to the monitor unchanged, as long as no pointer and no other window covers it.
  Shale passes the window's brightness metadata to the monitor for its tone mapping.
- Screenshots, recordings and mirrors show the desktop as without HDR, in 8 bits, and without private windows. Light above white is
  clipped there.
- Any other HDR window keeps its full brightness too, next to and beneath the rest. A blur over it is no brighter than white. On a
  monitor without HDR, such a window is clipped at white.
- A night light works as on any monitor, also on light above white. While a night light is on, shale draws a fullscreen HDR window
  itself instead of passing it through.
- Off, HDR costs nothing. On, each frame that shale draws needs one more pass on the GPU, and the pointer is drawn into the frame.
- A monitor that rejects HDR stays as it was, with an error in the log.
