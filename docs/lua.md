# Lua: functions, hooks, layouts and plugins

Beyond settings, `init.lua` can run Lua code when you press a key, when the session changes or when a script sends a command, and it
can arrange tiled windows itself. This page covers functions, hooks, timers, layouts, animations and Lua plugins. Every call is
listed in [Configuration](configuration.md#the-calls).

## Functions

`bind`, `gesture`, `on` and `command` accept a Lua function in place of a shell command.

```lua
bind("super+Return", function()
    local gap = tonumber(shale.run("config", "outer_gap"))
    shale.run("config", "outer_gap", gap == 0 and 8 or 0)
end)
```

`shale.run` takes the same words as `shalec`, one argument per word. A function runs inside shale and blocks it until it returns,
so input and drawing wait. These limits keep a buggy function from freezing the session:

- **Time:** a call that uses more than 100 ms of CPU time ends with an error.
- **Errors:** an error ends only that call, and stops the repeat of a held key. Other functions keep working. The error is in the list of
  config errors (`config.errors` in the [event stream](stream.md)) until the next load.
- **Blocking:** anything that waits for a program or a pipe raises an error inside a function: `os.execute`, `io.popen`, `io.read`,
  and reading or writing anything other than a plain file. So does `os.exit`. Use `shale.spawn` to start a program.
- **Loading:** `bind`, `config` and the other [calls](configuration.md#the-calls), and the first `require` of a module, work only
  while the config loads.
- **Reading state:** `shale.get` returns the windows, monitors and workspaces. `shale.query` returns the rest as a table, such as the
  tree, the bars and the input devices: `shale.query("-T", "-m", "DP-1")` takes the words of `shalec query`.
- **Missing libraries:** `ffi`, `jit` and `debug.sethook` are not available, not even while the config loads, because they bypass
  the time limit.

Known limitation: the time limit counts Lua instructions, and a call to a string function counts as one. A pattern with more than
one `.-` or `.*` on a long string can block shale for seconds: `("a"):rep(1000):find(".-.-b")` takes 1.3 s. On 200 characters,
where shale cuts the strings of a hook, the same pattern takes 0.01 s, but one with three `.-` still takes 0.7 s. Keep patterns
simple.

All functions of one load share their variables, and a reload starts with fresh ones. Shale cannot tell whether a function changed,
so a reload always replaces it. The exception is a binding that a command set on the same keys, which stays. A `bind` with a
function is dropped while its keys or arguments have a mistake, until the file is fixed; a `bind` with a shell command keeps its
last value.

## Commands

```lua
-- shalec lua gap 12
command("gap", function(args)
    shale.run("config", "outer_gap", args[1])
    return "the gap is " .. args[1]
end)
```

`shalec lua NAME ARGS...` calls the function. A script, a button in the desktop shell and the [event stream](stream.md#commands) can
call it the same way. `args` is the list of words after the name, each a string. The string or number that the function returns is
the answer; a function that returns nothing gives an empty answer.

- **Names:** letters, digits, `_`, `-` and `.`, up to 63 bytes. A second `command` with the same name is a config error, and the
  first one stays. A reload removes the old names. An unknown name returns an error that lists the existing names.
- **Errors:** the caller receives the error, as from any other command, and shale continues. The error is not added to the list
  of config errors.
- **From Lua:** `shale.run("lua", NAME, ...)` calls a command of another plugin, within the 100 ms of the calling function, and up
  to 8 levels deep.
- **Output of a program:** to pass the output of a slow program to a command without blocking shale, start both through
  `shale.spawn`: `shale.spawn("shalec lua weather \"$(curl -s wttr.in?format=1)\"")`.

## Layouts

```lua
-- The windows stacked from top to bottom.
layout("rows", function(area, windows)
    local total, y, boxes = 0, 0, {}
    for _, window in ipairs(windows) do
        total = total + window.weight_y
    end
    for i, window in ipairs(windows) do
        local height = area.height * window.weight_y / total
        boxes[i] = {x = 0, y = y, width = area.width, height = height}
        y = y + height
    end
    return boxes
end)
config("layout.default", "rows")
```

A layout function places the tiled windows of a subspace. `area` is `{x = 0, y = 0, width, height}`: the subspace, measured from
its own top-left corner. `windows` is a list of `{id, weight_x, weight_y}` in the order of the split tree, which stays underneath
the layout. The function returns one `{x, y, width, height}` box for each window, in the same order. Shale rounds the edges, and
subtracts the gaps and borders from each box itself.

- **When it runs:** only when the set or order of windows changes, the subspace changes size, or a weight changes. Not on a frame,
  a focus change or a new title, so the result must depend on `area` and `windows` alone.
- **Weights:** each tile has two, `weight_x` and `weight_y`, which start at 1. They belong to the tile, not to the window. A resize
  with the mouse or a key multiplies the weight of each window at that edge by how much larger or smaller the window must become,
  and calls the function once. The edge lands where the function puts it: right under the pointer when the sizes are proportional
  to the weights, as in the example. From the 65th window on, the weights are always 1.
- **Errors:** an error, more than 100 ms, too few or too many boxes, an empty box, a box outside the area, or two boxes that
  overlap: the windows are then tiled as without a layout. The first error of a layout is in the list of config errors. A layout
  that is too slow three times in a row is turned off until the next load.
- **Small boxes:** a new window floats when its box would be smaller than `layout.min_window_*`. When the monitor becomes too small,
  the windows are tiled as without a layout. Neither is an error.
- **Keys and the mouse:** focus and moves by direction follow the boxes. A window that moves swaps tiles with the window that is
  there, and dragging it onto a window does the same. `node -B` and `-E` reset all weights to 1. A flip, a ratio, a spacer and a
  preselection belong to the tree and have no visible effect.
- **Inside a layout:** `shale.run`, `shale.get` and `shale.spawn` raise errors, because the windows are in the middle of a change.
- **Names:** as for [commands](#commands), and not a word that `shalec subspace -l` already accepts.

Three of the [plugins](#plugins) in `contrib/plugins` each add a layout: `even_columns`, `master_stack` and `centered_master`.

## Hooks

A hook is a Lua function that shale calls after a change in the session, such as a window opening.

```lua
-- Pause the music when the session locks, and make a video fullscreen from the start.
on("session", function(new, old)
    if new.locked and not old.locked then
        shale.spawn("playerctl pause")
    end
end)
on("window", function(new, old)
    if new and not old and new.app_id == "mpv" then
        shale.run("node", new.id, "-t", "fullscreen")
    end
end)
```

If the lock program dies, the session stays locked and nothing on the monitors accepts the password. This hook starts it again:

```lua
on("session", function(new, old)
    if new.lock_program == "gone" and old.lock_program ~= "gone" then
        shale.after(500, function() shale.spawn("swaylock") end) -- a pause, in case it dies immediately each time
    end
end)
```

`new` and `old` are the object after and before the change, with the fields of the [event stream](stream.md#objects). `old` is `nil`
for a new object, and `new` is `nil` for one that is gone, such as the Overview when it closes. A field that is `null` in the stream
is `nil`, and strings are cut after 200 bytes. All hooks of a kind receive the same tables, so do not modify them.

- **When:** after everything that belongs to the change is done. Several changes at once give one call per object.
- **No loops:** a change made by a hook triggers no hook, including itself. A change that an application makes in response does.
- **Startup and reload:** what exists when the config loads triggers no hook. A reload removes the old hooks.
- **Time:** the 100 ms cover all calls of one hook after a change; the remaining calls do not run. A hook that is too slow three
  times in a row is turned off until the next load, with an error that says so.
- **Exit:** `on("exit", function() ... end)` runs once when shale exits through `shalec wm -q`, SIGTERM or SIGINT, before it closes
  the windows. It has the same time and limits as any other hook, and its errors go only to the log. A program that it starts ends
  with shale, and a `shale.after` timer would run too late. A crash or SIGKILL calls nothing, and neither does a reload.
- `shale --no-hooks` starts a session that calls no hooks and no `shale.after` timers.

## Timers

```lua
-- Write the time to a file for a bar, every minute.
local function tick()
    local file = io.open("/tmp/clock", "w")
    file:write(os.date("%H:%M"))
    file:close()
    shale.after(60000, tick)
end
shale.after(10, tick)
```

`shale.after` calls a function once; a function that calls `shale.after` again repeats. It returns a function that cancels the
timer, and that does nothing once the timer has run.

- **Start:** timers also work while the config loads. Their time starts when the config is applied, and a rejected config starts
  none.
- **End:** a reload cancels all timers, so start a repeating one while the config loads. Time while the computer sleeps does not
  count.
- **Limits:** up to 64 timers can wait at once. The 100 ms and the error handling are as for any [function](#functions). After
  three timers in a row that are too slow, none runs until the next load.
- Changes made by a timer trigger hooks, as after a key press.

## Animations

```lua
animation("fast", {open = {duration_ms = 90, scale_from = 0.96}})
config("animation.profile", "fast")
```

`animation(name, definition)` defines how windows move, under one name. `definition` has a table for each kind of change: `open`,
`show`, `hide`, `close`, and `geometry` for a change of position or size. Each table can have `duration_ms`, `opacity_from`,
`opacity_to`, `scale_from`, `offset_dx`, `offset_dy`, `curve`, and `tracks = {"opacity", "scale", "offset"}`, which lists what
moves. A `curve` is `linear`, `ease-out` or `cubic-bezier(x1,y1,x2,y2)` with x1 and x2 from 0 to 1. An offset is from -10000 to
10000 px.

The built-in animations are `default` (fade and scale), `appear` (only a fast fade, for bars), `slide-right` (for notifications),
`slide-up` (for menus), `quick` (a small, fast scale, for the Overview) and `none`. A call with one of these names changes only the
values it sets, and a new name starts from `default`. An `animation()` call can come after the line that uses its name; a name that
nothing defines is an error. What `init.lua` no longer sets returns to its built-in value at the next load.

Blur, shadows and the other effects are [settings](settings.md#effects-and-animations) and [rules](windows.md#rules).

## Plugins

A Lua plugin is a folder `plugins/<name>` in the folder of `init.lua`. Its `init.lua` returns a function that receives the options:

```lua
-- plugins/terminal/init.lua
return function(options)
    bind(options.key or "super+Return", options.program or "foot")
end
```

```lua
-- init.lua
plugin("terminal", {program = "ghostty"})
```

- **Off by default:** only a `plugin` line loads a plugin. `enabled = false` in its options turns it off.
- **Order:** a plugin runs where its line is. A later line overrides it: a later `bind` or `config` of the same key wins. For `rule`
  the first match wins, so put your own rules above the `plugin` line.
- **What it can do:** everything that `init.lua` can, including [functions](#functions) and [hooks](#hooks). The option name
  `enabled` is reserved by shale; all other options belong to the plugin. Other files in its folder load with
  `require("plugins.<name>.<file>")`.
- **Errors:** a broken plugin affects only itself. After an error in its function, or 500 ms of CPU time, nothing that it set
  remains, and the config continues. When its file does not load on a reload, its last good text runs.

### Included plugins

Seven plugins come with shale, in `contrib/plugins`, and are installed in `/usr/share/shale/plugins` by the Arch package and in
`/usr/local/share/shale/plugins` from source. To use one, copy its folder into `~/.config/shale/plugins/` (create that folder
first) and add its `plugin` line. With Nix, one line does both:

```nix
programs.shale.plugins.smart_gaps.src = "${config.programs.shale.package}/share/shale/plugins/smart_gaps";
```

`options` next to `src` holds its options, and `enable = false` turns it off.

| Plugin | What it does |
| --- | --- |
| `smart_gaps` | Removes the gaps around a window that is alone on its subspace. It uses `on`. |
| `even_columns` | A [layout](#layouts) of the same name: the windows side by side, all of the same width. |
| `master_stack` | A layout of the same name: the first window on the left, and all others stacked beside it. Option `ratio` (0.5): the width of the first window as a share of the monitor. |
| `centered_master` | A layout of the same name: the first window in the middle, and the others alternately on its right and left. Option `ratio` (0.5): the width of the first window as a share of the monitor. |
| [`quiet`](#quiet) | A focus timer that dims other windows and holds new ones back. |
| [`swallow`](#swallow) | A program started from a terminal takes the terminal's place until it closes. |
| [`restore`](#restore) | Starts the applications of the last session again and puts their windows back. |

### quiet

A focus timer, built with `on`, `command` and `shale.after`. `shalec lua quiet 25` dims all windows without focus for 25 minutes.
During that time new windows open on the workspace `later`, and dialogs stay where they open. When the time ends, when you run
`shalec lua quiet` again, or after a reload, those windows come to the workspace you are looking at.

- It needs the line `workspace("later", {"any"})` next to your own `workspace()` lines.
- Options: `minutes` (25), `dim` (0.5), `workspace` (`"later"`, the name of that workspace), and `done`, the command that runs at
  the end (`notify-send`).
- Before you remove the `plugin` line, end a running quiet time: nothing else brings the windows back.

### swallow

When you start a program from a terminal, its window takes the terminal's place, and the terminal comes back there when the program
closes. This works in the tree layout, in columns, on a canvas and in a Lua layout. A floating, fullscreen or maximized terminal
passes its box or window state on to the program. A program started from a terminal in a [tab](windows.md#tabs) row takes the
terminal's place in the row. In columns or on a canvas, the view can move to show the program.

- It applies only to a program that the terminal waits for. With `&` or `setsid`, or when the program hands over to an instance that
  is already running (as a browser does), you get your prompt back and the terminal stays. It also stays in `tmux` and over `ssh`.
- A window that floats when it opens, such as a dialog, a splash screen or a window without room for a tile, does not take the
  terminal's place.
- With two programs, the terminal comes back after the last one closes. If you show the terminal yourself, it gets a tile again. If
  the program is on another workspace by then, the terminal comes back there. If the terminal closes first, the program keeps its
  place.
- A window that was minimized from a tile gets the size of that tile when you later make it float, not the size it had when it last
  floated.
- A reload keeps all of this, except that the terminal was fullscreen or maximized. Before you remove the `plugin` line, close the
  programs: nothing else brings the terminal back, except `node ID -f` or a click in a taskbar.
- Options: `terminals = {"app-id"}` replaces the built-in list of 13 terminals, and `skip = {"app-id"}` lists programs that need
  the terminal visible beside them, such as `wev`.
- It matches windows by their [`pid`](stream.md#objects). A program behind a sandbox proxy can report the proxy's pid, and then
  nothing happens.

### restore

After a login, the applications of the last session start again, and each window returns to its workspace with its window state
and, if it floats, its box. [Tabs](windows.md#tabs) return to their row in their order. Reopening what an application had open is
up to the application. The splits and ratios of the tiles do not come back: the applications start in the order their windows had
in the tree, and the first window to appear takes the first place.

| Option | Default | Meaning |
| --- | --- | --- |
| `programs` | empty | `{["app-id"] = "command"}`, for an application without an `APP-ID.desktop` file, or one that runs in a terminal |
| `skip` | empty | `{"app-id"}`, for applications that `autostart` or systemd starts: their windows get their places, and no second copy starts |
| `wait` | `3` | Seconds during which applications that start on their own take their places first |
| `give_up` | `60` | Seconds until it stops waiting for an application that does not appear |

- Each application starts once, and again only if a place is still free 5 s after its window appeared. A browser opens all of its
  windows itself. When its first window closes and another one appears, that window takes the place. So does a window that you open
  yourself in the first minute.
- It writes `$XDG_STATE_HOME/shale/restore` 2 s after each change: for each window the app ID, workspace, monitor, window state and
  box, but no title. Only you can read the file. Dialogs and the scratchpad are left out.
- If the last session crashed during its restore, or less than a minute after it, no application starts, so an application that
  crashes shale does not do so at every login. The log says so.
- A logout is not a crash. On exit the plugin writes nothing, because a logout can close the windows before it ends shale, so
  changes from the last 2 s are lost. A logout that closes the windows and then takes longer than 2 s still saves the shortened
  list.
- A reload starts nothing; during a restore, it continues placing windows. A shale that runs in a window of another session does
  nothing.
