# Windows and layouts

This page explains how shale arranges windows: window states, the layouts, tabs and snapping. It is also the reference for window
rules, borders and private windows. A subspace is the part of a workspace on one monitor; [monitors.md](monitors.md) explains workspaces and
subspaces.

## Window states

A window is tiled, floating or pseudo-tiled. Fullscreen and maximized apply on top of that state and keep it.
[`shalec node`](ipc.md#node-for-windows-and-the-cells-of-the-tree) changes the states, and the [rule](#rules) `state` sets the state a
window opens in.

| State | What the window does | How to set it |
|---|---|---|
| Tiled | Has a tile, its place in the layout of its subspace. The layout sets its size | Super+T, `node -t tiled` |
| Floating | Has its own size and position, always in front of the tiles. The other tiles fill its space | Super+Space, `node -t floating` |
| Pseudo-tiled | Has a tile, and is shown at its floating size in the middle of the tile, cut to the tile | `node -t pseudo_tiled` |
| Fullscreen | Covers its monitor. The other windows keep their size underneath | Super+F, `node -t fullscreen` |
| Maximized | Fills its monitor below the bars, with its border and `outer_gap`, and keeps its tile | Super+M, `node -t maximized` |

- A tiled window returns to its tile after fullscreen or floating, and a window that floated before floats there again.
- A window that floats for the first time gets `floating.width_ratio` and `floating.height_ratio` of the subspace, or the rule `size`.
- `node -t maximized` again, `node -t` with any state except `fullscreen`, or focusing another tile on that monitor ends maximize.
  A maximized window that leaves fullscreen is maximized again.
- A maximized tile hides the other tiles on its monitor, and floating windows stay above it. A maximized floating window hides
  nothing.

Flags add to the state: `sticky` makes a window float on every subspace that its monitor shows, and `minimized` hides it until it
is focused again, for example from the Overview. A scratchpad is a window that one key shows above all others and hides again,
such as a drop-down terminal (`shalec scratchpad`, or the rule `state = "scratchpad"`).

## Layouts

A layout arranges the tiled windows of a subspace. Floating windows are not part of any layout.

| Layout | How it arranges the windows |
|---|---|
| `tree` | The default. Splits the subspace into tiles, so every tiled window is visible |
| `monocle` | Shows one window at a time, filling the subspace |
| `columns` | Scrolling columns side by side, which can be wider than the monitor |
| `canvas` | Places windows on a canvas larger than the monitor. You pan the view to reach them |
| a name | A [`layout()`](lua.md#layouts) function in the config, or one from a plugin such as `master_stack` |

`config("layout.default", ...)` sets the layout, and `config_for` sets it for one workspace. `shalec subspace -l LAYOUT` switches one
subspace; `subspace -l next` and `prev` switch between `monocle` and the layout of `layout.default`, or `tree` when that is
`monocle`. With `layout.span` the switch applies to all subspaces of the workspace. No layout change loses a window: each layout
keeps its own places.

### Tree layout

The tree layout divides the subspace into tiles, one for each tiled window. Shale keeps the tiles in a tree: each split divides its
space side by side or one above the other, and each child, a window or another split, has a share of that space.

- A new window splits the focused tile in two along its longer side: one above the other when the tile is taller than wide,
  otherwise side by side. The new window goes to the right or below. `split_ratio` (default `0.5`) is the share of the first window.
  If the focused tile is too small, shale splits the next tile with enough room, and without one the new window floats.
- To choose the side, preselect it: `node -p DIR` reserves space on that side of the focused window, drawn in `preselect.color`.
  `node -o RATIO` sets the share of the left or upper part: after `node -p east`, `-o 0.75` leaves the new window a quarter.
  `node -p ~DIR` cancels the preselection.
- An empty slot (`node -i`, `node --split`) takes the next new window. A spacer (`subspace --add-spacer`) stays empty until you focus or
  remove it.
- When a window closes, the other windows of its split share its space in proportion.
- `node -r RATIO` sets the share of a window in its split. `node -z` or a drag of an edge moves the edge between two tiles, and only
  the two tiles beside it change. No tile gets smaller than `layout.min_window_*`: a split that would make one smaller is refused,
  and a new window without room floats.
- `node -v DIR` moves a window as a drag does: to the near edge of its neighbor, or it swaps with the neighbor when it is there
  already. At the monitor edge it crosses to the next monitor. `node -s` swaps two windows, `node -D` drops one on an edge of
  another, and `node --pick-place` moves one with two keys.
- `node -F` flips, `-E` equalizes and `-B` balances the splits below a node. `-C` rotates the order of the windows and keeps the
  splits.

### Monocle

`monocle` shows one window at a time, filling the subspace. With the defaults of `borderless_monocle` and `gapless_monocle` it has
no border and no gap at the monitor edge. Monocle has no edges between tiles, so `node -z` is refused there.

### Columns layout

`config("layout.default", "columns")` arranges the windows of a subspace in scrolling columns side by side. Together they can be
wider than the monitor. For one workspace only: `config_for("web", "layout.default", "columns")`.

- A new window opens as a new column to the right of the focused one. No other window gets smaller.
- The focused column is always fully in view, and the columns scroll only as far as needed for that. With `focus_follows_pointer`
  a partly visible column receives focus without scrolling, until a click or a key press.
- A column that is completely out of view is not drawn. A partly visible column is clipped at the edge of the subspace and does
  not appear on the next monitor, unless [the columns span both](#columns-over-several-monitors). A menu can extend past that
  edge, but while the columns scroll it is clipped at the monitor edge.
- `node -f west` and `east` move the focus between columns. `node -v west` and `east` move a window the same way: a window alone
  in its column passes the next column, and a window that shares a column gets a column of its own.
- `node -D SEL north` or `south`, or a drag to the top or bottom edge of a window, puts a window into that column. A drag to the
  left or right edge puts it between two columns.
- `node -r 0.4` sets the width of a column, and `node -r next` and `prev` step through `columns.widths`. A drag of an edge resizes
  only the column to its left.
- With `gestures.follow_fingers`, a three-finger swipe to the side scrolls the columns when a column on that side is not fully in
  view. The swipe stops at a column, which receives focus. Otherwise it brings in the next workspace.
- In the Overview, a workspace thumbnail shows all its columns, scaled to fit.
- `subspace -l columns` and `subspace -l tree` switch the layout of one subspace. Inside a column the windows are tiled as in the
  tree layout.

#### Columns over several monitors

With `layout.span` the columns extend over all monitors that show the workspace, and each monitor shows a part of them:
`config_for("web", "layout.default", "columns")` and `config_for("web", "layout.span", true)`. The columns continue from the right
side of one monitor to the left side of the next, in the order in which the monitors are arranged.

- The focused column is always fully on one monitor. Another column can straddle the bezel, the frame between two monitors, and
  each monitor then shows its part.
- `node -f west` and `east`, `node -v` and three-finger swipes move along all columns, and all monitors scroll together. A new
  window opens to the right of the focused one, even when the next monitor is empty.
- When one of the monitors switches to another workspace or is unplugged, the others keep what they show. The columns that were
  on it stay out of view, and focus or a swipe brings them in. When that monitor is reconnected or shows the workspace again, it
  shows its part again.
- After the last column, a three-finger swipe changes the workspace of the focused monitor only.
- A width is a share of the narrowest monitor of the workspace, so every column fits on every monitor.
- A fullscreen window covers the monitor where its column was. A floating window stays on its monitor. While that monitor is
  disconnected, the window is on another monitor that shows the columns, and it returns when the monitor is reconnected.
- A window that leaves fullscreen returns to the monitor where it was, with focus. If its column would lie under a fullscreen
  window on another monitor, the columns scroll for it as far as they can.
- A column across the bezel uses the scale of the monitor that shows most of it. It looks less sharp on the other monitor when that
  monitor has another scale.
- Only monitors with the same top edge and the same height in the monitor layout share their columns. The others have their own,
  as without `layout.span`. When a monitor's height changes, the columns split in two, and a column across the bezel is clipped at
  the edge of the monitor that holds its part.

### Canvas layout

`config("layout.default", "canvas")` places the windows of a subspace on a canvas without edges. The subspace shows one part of
it, the view. For one workspace only: `config_for("mail", "layout.default", "canvas")`.

- A new window gets `canvas.width` and `canvas.height` of the view and is placed against the focused window: to its right, below
  it, to its left or above it. A free side that is in view comes first. No other window moves or gets smaller.
- Windows never overlap. A window that closes or floats leaves a gap, which a later window can fill.
- The focused window is fully in view when a command or a click focuses it. The view moves only as far as needed for that. With
  `focus_follows_pointer` a partly visible window receives focus and the view stays, until a click or a key press.
- With `gestures.follow_fingers`, a three-finger swipe pans the view in any direction, and the view stays where the fingers lift.
  On a workspace without windows the swipe brings in the next workspace as usual, and a [gesture](ipc.md) with four fingers can
  change the workspace. `subspace -v DX DY` pans the view too: `subspace -v 0.5 0` moves it right by half its width. The swipes
  were tested with a simulated touchpad, not with a real one.
- When the view leaves the focused window, the window nearest the middle of the view receives focus. When no window is in view,
  no window has focus, and `node focused -f` returns to the last one. A strip of the canvas with a window always stays in view.
- `node -v DIR` moves a window to the next free place on that side, over other windows if needed. `node -s` swaps two windows, and
  `node -D` puts one beside another.
- A drag puts a window at the free place nearest to where you release it, and the preview shows that place. At the monitor edge
  the view follows the drag.
- With `canvas.free_placement` you can leave gaps between windows, and a drag leaves the window and the view where you release
  them, with two exceptions:
  - Within 8 px of the edge of a neighboring window, or of the view, the window snaps to that edge.
  - If the place overlaps another window, the window moves to the nearest free place, so windows never overlap.
  - `node -v DX DY` moves the window by pixels. It goes to the free place nearest to where it would land, and can pass a window
    that is in the way. `node --place X,Y,WIDTHxHEIGHT` gives it a box in the view.
  - A move by key brings the whole window into view, and a drag leaves the view where you put it.
  - The position stays after you unplug a monitor, change the scale or switch to another layout, as every position does.
- `node -r 0.4` sets the width of a window, and `next` and `prev` step through `columns.widths`. `node -z` and a drag of an edge
  change one side. A window that grows pushes what is in its way, and a window that shrinks pulls nothing back.
- The canvas has no edges, but each subspace shows its canvas only inside the subspace. So only `node -m` or a drag moves a window
  to the next monitor. `node -f DIR` goes there when no window of the canvas is on that side and `navigation.cross_monitor` is set.
- In the Overview, a workspace thumbnail shows all its windows, scaled to fit.
- Dialogs and other floating windows stay on the monitor when the view moves.
- `subspace -l canvas` and `subspace -l tree` switch the layout of one subspace. At first each window stays where it was. After
  that, the canvas returns to its own positions and the tree to its own. Preselections and empty slots exist only in the tree.

#### One canvas over several monitors

With `layout.span`, the monitors that show a workspace display adjacent parts of one canvas. The canvas continues on the next
monitor, and the bezel takes no space. The rules of [Columns over several monitors](#columns-over-several-monitors) apply here
too: which monitors share the canvas, that the focused window is fully on one monitor, what stays when a monitor is unplugged or
shows another workspace, and that a size is a share of the narrowest monitor. Everything else works as on one monitor, with these
differences:

- The view moves on all monitors at once, by a swipe, by `subspace -v` or by the focus. A drag moves it only at the outer edges.
- `node -v`, `node -m` and a drag move a window across the bezel. The window then belongs to the monitor where you put it, and
  stays on that monitor in the other layouts too. Moving the view does not change that.
- When the view of the focused monitor has no window, no window has focus, even when another monitor shows one. The next `node -f`
  or move of the view restores the focus.
- When two canvases become one, each monitor keeps showing what it showed. A window that then overlaps another moves to the next
  free place to its right.

## Tabs

With `config("tabs.enabled", true)` several tiled windows can share one tile as tabs. One of them is visible, and a flat tab row
above it, inside the same border, has one field for each window. Tabs can be enabled for one workspace or monitor only:
`config_for("web", "tabs.enabled", true)`. They work in every layout.

- **Add a window to a row:** drag a window onto the row, at the position you want, or onto the top of a window without a row. By
  command: `node A --tab B`, or `t` as the second key of `node --pick-place`. A new window joins the focused row. With
  `tabs.new_window` set to `beside`, it opens beside the row instead.
- **Switch tabs:** click a tab, use `node --tab-show next` or `prev`, or focus the window in any other way. `node -f west` moves
  from the row to the neighboring window, not along the tabs.
- **Reorder tabs:** drag a tab along the row, or use `node --tab-order 0`, `next` or `prev`.
- **Take a tab out:** drag it to the edge of a window, its own included, or to another monitor. By command: `node --untab`. Every
  command that moves a window (`-v`, `-n`, `-D`, `-w`, `-m`) moves only that tab, and `-s` swaps two windows. Monocle has no edges,
  and in a layout from the config that drag swaps the two windows, so use `--untab` there.
- When one tab is left, the row disappears and the window is an ordinary tile again. A tab that floats or is minimized returns to
  its place in the row when it comes back.
- A fullscreen or maximized tab has no row. Focusing another tab ends maximize, but not fullscreen. A fullscreen window has no tile,
  so it cannot join or leave a row until fullscreen ends.
- A hidden tab receives no frames, like a window on a hidden workspace. The Overview shows each tab as a window of its own, without
  the row.
- `config("tabs.enabled", false)` places the windows of each row side by side: first the visible one, then the others in tab order.

The row uses the [colors](settings.md#tree-layout-navigation-and-pointer) of the border, unless `tabs.focused_color`,
`tabs.shown_color`, `tabs.hidden_color` or `tabs.urgent_color` sets another. The [states in the border](#states-in-the-border) do
not show in the row. Shale draws no titles.

### Tabs drawn by a desktop shell

The [event stream](stream.md#objects) reports each tab with its position, and every action of the row is also a command.

- **Titles on shale's row:** a surface in the `bottom` layer with an empty input region. Shale draws its fields just below that
  layer, and clicks go to shale.
- **The whole row:** with `tabs.drawn_by` set to `shell`, shale reserves the space and draws nothing there. A surface that accepts
  input over the row receives the clicks: `node ID -f` shows a tab, `--tab-order N` moves it, and `--tab` and `--untab` move it
  elsewhere. Where the surface accepts no input, shale handles the clicks as on its own row.
- **Somewhere else:** with `tabs.height` set to `0`, the row takes no space and tabs work as before. The stream still reports
  their order.
- A tab's position is where it comes to rest: while a window animates, the titles are already in place. Another surface in the
  `bottom` layer can cover the row.
- The title of a [private window](#private-windows) must stay out of captures. Show its application name there instead.

## Snapping to half of the monitor

With `config("floating.snap", true)`, a floating window that you drag to an edge of the monitor fills that half when you release
it: the left, right, top or bottom half, inside the gaps and below the bars. A preview shows the half before you release.

- Snapping starts when the pointer is within 8 px of the edge. In a corner the nearer edge applies. An edge with another monitor
  beyond it counts too: keep moving, and nothing happens. Escape ends the drag and leaves the window where it is.
- Drag the window away, and it gets its previous size back, at the pointer. `node -t floating` restores it too.
- A resize, or a move by command, starts from the half, and the result is the window's own geometry from then on.
- The window stays floating, above the tiles, which do not move. On another monitor it fills the same half there, and it adapts
  when a bar opens or the gaps change. A fullscreen window covers it. Maximizing ends the snap.
- A window that cannot grow that large is centered in the half.
- A window that an application moves along with a drag, such as a browser window that follows a dragged tab, does not snap.

## Rules

A rule sets options for the windows that match its pattern. Set rules with `rule()` in the config or with `shalec rule -a`.
Patterns are fnmatch-style globs in the form `class`, `class:instance` or `class:instance:title`. Missing parts and `*` match
anything. For Wayland applications `class` is the app ID; Xwayland provides class and instance.

When several rules set the same option for one window, the first one in `shalec rule -l` wins, and [`shalec node
--override`](ipc.md#node-for-windows-and-the-cells-of-the-tree) wins over all of them. The rules of the config come first, in
the order of the file, and a rule from `shalec rule -a` comes after them. So after `rule("org.keepassxc.KeePassXC", {private
= "hide"})` in the config, `shalec rule -a org.keepassxc.KeePassXC private=black` changes nothing. Remove the first rule with
`shalec rule -r`, or use `node --override`. A reload that changes a rule of the config puts all of them after the rules from
`shalec`. A reload that changes none of them keeps the order.

| Option | Values | Effect |
| --- | --- | --- |
| `workspace` | [selector](ipc.md#4-selectors) | Workspace to open on: `3`, or `desk/3` for the subspace of workspace 3 on monitor `desk` |
| `monitor` | [selector](ipc.md#4-selectors) | Monitor to open on |
| `state` | `tiled`, `floating`, `fullscreen`, `maximized`, `scratchpad` | Window state to open in. `floating` overrides a window's request to open maximized |
| `level` | `below`, `normal`, `above` | Stacking level among windows of the same kind: tiles among tiles, floating windows among floating windows. Floating windows are always in front of tiles |
| `go_to_window` | boolean | With `workspace` or `monitor`: shale shows the place where the window opens and focuses the window. Without it the focus stays where it is |
| `sticky` | boolean | The window floats and appears on every subspace that its monitor shows |
| `minimized`, `marked`, `urgent` | boolean | The window opens with this flag |
| `protected` | boolean | The window opens protected: `node -c` and taskbars cannot close it, but `node -k` and the application itself can. `node -g protected=off` removes the flag |
| `size` | `WIDTHxHEIGHT`, each in px or % | Size including the border, when the window floats for the first time or opens as a scratchpad: `800x600`, `50%x80%`. A percentage is of the subspace without the bars. A larger size is reduced to that area. A window with a fixed size keeps it |
| `position` | `X,Y`, each in px or % | Position of a window without a tile, applied together with `size` and on the same subspace. `20,40` counts from the left and top edges, `-20,-40` from the right and bottom edges. A percentage is a share of the free space: `50%,100%` is centered at the bottom. The window stays inside the subspace. Without this option the window is centered |
| `idle_inhibit` | `visible`, `focus`, `fullscreen`, `off` | Pauses the idle stages and idle clients while the window is visible on its monitor, is focused, or is fullscreen on its monitor. `off`: not even when the window asks for it. A locked session is never kept awake |
| `activation` | `focus`, `urgent`, `off` | What a window receives when it asks for focus: focus, even without a click or key press before and on a hidden subspace; the urgent flag; or nothing. Without a rule: focus after a click or key press, otherwise the urgent flag. A bell in a window without the focus sets the urgent flag, except with `off`. A new window receives its first focus as usual, and a click or a bar can always focus it |
| `border` | boolean | Draw the border. Without it the content fills the border's space. Applies to open windows too |
| `private` | `false`, `"hide"`, `"black"` | `"hide"`: captures of the monitor leave the window out and show what is behind it. `"black"`: captures show black in its place. The monitor itself shows the window as usual; see [private windows](#private-windows). Applies to open windows too |
| `x11_popup_focus` | boolean | Whether an X11 popup (override-redirect), such as a menu or a launcher, receives keyboard input |
| `opacity` | 0 to 1 | Overrides `opacity.default` |
| `corner` | 0 px or more | Overrides `corner.radius` |
| `blur` | boolean | Blur what is behind the window. Also needs `blur.enabled` |
| `blur_xray` | boolean, `auto` for a layer surface | Overrides `blur.xray` |
| `blur_strength` | 0 to 10 | Blur strength of a layer surface, up to the strongest `blur.strength`. A weaker surface is blurred again on every change behind or inside it, with xray too |
| `blur_ignore_transparent` | boolean | Overrides `blur.ignore_transparent` |
| `dim_unfocused` | 0 to 1 | Overrides `dim_unfocused.strength` |
| `animation` | name | The window's [animation](lua.md#animations), overriding `animation.profile` |
| `focused_border_color`, `unfocused_border_color`, `urgent_border_color` | colors, without spaces | The window's [border](#borders) in this state |
| `marked_border_color`, `protected_border_color`, `sticky_border_color`, `floating_border_color`, `recording_border_color`, `private_border_color`, `keyboard_grabbed_border_color`, `maximized_border_color`, `keeps_awake_border_color`, `monitor_focused_border_color`, `unresponsive_border_color` | color, or empty for none | Color that the window's border shows for this [state](#states-in-the-border) |

`private` matches the window's current title. The other options match the title that the window has when it opens or when the
rules change.

Lua `rule()` reports and skips an unknown option, an invalid value, and a value that contains a space. `shalec rule -a` rejects a
rule with any of these. A changed rule for effects or the animation also applies to open windows. To change one open window only,
use [`shalec node --override`](ipc.md#node-for-windows-and-the-cells-of-the-tree).

## Borders

```lua
config("focused_border_color", "#5CC4C4,#C678DD,45deg")
config("sticky_border_color", "#E5C07B")
config("border.fade_ms", 150)
config("border.turn_ms", 6000)
rule("ghostty", {focused_border_color = "#98C379,#5CC4C4,90deg"})
```

- A gradient runs over the whole window, from the first color to the last. The angle gives the direction of the last color:
  `0deg` is right, `90deg` is down, and so on clockwise. The default angle is `0deg`.
- A marked, protected, sticky or floating window shows the color of that flag at the end of its border, so the focus color stays
  beside it. [More states](#states-in-the-border) work the same way.
- An urgent window keeps its urgent color even when it receives focus because its workspace appears, a swipe ends on it, or
  another window closes. The urgent flag ends with the first key press, click, scroll or pointer motion in the window, or when a
  command or a bar selects the window. A modifier alone or a bound key does not end it.
- `border.fade_ms` applies to every color change: focus, the urgent flag, another flag or a setting. The angle does not fade.
- `border.turn_ms` rotates the gradient of the focused window, in at most 30 steps per second. Each step redraws only the pixels
  of the border. The rotation pauses while no pixel of the border is visible, while the session is locked or idle, in the
  Overview, on a text console, and on battery.

### States in the border

Each state has its own setting, `NAME_border_color`, and shows nothing while that setting is empty. The event stream and Lua
report the states [as fields of the window](stream.md), with or without a color.

These states are drawn after the focus color. The first row is at the very end of the border.

| State | Shown when the window |
|---|---|
| `recording` | is being recorded, alone or with the monitor that shows it. The application that records is not marked |
| `private` | is left out of captures of its monitor by the rule `private` |
| `keyboard_grabbed` | has focus and receives the keys that shale has bindings for, because a remote desktop or a virtual machine asked for them |
| `protected`, `sticky`, `marked`, `floating` | has this flag, or floats |
| `maximized` | is maximized |
| `keeps_awake` | keeps the session awake right now, because its application asks for it or because of the rule `idle_inhibit` |

These two states replace the focus color. An urgent window's own color takes precedence over both.

| State | Shown when the window |
|---|---|
| `unresponsive` | belongs to an application that has not answered for 10 s |
| `monitor_focused` | is on a monitor without focus, and receives focus when you switch to that monitor. Replaces only `unfocused_border_color` |

- A border has at most 8 colors. One focus color always stays, and the last colors of its gradient are dropped first. When more
  than 7 states apply, the last one in the table is left out. The first table has nine states, but `recording` and `private`
  never apply together, so at most eight apply at once, and then `keeps_awake` is left out.
- Shale pings an application when you turn to its window: when the window receives focus, a click or a key press. It pings no
  application at rest. A Wayland application answers for all its windows, so they change together. An X11 application is pinged
  only if it supports `_NET_WM_PING`. The color disappears when the answer arrives, even a late one.

### What counts as a recording

- A recording starts with the second frame that an application captures from the same monitor or window, so a single screenshot
  does not count. On a monitor where nothing changes, that can take a second.
- It ends when the `ext-image-copy-capture` session ends, or 1 s after the last `wlr-screencopy` frame.
- A bar with a live preview of a window records that window too. The Overview and other images that shale draws itself do not
  count.
- Shale does not see an application that reads the screen from the kernel, bypassing shale, or one that opens a new
  `ext-image-copy-capture` session for each frame.
- A private window is left out of a recording of its monitor, so it does not count as recorded.
- The recording shows the border as the monitor does, including the color for `recording`.

## Private windows

A private window is left out of screenshots, recordings and screen sharing, with the exceptions listed under
[Limits of private windows](#limits-of-private-windows). The rule `private` makes a window private:

```lua
rule("org.keepassxc.KeePassXC", {private = "black"})
rule("firefox:*:*Private Browsing*", {private = "hide"})
```

You see the window as usual on the monitor, in the Overview and on a mirrored monitor. In a capture of the monitor through
wlr-screencopy or ext-image-copy-capture, shale replaces it:

- `private = "hide"`: the capture shows what is behind the window, as if it were not there, without its border and shadow.
- `private = "black"`: the capture shows a black area. Viewers can tell that a window is there, and how large it is. Its border
  and the border colors stay visible.

The same applies to its popups and X11 menus, the popup of an input method, content dragged out of it, and its last frame while it
fades out. Blurred glass of a bar or a neighboring window shows nothing of it in the capture. The monitor itself does not change.
Where shale cannot draw what is behind the window, the window is black. A capture of the window alone receives no frames, and a
running capture ends when the window gets the rule. A mirrored monitor is entirely black in a recording while its source shows a
private window.

### Limits of private windows

- A dialog is a separate window and needs its own rule that matches it.
- A title match applies only from the moment the application sets the title, which can be after its first frame. A class match has
  no such gap.
- X11 applications can read each other's windows through Xwayland. Shale does not see that.
- With `private = "hide"`, a recording shows what moves behind the private window, so the applications there keep drawing while it
  runs. A single screenshot shows what they drew last.
- In Lua an invalid value is an error and the option is skipped, so the window is not private. Run `shale --check-config` after an
  edit.
- The title and the app ID stay in the window list. The event stream marks the window as `private`, so a bar can keep its title out
  of captures.
