# Layouts

Each workspace has its own layout. Change it with a key, a setting or a command. [Windows and layouts](../windows.md#layouts) has the details.

## Tree layout

Each new window splits the focused tile along its longer side, and one command each resizes, swaps, flips, evens out or rotates the tiles. Good for a few windows that you arrange by key.

[Four windows open, each splitting the focused tile. Commands resize, swap, flip, equalize and rotate them. A window closes and its neighbor takes the space](https://github.com/0mega24/shale/blob/media/tiles-web.mp4)

```lua
config("split_ratio", 0.6)  -- the first window of a new split gets 60 %
bind("super+ctrl+l", "shalec node -z east 40 0")
bind("super+s", "shalec node -s west")
bind("super+e", "shalec node focused.parent -E")
bind("super+shift+v", "shalec node focused.parent -F vertical")
```

Shows: [`tiled`](../windows.md#window-states), [`split_ratio`](../settings.md#tree-layout-navigation-and-pointer),
[`node --ratio`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --resize`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --swap`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --flip`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --equalize`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --balance`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --circulate`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --to-node`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --focus`](../ipc.md#node-for-windows-and-the-cells-of-the-tree)

## Choose the place first

Mark where the next window goes before you open it, keep an empty place for it, or split a cell into equal parts. Good for building a layout on purpose rather than in the order windows open.

[A colored area marks where the next window goes, the focused window keeps 30 % of the height and the new one gets the rest, and a cell splits into three](https://github.com/0mega24/shale/blob/media/presel-web.mp4)

```sh
shalec node -p south        # the next window opens below this one
shalec node -o 0.3          # this one keeps 30 % of the height: -o is the upper or left part
shalec node -i              # an empty place beside the focused window
shalec node --split east 3  # three equal cells side by side
shalec subspace --add-spacer
```

Shows: [`preselect.color`](../settings.md#tree-layout-navigation-and-pointer),
[`preselect.fill_alpha`](../settings.md#tree-layout-navigation-and-pointer),
[`node --preselect`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --preselect-ratio`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --insert-slot`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --split`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`subspace --add-spacer`](../ipc.md#subspace-for-the-subspaces-of-a-monitor)

## Columns layout

Each window gets a column in a strip that scrolls to the focused one; a new column does not shrink the others. Good for many windows side by side on a wide monitor.

[Windows open as columns in a strip wider than the monitor. A key cycles the width of the focused column, and the strip scrolls to it](https://github.com/0mega24/shale/blob/media/columns-web.mp4)

```lua
config("layout.default", "columns")
config("columns.widths", "1/3 0.5 2/3")
bind("super+r", "shalec node -r next")  -- the next width of the list
```

Shows: [`columns.width`](../settings.md#tree-layout-navigation-and-pointer), [`columns.widths`](../settings.md#tree-layout-navigation-and-pointer),
[`layout.default`](../settings.md#tree-layout-navigation-and-pointer)

## Canvas

Windows sit on a surface larger than the monitor, and you pan the view across it. Good for many windows at sizes of their own, placed by hand.

[New windows open on a canvas, each at a set share of the view. Keys pan the view, and one window is placed at an exact box](https://github.com/0mega24/shale/blob/media/canvas-web.mp4)

```lua
config({["canvas.width"] = 0.5, ["canvas.height"] = 0.6})  -- a new window, as a share of the view
bind("super+shift+c", "shalec subspace -l canvas")
bind("super+alt+l", "shalec subspace -v 1 0")   -- one view to the right
bind("super+alt+h", "shalec subspace -v -1 0")
```

Shows: [`canvas.free_placement`](../settings.md#tree-layout-navigation-and-pointer),
[`canvas.height`](../settings.md#tree-layout-navigation-and-pointer), [`canvas.width`](../settings.md#tree-layout-navigation-and-pointer),
[`subspace --pan`](../ipc.md#subspace-for-the-subspaces-of-a-monitor), [`node --place`](../ipc.md#node-for-windows-and-the-cells-of-the-tree)

## Monocle, plugin layouts and your own

The same windows in monocle, in three layouts from Lua plugins, and in a layout written in Lua; see [Lua and scripts](lua.md). Good when one layout does not fit every task.

[The same windows in monocle without border or gaps, then in the even_columns, master_stack and centered_master layouts, then in a Lua layout from the config](https://github.com/0mega24/shale/blob/media/layouts-web.mp4)

```lua
plugin("master_stack", {ratio = 0.6})
config({borderless_monocle = true, gapless_monocle = true})
bind("super+l", "shalec subspace -l next")  -- to monocle, and back to the default layout
```

Shows: [`borderless_monocle`](../settings.md#tree-layout-navigation-and-pointer),
[`gapless_monocle`](../settings.md#tree-layout-navigation-and-pointer), [`layout`](../configuration.md#the-calls),
[`even_columns`](../lua.md#included-plugins), [`master_stack`](../lua.md#included-plugins), [`centered_master`](../lua.md#included-plugins)

## Tabs

Several windows share one tile below a thin row of tabs, and a desktop shell can draw the row itself (`tabs.drawn_by`). Good for a browser and its docs, or terminals that need the full height.

[A window is dragged into the tab row of another, moved along the row and taken out. An urgent tab shows its own color](https://github.com/0mega24/shale/blob/media/tabs-web.mp4)

```lua
config("tabs.enabled", true)
bind("super+g", "shalec node --tab west")
bind("super+shift+g", "shalec node --untab")
bind("super+bracketright", "shalec node --tab-show next")
```

Shows: [`tabs.drawn_by`](../settings.md#tree-layout-navigation-and-pointer), [`tabs.enabled`](../settings.md#tree-layout-navigation-and-pointer),
[`tabs.focused_color`](../settings.md#tree-layout-navigation-and-pointer), [`tabs.height`](../settings.md#tree-layout-navigation-and-pointer),
[`tabs.hidden_color`](../settings.md#tree-layout-navigation-and-pointer), [`tabs.new_window`](../settings.md#tree-layout-navigation-and-pointer),
[`tabs.shown_color`](../settings.md#tree-layout-navigation-and-pointer), [`tabs.urgent_color`](../settings.md#tree-layout-navigation-and-pointer),
[`node --tab`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --untab`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --tab-show`](../ipc.md#node-for-windows-and-the-cells-of-the-tree)

## With the mouse

Hold the modifier and drag: the left button moves, the right one resizes at a corner, the middle one at a side, and a colored area shows where a tile lands. Good when your hand is on the mouse anyway.

[A tile is dragged onto each edge of another, and a colored area shows where it will land. Corners and sides resize](https://github.com/0mega24/shale/blob/media/mouse-web.mp4)

```lua
config({["pointer.modifier"] = "super", ["drop_preview.fill_alpha"] = 0.25})
```

Shows: [`pointer.left_drag`](../settings.md#tree-layout-navigation-and-pointer),
[`pointer.middle_drag`](../settings.md#tree-layout-navigation-and-pointer), [`pointer.modifier`](../settings.md#tree-layout-navigation-and-pointer),
[`pointer.right_drag`](../settings.md#tree-layout-navigation-and-pointer), [`drop_preview.color`](../settings.md#tree-layout-navigation-and-pointer),
[`drop_preview.duration_ms`](../settings.md#tree-layout-navigation-and-pointer),
[`drop_preview.empty_fill_alpha`](../settings.md#tree-layout-navigation-and-pointer),
[`drop_preview.empty_scale`](../settings.md#tree-layout-navigation-and-pointer),
[`drop_preview.fade_duration_ms`](../settings.md#tree-layout-navigation-and-pointer),
[`drop_preview.fill_alpha`](../settings.md#tree-layout-navigation-and-pointer)

## Place a window with two keys

The first key, a direction, picks the window to place yours next to, and the second the side. Shale draws no letters: a desktop shell such as Lattice shows them, from the event stream. Good for moving a window across a busy monitor without the mouse.

[Letters appear on the windows. The first key picks a window, the second the side where the moved window goes](https://github.com/0mega24/shale/blob/media/chord-web.mp4)

```lua
bind("super+p", "shalec node --pick-place")
```

Shows: [`node --pick-place`](../ipc.md#node-for-windows-and-the-cells-of-the-tree)

## Minimum size of a tile

A new window that would make a tile smaller than the minimum opens floating instead. Good on a small laptop monitor.

[Windows open until a new tile would be too small. The next window opens floating](https://github.com/0mega24/shale/blob/media/min_size-web.mp4)

```lua
config({["layout.min_window_width"] = 400, ["layout.min_window_height"] = 300})
```

Shows: [`layout.min_window_width`](../settings.md#tree-layout-navigation-and-pointer),
[`layout.min_window_height`](../settings.md#tree-layout-navigation-and-pointer)

## Without a clip

These do what a clip above shows, by command or by setting:

```sh
shalec subspace -l columns        # the layout of the focused subspace
shalec node --tab-order next      # the focused tab one place on in its row
shalec node -D 12 east            # the focused tile beside window 12, as a drag drops it
```

```lua
config({["layout.min_window_width_ratio"] = 0.2, ["layout.min_window_height_ratio"] = 0.2})  -- a share of the monitor
-- pick_place: the two keys of --pick-place are in progress; a shell draws its letters from it.
on("pick_place", function(new, old)
    if new and not old then shale.spawn("logger -t shale pick-place") end
end)
```

Shows: [`subspace --layout`](../ipc.md#subspace-for-the-subspaces-of-a-monitor),
[`node --tab-order`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --drop`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`layout.min_window_width_ratio`](../settings.md#tree-layout-navigation-and-pointer),
[`layout.min_window_height_ratio`](../settings.md#tree-layout-navigation-and-pointer), [`pick_place`](../lua.md#hooks)

### Columns on one workspace, wider gaps on one monitor

```lua tab="Lua"
config_for("3", "layout.default", "columns")
config_for("DEL:U2720Q:ABC123", "outer_gap", 16)
```

```nix tab="Nix"
programs.shale = {
  scopes."3".layout.default = "columns";
  scopes."DEL:U2720Q:ABC123".outer_gap = 16;
};
```

```sh tab="shalec"
shalec config -w 3 layout.default columns
```

Shows: [`config_for`](../configuration.md#the-calls), [`config -w <SEL> <KEY> [VALUE]`](../ipc.md#config-for-settings),
[`programs.shale.scopes`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
