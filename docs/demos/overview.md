# Overview

The Overview shows all workspaces and windows at once, as live previews. Window titles come from a desktop shell.

## Workspaces, keys and search

Each workspace shows as a thumbnail; arrows and the pointer move the selection, and typing darkens the windows that do not match. Good for finding one window among many.

[Each workspace shows as a thumbnail of its monitor. The selection moves with the arrows and the pointer, and while a name is typed, the windows that do not match turn dark](https://github.com/0mega24/shale/blob/media/ov_keys-web.mp4)

```lua
config({["overview.select_on_hover"] = true, ["overview.selection_width"] = 3})
bind("super+o", "shalec overview toggle")
```

Shows: [`overview [toggle|open|close]`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview.style`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.select_on_hover`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.selection_color`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.selection_width`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.dim_color`](../settings.md#scratchpad-bindings-session-and-idle), [`Super+O`](../keys.md#default-keys-initlua)

## Drag, scroll and click

Drag a window to another workspace; the wheel scrolls the row, and a middle click closes a card. Good for sorting windows after a long day.

[A window is dragged from one thumbnail to the next workspace, and the row scrolls on to the empty workspaces, which have thumbnails too](https://github.com/0mega24/shale/blob/media/ov_drag-web.mp4)

```lua
config({["overview.empty_workspaces"] = true, ["overview.workspace_gap"] = 24})
```

Shows: [`overview.empty_workspaces`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.workspace_gap`](../settings.md#scratchpad-bindings-session-and-idle)

## All windows in rows

The windows of all workspaces in rows, or only those of one application. Good for finding every terminal at once.

[The windows of all workspaces in rows, first only those of one application, then all](https://github.com/0mega24/shale/blob/media/ov_rows-web.mp4)

```lua
bind("super+a", "shalec overview --style windows")  -- all windows
bind("super+shift+a", "shalec overview --style windows --filter current-app")  -- those of this application
```

Shows: [`overview --style windows`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview --filter`](../ipc.md#overview-for-all-windows-at-a-glance)

## The switcher

One row of windows in the order of last use while the key is held; a quick press returns to the previous window. Good for going back and forth between two windows.

[One row of windows in the order of last use, while the key is held. A quick press returns to the previous window](https://github.com/0mega24/shale/blob/media/ov_switch-web.mp4)

```lua
bind("super+Tab", "shalec overview open --style switcher")
bind("super+shift+Tab", "shalec overview open --style switcher --reverse")
config("overview.switcher_release_key", "Super_L")
```

Shows: [`overview --style`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview --style switcher`](../ipc.md#overview-for-all-windows-at-a-glance), [`overview --reverse`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview.switcher_release_key`](../settings.md#scratchpad-bindings-session-and-idle)

## Across two monitors

Drag a window from a workspace on one monitor to a workspace on the other. Good for moving work between a laptop and its desk monitor.

[A window is dragged from a workspace on one monitor to a workspace on the other](https://github.com/0mega24/shale/blob/media/m_overview-web.mp4)

## From top to bottom

The thumbnails stack from top to bottom. Good on an upright monitor.

[The workspace thumbnails stacked from top to bottom](https://github.com/0mega24/shale/blob/media/ov_vertical-web.mp4)

```lua
config({["overview.direction"] = "vertical", ["overview.workspace_label_height"] = 24})
```

Shows: [`overview.direction`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.workspace_label_height`](../settings.md#scratchpad-bindings-session-and-idle)

## With columns

The thumbnail of a columns workspace shows its whole strip, also the part outside the monitor.

[A thumbnail of a columns workspace shows its whole strip, including the part outside the monitor](https://github.com/0mega24/shale/blob/media/ov_scroll-web.mp4)

## Minimized windows

All windows of a workspace are minimized, and the Overview finds one by its name and brings it back. Good for clearing the desk without closing anything.

[All windows of a workspace are minimized. One is found by its name in the Overview and comes back](https://github.com/0mega24/shale/blob/media/ov_hidden-web.mp4)

```lua
bind("super+shift+m", "shalec workspace --minimize")
```

Shows: [`workspace --minimize`](../ipc.md#workspace-for-a-workspace-on-all-its-monitors)

## The look of the Overview

The Overview opens over a blur, and the previews update at a lower rate to save power.

[The Overview opens with blur behind it, and the previews update at a lower rate](https://github.com/0mega24/shale/blob/media/ov_look-web.mp4)

```lua
config({["overview.blur"] = true, ["overview.card_fps"] = 15})
```

Shows: [`overview.blur`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.card_fps`](../settings.md#scratchpad-bindings-session-and-idle)

## Without a clip

The Overview by script, the rest of its settings, and its hooks:

```sh
shalec overview open --style workspaces
shalec overview search term   # as if term were typed
shalec overview select 12     # select the card of window 12
```

```lua
config({["overview.filter"] = "current-workspace", ["overview.animation"] = "quick", ["overview.inner_gap"] = 16,
        ["overview.outer_gap"] = 24, ["overview.min_scale"] = 0.3, ["overview.max_card_scale"] = 0.8})
on("overview", function(new, old)
    if new and not old then shale.spawn("playerctl pause") end  -- the Overview opens
end)
-- A card is a window in the Overview, a thumbnail a workspace, with the fields of the event stream.
on("card", function(new, old) if new and not old then shale.spawn("logger -t shale card") end end)
on("thumbnail", function(new, old) if new and not old then shale.spawn("logger -t shale thumbnail") end end)
```

Shows: [`overview --style workspaces`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview search TEXT`](../ipc.md#overview-for-all-windows-at-a-glance), [`overview select NODE`](../ipc.md#overview-for-all-windows-at-a-glance),
[`overview.filter`](../settings.md#scratchpad-bindings-session-and-idle), [`overview.animation`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.inner_gap`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.outer_gap`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.min_scale`](../settings.md#scratchpad-bindings-session-and-idle),
[`overview.max_card_scale`](../settings.md#scratchpad-bindings-session-and-idle), [`overview`](../lua.md#hooks), [`card`](../lua.md#hooks),
[`thumbnail`](../lua.md#hooks)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
