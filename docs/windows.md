# Windows: rules, borders, tabs, and the layouts columns and canvas

## Rules

Patterns are fnmatch-style globs in `class`, `class:instance`, or
`class:instance:title` form. Missing parts and `*` match anything. For Wayland
clients, `class` maps to the app ID; Xwayland supplies class and instance.

| Option | Values | Effect |
| --- | --- | --- |
| `workspace` | [selector](ipc.md#4-selectors) | The workspace it opens on: `3`, or `desk/3` for its subspace on that monitor |
| `monitor` | [selector](ipc.md#4-selectors) | The monitor it opens on |
| `state` | `tiled`, `floating`, `fullscreen`, `maximized`, `scratchpad` | How it opens. `floating` wins over a window that asks to open maximized |
| `level` | `below`, `normal`, `above` | Below the others, between them or above them: the other tiles for a tile, the other floating windows for a floating one. A floating window is always in front of the tiles |
| `go_to_window` | boolean | With `workspace` or `monitor`: shale shows the place where the window opens, and the window gets the focus. Without it the focus stays where it is |
| `sticky` | boolean | The window floats, and is on each subspace that its monitor shows |
| `minimized`, `marked`, `urgent` | boolean | The window opens with this flag |
| `protected` | boolean | The window opens protected: `node -c` and a taskbar do not close it. `node -k` and the window itself still do. `node -g protected=off` ends it |
| `size` | `WIDTHxHEIGHT`, each in px or % | Size with the border when the window floats for the first time, or as a scratchpad: `800x600`, `50%x80%`. A % is of the subspace without the bars. A larger size is cut to that room. A window of one fixed size keeps it |
| `position` | `X,Y`, each in px or % | Place of a window that has no tile, at the same time as `size` and in the same subspace. `20,40` is from the left and top edge, `-20,-40` from the right and bottom one. A % is a part of the free room: `50%,100%` is in the middle at the bottom. The window stays in the subspace. No rule: the middle |
| `idle_inhibit` | `visible`, `focus`, `fullscreen`, `off` | Holds the idle stages and the idle clients while the window is on the monitor, has the focus, or is fullscreen on the monitor. `off`: not even when the window asks for it. A locked session is never held |
| `activation` | `focus`, `urgent`, `off` | What the window gets when it asks for the focus: the focus, also with no press or key before it and also on a hidden subspace; the urgent mark; or nothing. No rule: the focus after a press or key, else the mark. A new window gets its first focus as before, and a click or a bar can always focus it |
| `border` | boolean | Draw the border; without it the content takes its room. Open windows follow too |
| `private` | `false`, `"hide"`, `"black"` | `"hide"`: a picture of the monitor leaves the window out and shows what is behind it. `"black"`: it is black there. The monitor shows it as always; see [private windows](#private-windows). Open windows follow too |
| `x11_popup_focus` | boolean | Whether an X11 popup (override-redirect), such as a menu or a launcher, gets the keyboard |
| `opacity` | 0–1 | In place of `opacity.default` |
| `corner` | 0 px or more | In place of `corner.radius` |
| `blur` | boolean | Blur what is behind the window. It also needs `blur.enabled` |
| `blur_xray` | boolean, `auto` for a layer surface | In place of `blur.xray` |
| `blur_strength` | 0–10 | Blur strength of a layer surface, up to the strongest `blur.strength`. A lower one is blurred again on each change below or in it, also with xray |
| `blur_ignore_transparent` | boolean | In place of `blur.ignore_transparent` |
| `dim_unfocused` | 0–1 | In place of `dim_unfocused.strength` |
| `animation` | name | The [animation](lua.md#animations) of the window, in place of `animation.profile` |
| `focused_border_color`, `unfocused_border_color`, `urgent_border_color` | colors, without a space | The [border](#borders) of the window in this state |
| `marked_border_color`, `protected_border_color`, `sticky_border_color`, `floating_border_color`, `recording_border_color`, `private_border_color`, `keyboard_grabbed_border_color`, `maximized_border_color`, `keeps_awake_border_color`, `monitor_focused_border_color`, `unresponsive_border_color` | color, or empty for none | What its border shows in this [state](#states-in-the-border) |

For `private` the title of a window counts as it is now; the other options look at it when the window opens or the rules change.

Lua `rule()` reports and skips an option that is not in this table, a value that does not fit, and a
value with a space in it. `shalec rule -a` refuses a rule with one of these. A change of a rule for effects or the
animation holds for open windows too. For one open window alone there is [`shalec node --override`](ipc.md#node--windows-and-the-cells-of-the-tree).

## Borders

```lua
config("focused_border_color", "#5CC4C4,#C678DD,45deg")
config("sticky_border_color", "#E5C07B")
config("border.fade_ms", 150)
config("border.turn_ms", 6000)
rule("ghostty", {focused_border_color = "#98C379,#5CC4C4,90deg"})
```

- A gradient goes over the whole window, from the first color to the last one. The angle says where the last one is:
  `0deg` right, `90deg` at the bottom, and so on clockwise. Without an angle it is `0deg`.
- A marked, protected, sticky or floating window shows the color of that flag at the end of its border, so the color
  of the focus stays beside it. There are [more such states](#states-in-the-border).
- An urgent window has its color also when it gets the focus because its workspace shows, a swipe ends at it, or another window
  closes. The mark ends with the first key, click, wheel or pointer move in the window, or when a command or a bar names it. A
  modifier alone or a key of a bind does not end it.
- `border.fade_ms` counts for each change of the colors: the focus, the urgent mark, a flag or a setting. The angle does not fade.
- `border.turn_ms` turns the gradient of the focused window, in at most 30 steps in a second. Each step draws only the
  pixels of the border. It stands still while no pixel of the border is seen, while the session is locked or idle,
  in the Overview, on a text console, and on battery.

### States in the border

Each state has a color of its own, `NAME_border_color`, and shows nothing while that is empty. The event stream and Lua have the
states [as fields of the window](stream.md), also without a color.

These come after the color of the focus. The first one of the table is at the very end of the border.

| State | The window |
|---|---|
| `recording` | is being recorded, itself or with the monitor that shows it. It is not the program that records |
| `private` | is in no picture of the monitor, by the rule `private` |
| `keyboard_grabbed` | has the focus and gets the keys that shale has bindings for, as a remote desktop or a virtual machine asks for them |
| `protected`, `sticky`, `marked`, `floating` | has this flag, or floats |
| `maximized` | is maximized |
| `keeps_awake` | keeps the session awake now: its program asks for it, or the rule `idle_inhibit` |

These two take the place of the color of the focus. An urgent window has its own color before both.

| State | The window |
|---|---|
| `unresponsive` | belongs to a program that did not answer for 10 s |
| `monitor_focused` | is on a monitor without the focus, and gets it when you go there. Only in place of `unfocused_border_color` |

- A border has at most 8 colors. One color of the focus always stays, and the last ones of its gradient go first. When more than 7
  states are on, the last one of the table is left out. A private window is never recorded, so 8 can be on at once, and
  that is `keeps_awake`.
- A recording starts with the second picture that a program takes of the same monitor or window, so a screenshot shows nothing. On a
  monitor where nothing moves that can take a second. It ends with the session of `ext-image-copy-capture`, or 1 s after the last
  picture of `wlr-screencopy`. A bar with a live preview of a window records it too. The small windows in the Overview and other
  pictures that shale draws itself do not count. A program that reads the screen from the kernel, past shale, is not
  seen, and neither is one that opens a new session of `ext-image-copy-capture` for each picture.
- A private window is not in a recording of the monitor, so it does not count as recorded.
- The recording has the same border as the monitor, with the color for `recording` in it.
- Shale asks a program for an answer when you turn to its window: it gets the focus, a press or a key. At rest it asks nobody. The
  answer of a Wayland program is for all of its windows, so they change together. An X11 program is asked only if it says that it
  answers (`_NET_WM_PING`). The color goes when the answer comes, also a late one.

## Private windows

```lua
rule("org.keepassxc.KeePassXC", {private = "black"})
rule("firefox:*:*Private Browsing*", {private = "hide"})
```

Such a window looks normal on the monitor, in the Overview and on a mirror. A picture of a monitor
(wlr-screencopy, ext-image-copy-capture) has something else in its place:

- `private = "hide"`: what is behind it, as if the window was not there. Its border and shadow are not there either.
- `private = "black"`: black. Who sees the picture knows that a window is there, and how large it is.
  Its border and the colors of it stay visible.

The same holds for its popups and X11 menus, the popup of an input method, what is dragged out of it, and its last
picture while it fades out. The glass of a bar or a window beside it shows nothing of it in the picture. The monitor does
not change. If shale cannot draw what is behind a window, the window is black.
A capture of the window alone gets no picture, and one that runs ends when the window gets the rule.
A mirror is black as a whole in a recording while its source shows such a window.

- A dialog is a window of its own and needs a rule that matches it too.
- A title counts from the moment the program sets it, which can be after its first picture. The class has no such gap.
- X11 programs can read each other's windows through Xwayland. Shale does not see that.
- With `private = "hide"`, a recording shows what moves behind the private window, so programs there draw while it runs. A single
  picture shows what they drew last.
- In Lua a wrong value is an error and the option is skipped, so the window is not private: run `shale --check-config` after
  an edit.
- The title and the app ID stay in the window list. The event stream says that a window is `private`, so that a bar can leave
  its title out of the picture.

## Half of the monitor

With `config("floating.snap", true)` a floating window that you drag to an edge of the monitor fills that half when you let go: the
left, right, upper or lower one, inside the gaps and below the bars. The preview shows the half before that.

- It counts when the pointer is within 8 px of the edge, in a corner the nearer one. An edge with another monitor behind it counts too:
  move on, and nothing happens. Escape ends the drag, and the window stays where it is.
- Drag it away, and it has its old size again, at the pointer. `node -t floating` gives it back too.
- A resize, or a move by command, goes on from the half, and that is its own box from then on.
- It stays a floating window, above the tiles, which do not move. On another monitor it fills the same half there, and it follows when a bar
  opens or the gaps change. Fullscreen lies over it. Maximize ends it.
- A window that cannot be so large stands in the middle of the half.
- A window that a program carries along with a drag, as a browser with a tab, does not snap.

## Tabs

With `config("tabs.enabled", true)` several tiled windows can share one cell. One of them shows, and a flat row above it, inside
the same border, has a field for each. One workspace or one monitor can have it alone:
`config_for("web", "tabs.enabled", true)`. It works in each layout.

- **Into a row**: drag a window onto the row, to the place where you want it, or onto the top of a window without a row. By
  command `node A --tab B`, and `t` as the second key of `node --pick-place`. A new window joins the row that has the focus. With
  `tabs.new_window` `beside` it opens beside it.
- **Another tab**: click it, or `node --tab-show next` and `prev`, or give the window the focus in any other way. `node -f west` goes from the
  row to the window beside it, not along the tabs.
- **Their order**: drag a tab along the row, or `node --tab-order 0`, `next` or `prev`.
- **Out of it**: drag the tab to the edge of a window, also of its own, or to another monitor. By command `node --untab`. Each command
  that moves a window (`-v`, `-n`, `-D`, `-w`, `-m`) takes the tab alone, and `-s` changes the places of two windows.
  Monocle has no edges, and in a layout of the config that drag swaps the two windows: there `--untab` takes the tab out.
- A row with one tab left is an ordinary window. A tab that floats or is minimized has its place in the row again when it comes back.
- A fullscreen or maximized tab has no row. The focus on another tab ends maximize, and not fullscreen. A fullscreen window is no
  tile: it does not join or leave a row until it ends.
- A hidden tab gets no frames, as on a hidden workspace. The Overview has a card for each tab, and no row.
- `config("tabs.enabled", false)` puts the windows of each row beside each other: first the one that shows, then the others in
  their order.

The row has the [colors](settings.md#tree-layout-navigation-and-pointer) of the border, unless `tabs.focused_color`, `tabs.shown_color`,
`tabs.hidden_color` or `tabs.urgent_color` says something else. The [states in the border](#states-in-the-border) do not show in it.
Shale writes no titles.

### A shell that draws the tabs

The [event stream](stream.md#objects) has each tab with its place, and each thing that the row does is a command.

- **Letters on the fields of shale**: a surface in the layer `bottom` with an empty input region. The fields lie just below that
  layer, and the clicks go to shale.
- **All of it**: with `tabs.drawn_by` `shell` shale keeps the space free and draws nothing there. A surface that takes input over the row
  gets the clicks: `node ID -f` shows a tab, `--tab-order N` moves it, `--tab` and `--untab` take it to another place. Without
  input there shale does what it does with its own row.
- **Somewhere else**: with `tabs.height` `0` no space is lost, and the tabs work as before. The stream still has their order.
- The place of a tab is where it rests: while a window glides, the letters are there already. Another surface of the
  layer `bottom` can lie over the row.
- The title of a [private window](#private-windows) must not get into the picture. Write its app there.

## The columns

`config("layout.default", "columns")` puts the windows of a subspace in columns side by side. All of them together can be wider than the monitor. One
workspace can have it alone: `config_for("web", "layout.default", "columns")`.

- A new window opens as a column of its own at the right of the focused one. No other window gets smaller.
- The column with the focus is always whole in view, and the columns move only as far as it must for that. With
  `focus_follows_pointer` a column that is partly in view gets the focus and stays where it is, until a click or a key.
- A column that is wholly out of view draws nothing. One that is partly in view ends at the edge of the subspace: nothing of
  it shows on the next monitor, unless [the columns](#columns-over-several-monitors) go over both. A menu can lie over that edge, but while they move it ends at the edge of the monitor.
- `node -f west` and `east` go from column to column, and `node -v west` and `east` move a window the same way: one that is alone in its
  column passes the next column, and one of several gets a column of its own.
- `node -D SEL north` or `south`, or a drag to the upper or lower edge of a window, puts a window into a column. A drag to the
  left or right edge puts it between two columns.
- `node -r 0.4` sets the width of a column, `node -r next` and `prev` step through `columns.widths`, and a drag of an edge
  changes only the column at its left.
- With `gestures.follow_fingers` three fingers to the side move the columns, when one at that side is not whole in view. They stop
  at a column, which gets the focus. Else they pull the next workspace in.
- In the Overview a small workspace shows all its columns, scaled to fit.
- `subspace -l columns` and `subspace -l tree` change the layout of one subspace. The windows of a column are tiled as ever, and
  no change of the layout loses a window or its place.

### Columns over several monitors

With `layout.span` the columns go over all monitors that show the workspace, and each of them shows a part:
`config_for("web", "layout.default", "columns")` and `config_for("web", "layout.span", true)`. They go on from the right side of one
monitor to the left side of the next one, in the order in which they stand.

- The column with the focus is always whole on one monitor. Another one can lie over the bezel, and each monitor then shows its half.
- `node -f west` and `east`, `node -v` and three fingers go along all columns, and all monitors move at once. A new window opens
  at the right of the focused one, also when the next monitor is empty.
- When one of the monitors shows another workspace, or is unplugged, the others keep what they show. The columns that were there stay,
  out of view, and the focus or the fingers bring them in. When the monitor is back, it shows its part again.
- After the last column three fingers change the workspace of the focused monitor only.
- A width is a share of the narrowest monitor of the workspace, so that each column fits on each of them.
- Fullscreen covers the monitor where the column was. A floating window stays on its monitor.
  While that one is away it is on one that shows the row, and home when it is back.
- A window that leaves fullscreen comes back on the monitor where it was, with the focus: when its column would lie below a fullscreen
  window of another monitor, the columns move for it, as far as they go.
- A column over the bezel has the scale of the monitor with most of it, and is less sharp on the other one when that has another scale.
- Only monitors with the same top and the same height in the layout share their columns. Others have their own, as without `layout.span`.
  When a monitor gets another height, the columns break in two, and a column over the bezel ends at the monitor of its own part.

## The canvas

`config("layout.default", "canvas")` puts the windows of a subspace on a plane without an end, and the subspace shows a part of
it: the view. One workspace can have it alone: `config_for("mail", "layout.default", "canvas")`.

- A new window takes `canvas.width` and `canvas.height` of the view and touches the focused window: at its right, below it, at
  its left or above it. A free side that is in view comes first. No other window moves or gets smaller.
- No two windows overlap. One that closes or floats leaves a hole, and a later window can take it.
- The window with the focus is whole in view when a command or a click gives it the focus. The view moves only as far as it must
  for that. With `focus_follows_pointer` a window that is partly in view gets the focus and the view stays, until a click or a key.
- With `gestures.follow_fingers` three fingers move the view in each direction, and it stays where they let go. A workspace without a
  window is pulled as ever, and a [gesture](ipc.md) with four fingers can change the workspace. `subspace -v DX DY` moves the
  view too: `subspace -v 0.5 0` by half of its width to the right. The fingers are tested with a pretended touchpad, not with a real one.
- When the view leaves the window with the focus, the window nearest to the middle gets it. When none is in view, none has the
  focus, and `node focused -f` goes back to the last one. A strip of the plane with a window always stays in view.
- `node -v DIR` moves a window to the next free place on that side, over other windows if it must. `node -s` lets two windows
  change places, and `node -D` puts one beside another.
- A drag puts a window at the free place nearest to where you let go, and the preview shows it. At the edge of the monitor the
  view goes along.
- With `canvas.free_placement` a window stays exactly where you let go, with as much room around it as you like, and so does the view. Within
  8 pixels of an edge of a window beside it, or of the view, it goes to that edge. An occupied place gives the nearest free one, so no
  window ever lies on another one. By key `node -v DX DY` moves the window by pixels: it goes to the free place nearest to where it
  would land, and can pass a window that is in the way. `node --place X,Y,WIDTHxHEIGHT` gives it a box in the view. A move by key
  brings the whole window into view, and a drag leaves the view where you put it. Such a place stays over an unplug, a scale and
  another layout, as each one does.
- `node -r 0.4` sets the width of a window, and `next` and `prev` step through `columns.widths`. `node -z` and a drag of an edge
  change one side. A window that gets larger pushes what is in its way, and one that gets smaller pulls nothing back.
- A canvas ends at the edges of its subspace, but the plane does not. So only `node -m` or a drag takes a window to the next
  monitor. `node -f DIR` goes there when no window of the canvas is on that side and `navigation.cross_monitor` is set.
- In the Overview a small workspace shows all of its windows, scaled to fit.
- Dialogs and other floating windows stay on the monitor when the view moves.
- `subspace -l canvas` and `subspace -l tree` change the layout of one subspace. At first each window lies where it was. Later
  the canvas has the places that it had, and the tree has its own. Preselections and empty cells are only for the tree.

### One canvas over several monitors

With `layout.span` the monitors that show a workspace show one plane, and each of them a part of it. The plane goes on at the next
monitor, and the bezel takes no space. What is said of [columns](#columns-over-several-monitors) holds here too: which monitors share them,
that the window with the focus is whole on one of them, what stays when a monitor goes or shows another workspace, and that a size is a
share of the narrowest one. The rest is as on one monitor, with these differences:

- The view moves on all of them at once, by the fingers, by `subspace -v` or by the focus. A drag moves it at the outer edges only.
- `node -v`, `node -m` and a drag take a window over the bezel. It then belongs to the monitor where you put it, and lies there in
  the other layouts too. A move of the view changes no such thing.
- When the view leaves the focused monitor without a window, none has the focus, also when another monitor shows one. The next `node -f`
  or a move of the view gives it back.
- When two canvases become one, each monitor goes on showing what it did. A window that is then in the way of another one goes to the
  next free place at its right.
