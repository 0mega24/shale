# Monitors and workspaces

## The settings of a monitor

```lua
monitor("DEL:U2720Q:ABC123", {name = "desk", mode = "2560x1440@144", scale = 1.25, position = {0, 0}})
```

The first word is the identity of the monitor, `MAKE:MODEL:SERIAL`, which is the same on each connector. `shalec watch --once` has that
of each monitor in use. The `name` is yours, and all other lines and commands can use it. The options:

| Field | Type | Values |
| --- | --- | --- |
| `position` | `{x, y}` | Where its top left corner is in the layout, in whole pixels from -1000000 to 1000000 |
| `mode` | string | `WIDTHxHEIGHT`, `WIDTHxHEIGHT@RATE` or `WIDTHxHEIGHT@RATEHz`; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `scale` | number | From 0.5 to 8, also a fraction such as 1.5 |
| `vrr` | string | Variable refresh rate: `off` (default), `on`, or `fullscreen`, only while a fullscreen window is on the monitor. A monitor without support gets a line in the log and no error. See `--vrr` in [the IPC page](ipc.md) |
| `transform` | string | `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` |
| `enabled` | boolean | Whether the monitor is on. The last one that is on cannot be turned off |
| `name` | string | Your name for it |

## Workspaces and monitors

A workspace is what a number key shows. It has one subspace or more, and each subspace is on one monitor at a time.
`workspace()` has a list of monitors for each subspace, and the first one that is there gets it:

```lua
-- One monitor: it waits until that is back.
workspace("mail", {"laptop"})
-- One subspace. On the desk while that is plugged in, else on the laptop.
workspace("web", {"desk", "laptop"})
-- Two subspaces, on two monitors at once. Without the desk they are side by side on the laptop.
workspace("code", {"laptop"}, {"desk", "laptop"})
-- One subspace on the laptop, and one on each other external monitor that no line names.
workspace("music", {"laptop"}, each("external", "laptop"))
```

A monitor is the `name` that `monitor()` gave it, its connector, its identity, or `any`. Without a `workspace()` line there are the
workspaces `1` to `9` and `0`, each `{"any"}`.

- **`any`** is each monitor. When it stands first, the workspace has no place until somebody opens it. It then opens on the
  focused monitor and stays there.
- **An unplug** changes no list. The subspaces of the monitor go to the next one of their list, and home when the monitor is
  back. A subspace without a next one waits, and `subspace -f` refuses it. In a row or a canvas over several monitors its windows
  stay in reach on the monitors that are here.
- **Side by side:** only subspaces of the same workspace share a monitor. An empty one takes no space.
- **A monitor that no line names** is blank until somebody opens a workspace there. The first window takes a hidden
  workspace without windows. When only such monitors are connected, each list acts as if it ends with `any`, so a laptop at a
  foreign projector with a closed lid shows its windows.
- **`each("external", ...)`** is for the monitors on each connector but eDP, LVDS and DSI. One that a line names gets no subspace
  from it: the `desk` above has none of `music`.
- **`layout.span`** makes the monitors of a workspace one, for each workspace by itself: `config_for("code", "layout.span", true)`.
  When the monitor with the focus has a tile, a new tiled window takes an empty monitor of the workspace, the nearest in the order
  of its line, and gets the focus. It opens beside the focus when no monitor is empty, or when you chose its place with a
  preselection or a slot. A rule with a monitor or a workspace decides before all this. `node -f DIR` goes over to
  the next monitor of the workspace, and `node -B` and `subspace -l` act on all of them. Each monitor has a tree
  of its own, because monitors differ in size, scale and position, and each tile must stay whole when one of them goes. So no tile
  lies over a bezel, but for a column of the layout `columns`: there [the columns](windows.md#columns-over-several-monitors) go over all of
  the monitors, and a new window opens beside the focus.
- **The order** of the lines is the order of the workspaces.
- **The same name twice** adds subspaces. Two subspaces of a workspace that start with the same monitor are an error.
- **A reload** matches a subspace by its workspace and the text of its first monitor, and keeps the windows, the layout and the
  place. The windows of a subspace that is gone go to another one of its workspace, else to the workspace before it.

### A change of the workspace

`animation.workspace_change` says how the picture follows a key, a bar or a command that changes the workspace:

```lua
config{["animation.workspace_change"] = "slide"} -- none, slide or fade, for all workspaces
```

- With `slide` the next workspace comes from the right and an earlier one from the left. All monitors that change go the same way,
  in the same frame. It is the picture of [the swipe that follows the fingers](ipc.md).
- It takes the time that `show` of the animation in `animation.profile` has. With no time there, as in `none`, there is no
  motion. `fade` has the curve of `show` too. A slide starts slowly and ends slowly.
- The focus, the bars and the event stream change at once, and only the picture takes its time. The next key goes on from what is on the
  screen, with the speed that it has. A click, a tap or a pen ends a slide, so it goes to a window at its place.
- Of [columns over several monitors](windows.md#columns-over-several-monitors) only the part on the monitor that changes slides or fades.
- Sticky windows and scratchpads stay. Hidden windows get no frames once the motion has ended.
- A lock, the overview, an unplug and the start of a swipe end a slide at once.

## Mirrors

```lua
config("mirror.HDMI-A-1", "primary")   -- a projector shows what the primary monitor shows
```

`mirror.<MONITOR>` takes a connector or an identity, and its value is `primary` or a monitor by name, connector or identity.
It holds whenever both are plugged in. Without the line the monitor is a normal one again. The mirrors of
[`monitor --mirror`](ipc.md) are apart from these.

**A part of a monitor.** A monitor that you place over another one (`position`, `monitor --position` or a program such as kanshi) becomes a mirror
of the part that it covers, and is black where it is past the edge. The larger one is the source; of two equal ones
it is the primary, then the one that was connected first. Move it away, and it is a normal monitor again.

## Zoom

A monitor can show a part of itself larger. It is off until `zoom.max` is more than 1:

```lua
config("zoom.max", 8)
bind("super+scroll_up", "shalec monitor --zoom +")
bind("super+scroll_down", "shalec monitor --zoom -")
bind("super+z", "shalec monitor --zoom off")
```

- What is under the pointer stays there, and the view moves when the pointer comes near its edge. The command takes the
  focused monitor, or the one that you name. Other monitors do not change.
- By default each change is there at once. These lines make it smooth:

  ```lua
  config("zoom.duration_ms", 200)   -- to a new level
  config("zoom.smoothing", 300)     -- the view glides after the pointer
  config("zoom.follow", "center")   -- and keeps it in the middle
  ```

  A held key or a wheel goes on without a stop: each new level starts from where the picture is, with its speed. For a
  slow, calm picture take 1500 for both. The view is never so late that the pointer leaves it, so a fast pointer pulls it.
- The cursor is part of the picture. Clicks and touches reach what the picture shows. A pen moves the pointer over the
  whole monitor, so on a pen display the tip is not at the pointer while the monitor is larger.
- A window keeps its size and does not know of it, so text gets larger and not sharper.
- A screenshot, a recording and a mirror show the larger picture. A [private window](windows.md#private-windows) stays black in it.
- A capture of a window does not have the zoom. To record without it, capture the window.
- The lock turns it off at once, and so does a monitor that is disabled or becomes a mirror.

## CRT underscan

`underscan.*` keeps the edges of a monitor free, for a monitor that does not show them. The values are logical pixels.
They can be for a monitor, not for a workspace, and a pair that is too large leaves one pixel.

```lua
local CRT = "Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000" -- `identity` in shalec watch --once
monitor(CRT, {name = "crt"}) -- a name for the commands below
for _, edge in ipairs({"top", "right", "bottom", "left"}) do
    config_for(CRT, "underscan." .. edge, 40)
end
```

Try one edge live with `shalec config -m crt underscan.left 48`. Windows, also maximized and fullscreen ones, and layer
surfaces stay inside. The pointer and the lock use the whole monitor. The picture is not scaled.
The [event stream](stream.md#objects) has the inner area of a monitor as `area`.

## Tilt

`tilt` turns the whole picture of a monitor a little, for a tube that stands crooked: from -5 to 5 degrees, clockwise as
you look at it, in steps as small as 0.1. It is for a monitor, not for a workspace.

```lua
config_for("Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000", "tilt", -1.5)
```

Find the angle live with `shalec config -m crt tilt -1.5`.

- The picture keeps its size. What the turn moves over the edge of the glass is lost there, and the other corners are
  black. `underscan.*` keeps the windows out of both: at 5 degrees and 1280x720 that takes 40 pixels at the sides and 70
  at the top and the bottom.
- The cursor is part of the picture, so clicks reach what it points at. Touches and a pen reach what the glass shows.
- Text gets a little softer. The lock is turned too.
- A screenshot, a recording and a mirror of the monitor are straight, and always have the cursor in them. A monitor
  that is a mirror itself is not turned.
- At 0 it costs nothing. At any other angle each frame has one more pass on the GPU. A fullscreen game goes through
  it too, so it is not scanned out, and `render.allow_tearing` does nothing there.

## HDR

`hdr` drives a monitor in HDR: PQ and BT.2020 with 10 bit.

```lua
config_for("Acme Corporation:Bright 27:0x00010000", "hdr", true)
config_for("Acme Corporation:Bright 27:0x00010000", "sdr_brightness", 250) -- the white of the desktop, in nits
```

- The desktop is drawn as always and converted at the end. `sdr_brightness` says how bright its white is.
- A fullscreen window that says PQ and BT.2020 goes to the monitor as it is, while no pointer and no other window lies
  over it. The monitor gets the numbers that the window has for its brightest light, for its tone curve.
- A screenshot, a recording and a mirror show the desktop as without HDR, in 8 bit, and no private window. Light above
  white is cut there.
- Any other window with HDR has its real light too, beside and below the rest. A blur over it has nothing brighter than
  white. On a monitor without HDR the window is cut at white.
- A night light works as on any monitor, also on the light above white. While one is on, a fullscreen window with HDR
  is drawn by shale too.
- Off it costs nothing. On, each frame that shale draws has one more pass on the GPU, and the pointer is drawn into the
  frame.
- A monitor that refuses HDR stays as it was, with an error in the log.
