# Lua: functions, hooks, layouts and plugins

More than settings: `init.lua` can answer to a key, to a change in the session or to a command, and place the windows
itself. The list of all calls is in [Configuration](configuration.md#the-calls).

## Functions

`bind`, `gesture`, `on` and `command` take a Lua function.

```lua
bind("super+Return", function()
    local gap = tonumber(shale.run("config", "outer_gap"))
    shale.run("config", "outer_gap", gap == 0 and 8 or 0)
end)
```

`shale.run` takes the words of `shalec`, one argument for each. The function runs inside shale, so shale stops for
everything else until it returns. These rules keep a mistake from costing the session:

- **Time:** a call that needs more than 100 ms of processor time ends with an error.
- **Errors:** an error ends only that call, and the repeat of a held key. The other functions go on. It is in the list of config errors
  (`config.errors` of the [event stream](stream.md)) until the next load.
- **Waiting:** what waits for a program or a pipe is an error in a call: `os.execute`, `io.popen`, `io.read`, and to read
  or write a file that is no plain file. `os.exit` too. `shale.spawn` starts a program.
- **Loading:** `bind`, `config` and the other [calls](configuration.md#the-calls), and a first `require` of a module, work only
  while the config loads.
- **Reading:** `shale.get` has the windows, monitors and workspaces. `shale.query` has the rest, such as the tree, the bars and
  the input devices, as a table: `shale.query("-T", "-m", "DP-1")` takes the words of `shalec query`.
- `ffi`, `jit` and `debug.sethook` are not there, also not in the load: they go around the time limit.

Known gap: the limit counts Lua steps, and one call of a string function is one step. A pattern with
more than one `.-` or `.*` on a long text can stop shale for seconds: `("a"):rep(1000):find(".-.-b")` takes 1.3 s, and
0.01 s on 200 characters, which is where shale cuts the texts of a hook. With three `.-` it takes 0.7 s there too, so
keep patterns simple.

All functions of one load share their variables, and a reload starts with new ones. A reload can not see whether a
function changed, so it always takes the new one, but a bind that a command put on the same keys stays. A `bind` with a
function that has a mistake in its keys or arguments is dropped until the file is right; one with a command keeps its
last value.

## Commands

```lua
-- shalec lua gap 12
command("gap", function(args)
    shale.run("config", "outer_gap", args[1])
    return "the gap is " .. args[1]
end)
```

`shalec lua NAME ARGS...` calls the function, also from a script, a button of the shell and the
[event stream](stream.md#commands). `args` is the list of the words after the name, each a text. The text or number that the
function returns is the answer, and nothing is an empty one.

- **Names:** letters, digits, `_`, `-` and `.`, up to 63 bytes. A second `command` with the same name is a config error, and the
  first stays. A reload takes the old names away. An unknown name gets an error with the names that there are.
- **Errors:** the caller gets the error, as from each other command, and shale goes on. It is not in the list of config errors.
- **From Lua:** `shale.run("lua", NAME, ...)` calls a command of another plugin, inside the 100 ms of the function that
  asks, and up to 8 deep.
- **The result of a program:** `shale.spawn("shalec lua weather \"$(curl -s wttr.in?format=1)\"")` does not stop shale while
  it waits.

## Layouts

```lua
-- The windows one above the other.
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

A layout gives the tiled windows of a subspace their boxes. `area` is `{x = 0, y = 0, width, height}`: the subspace, counted from
its own corner. `windows` is a list of `{id, weight_x, weight_y}` in the order of the split tree, which stays below the layout. The
function returns one `{x, y, width, height}` for each window, in the same order. shale rounds the edges, and takes the gaps and the
borders off each box itself.

- **When:** only for a new set or order of windows, another size of the subspace, or another share. Not for a frame, a focus or
  a title. So the answer must depend on `area` and `windows` alone.
- **Shares:** each place has two, 1 at the start. They stay with the place, not with the window. A resize with the mouse or a key
  multiplies the share of each window at that edge by how much larger or smaller the window has to be, and asks the function once. The
  edge lands where the function puts it: right below the pointer when the sizes are proportional to the shares, as in the example. From the 65th
  window on, a share is always 1.
- **Errors:** an error, more than 100 ms, too few or too many boxes, one that is empty or not inside the area, or two that
  overlap: then the windows are tiled as without a layout. The first error of a layout is in the list of config errors. A layout
  that is too slow three times in a row is off until the next load.
- **Small boxes:** a window that opens floats when a box would be smaller than `layout.min_window_*`. When the monitor gets too
  small, the windows are tiled as without a layout. Neither is an error.
- **Keys and the mouse:** the focus and a move by direction go by the boxes. A window that moves changes places with the one that is
  there, and a drag onto a window does the same. `node -B` and `-E` set all shares back to 1. A flip, a ratio, a spacer and a
  preselection belong to the tree and do not show.
- **Inside:** `shale.run`, `shale.get` and `shale.spawn` are errors, because the windows are in the middle of a change.
- **Names:** as for [commands](#commands), and no word that `shalec subspace -l` has already.

Three are in `contrib/plugins`: [`even_columns`, `master_stack` and `centered_master`](#plugins).

## Hooks

```lua
-- The music stops when the session locks, and a video is fullscreen from the start.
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

A lock program that dies leaves the session locked, and nothing on the monitors takes the password. This starts it again:

```lua
on("session", function(new, old)
    if new.lock_program == "gone" and old.lock_program ~= "gone" then
        shale.after(500, function() shale.spawn("swaylock") end) -- a pause, if it dies at once each time
    end
end)
```

`new` and `old` are the object after and before the change, with the fields of the [event stream](stream.md#objects).
`old` is `nil` for a new object and `new` is `nil` for one that is gone, such as the Overview when it closes. A
field that is `null` in the stream is `nil`, and a text ends after 200 bytes. All hooks of a kind get the same tables, so do not change them.

- **When:** after everything that belongs to the change is done. Several changes at once are one call for each object.
- **No loops:** what a hook changes calls no hook, not that one and no other. What an app does because of it does.
- **Start and reload:** what is there when the config loads calls no hook. A reload takes the old hooks away.
- **Time:** the 100 ms are for all calls of one hook after a change; the calls that are left do not run. A hook that is
  too slow three times in a row is off until the next load, with an error that says so.
- **The end:** `on("exit", function() ... end)` runs once when shale ends by `shalec wm -q`, SIGTERM or SIGINT, before it closes the
  windows. It has the time and the limits of each other hook, and its errors are only in the log. A program that it starts ends with
  shale, and `shale.after` comes too late. A crash or a SIGKILL calls nothing, and neither does a reload.
- `shale --no-hooks` starts a session that calls none of them, and none of `shale.after`.

## Later

```lua
-- The time in a file for a bar, each minute.
local function tick()
    local file = io.open("/tmp/clock", "w")
    file:write(os.date("%H:%M"))
    file:close()
    shale.after(60000, tick)
end
shale.after(10, tick)
```

`shale.after` calls a function once. One that calls `shale.after` again repeats. It returns a function that stops it, which
does nothing when it is too late.

- **Start:** in the load too. The time of those starts when the config is applied, and a config that is refused starts none.
- **End:** a reload ends all of them, so start a repeating one in the load. The time of a sleep does not count.
- **Limits:** 64 can wait at once. The 100 ms and the errors are as for each [function](#functions). After three in a row that
  are too slow, none runs until the next load.
- What it changes calls hooks, as after a key.

## Animations

```lua
animation("fast", {open = {duration_ms = 90, scale_from = 0.96}})
config("animation.profile", "fast")
```

`animation(name, definition)` says how windows move under one name. `definition` has a table for each kind: `open`, `show`,
`hide`, `close` and `geometry`, a change of the place or size. Each can have `duration_ms`, `opacity_from`, `opacity_to`,
`scale_from`, `offset_dx`, `offset_dy`, `curve` and `tracks = {"opacity", "scale", "offset"}`, which is what moves. A `curve` is `linear`, `ease-out` or
`cubic-bezier(x1,y1,x2,y2)` with x1 and x2 from 0 to 1. An offset is from -10000 to 10000 px.

Built in are `default` (fade and scale), `appear` (only a fast fade, for bars), `slide-right` (notifications), `slide-up`
(menus), `quick` (a small, fast scale, for the Overview) and `none`. A call with one of these names changes only what it
sets, and a new name starts from `default`. An `animation()` can stand below the line that names it, and a name that nothing
has is an error. What `init.lua` no longer sets goes back to the built-in value at the next load.

Blur, shadows and the other effects are [settings](settings.md#effects-and-animations) and [rules](windows.md#rules).

## Plugins

A plugin is a folder `plugins/<name>` beside `init.lua`. Its `init.lua` returns a function that takes the options:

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

- **Off by default:** only a `plugin` line loads one. `enabled = false` in its options turns it off.
- **Order:** a plugin runs where its line stands. A line below it overrules it: a later `bind` or `config` of the same
  key wins. For `rule` the first match wins, so put your own rules above.
- **What it can do:** all that `init.lua` can, with [functions](#functions) and [hooks](#hooks). `shale` keeps `enabled`
  for itself, the other options are the plugin's. More files of the folder load with `require("plugins.<name>.<file>")`.
- **Errors:** a broken plugin costs only itself. After an error in its function, or 500 ms of processor time, nothing of
  it is left, and the config goes on. When its file does not load in a reload, the last good text runs.

Seven come with shale, in `contrib/plugins` and installed in `/usr/local/share/shale/plugins`. To use one, copy its folder into
`~/.config/shale/plugins/` (make that folder first) and write its `plugin` line. With Nix one line does both:

```nix
programs.shale.plugins.smart_gaps.src = "${config.programs.shale.package}/share/shale/plugins/smart_gaps";
```

`options` beside `src` has its options, and `enable = false` turns it off.

- `smart_gaps`: no gap around a window that is alone on its subspace. It uses `on`.
- `even_columns`, `master_stack` and `centered_master`: a [layout](#layouts) each, with the name of the plugin. `even_columns` has the
  windows side by side, all of the same width. `master_stack` has the first one at the left and all others one above the other beside it. `centered_master` has
  the first one in the middle and the others in turn at its right and its left. The last two take `ratio` (0.5), the
  width of the first window as a part of the monitor.
- `quiet`: a quiet time, with `on`, `command` and `shale.after`. `shalec lua quiet 25` dims the windows without the focus for
  25 minutes. A new window waits on the workspace `later`, and a dialog stays. At the end, with a second `shalec lua quiet` or after
  a reload, the windows come to the workspace that you look at. It needs the line `workspace("later", {"any"})` beside yours. Options: `minutes` (25), `dim` (0.5), `workspace` (`"later"`, the name of that workspace) and
  `done`, the command at the end (`notify-send`). When you take the `plugin` line away in the middle, end it first: nothing else
  brings the windows back.
- `swallow`: a program that you start from a terminal takes the place of the terminal, and the terminal comes back there when the
  program closes. This works in the tree, in columns, on the canvas and in a layout of the config, and a floating, fullscreen or
  maximized terminal gives its box or its state on. The program of a terminal in a row of [tabs](windows.md#tabs) takes its place in the row. The columns and the canvas can show another part of themselves for it.
  - Only a program that the terminal waits for. With `&`, `setsid`, or when it hands over to a copy that runs already (as a
    browser does), you have your prompt back, and the terminal stays. In `tmux` and over `ssh` it stays too.
  - A window that floats when it opens, such as a dialog, a splash screen, or one without room for its tile, takes no place.
  - With two programs the terminal comes back after the last one. When you show the terminal yourself, it gets a tile again. When the program
    is on another workspace by then, the terminal comes back there. One that closes first leaves the program in its place.
  - A tile that was minimized has the size of its tile when you let it float later, not the size that it floated with before.
  - A reload keeps all this, but not that the terminal was fullscreen or maximized. When you take the `plugin` line away, close the programs first:
    nothing else brings the terminal back, except `node ID -f` or a click in a taskbar.
  - Options: `terminals = {"app-id"}` in place of the built-in list of 13, and `skip = {"app-id"}` for programs that need the terminal
    beside them, such as `wev`.
  - It goes by the [`pid`](stream.md#objects) of the windows. A program behind the proxy of a sandbox can have that of the proxy, and then nothing
    happens.
- `restore`: after a login the programs of the last session start again, and each window goes back to its workspace, with its state
  and, when it floats, its box. [Tabs](windows.md#tabs) come back in their row and order. What a program had open is its own job. The splits and the ratios of the tiles do not come
  back: the programs start in the order that the windows had in the tree, and the faster one is there first.
  - Options: `programs = {["app-id"] = "command"}` for a program without a file `APP-ID.desktop`, or one that runs in a
    terminal; `skip = {"app-id"}` for what `autostart` or systemd starts: it gets its place and no second copy; `wait` (3), the
    seconds in which what comes by itself takes its place first; `give_up` (60), the seconds until it no longer waits
    for a program that does not come.
  - A program starts once, and again only when 5 s after its window a place is still free. A browser opens all of its windows itself.
    When its first window closes and another one comes, that one gets the place. So does a window that you open yourself in the first minute.
  - It writes 2 s after a change to `$XDG_STATE_HOME/shale/restore`, for each window the app id, the workspace, the monitor, the state
    and the box, no title. Only you can read it. Dialogs and the scratchpad are left out.
  - When the last session crashed during its restore or less than a minute after it, no program starts, so that one that brings
    shale down does not do it at each login. The log says so. A logout is no crash. It saves nothing, so a change of the last 2 s is
    lost. One that closes the windows itself and then takes over 2 s saves the shorter list.
  - A reload starts nothing: during a restore it goes on with the places. A shale in a window of another session does nothing.
