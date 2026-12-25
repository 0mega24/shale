# Configuration

The config is one Lua file. Shale reads the first of these: `$XDG_CONFIG_HOME/shale/init.lua` (or
`~/.config/shale/init.lua`), `/etc/xdg/shale/init.lua`, and the [first config](first-steps.md), which is in the program itself.

| You look for | Page |
|---|---|
| A bar, a launcher, a lock | [First steps](first-steps.md) |
| The first keys, and a short example for each feature | [Keys](keys.md) |
| Every key of `config()` with its default | [Settings](settings.md), or as a file: [reference-config.lua](../contrib/reference-config.lua) |
| `monitor()`, `workspace()`, mirrors, zoom, HDR | [Monitors and workspaces](monitors.md) |
| `rule()`, borders, private windows, the layouts columns and canvas | [Windows](windows.md) |
| Functions, hooks, layouts, plugins | [Lua](lua.md) |

This page has what holds for the whole file: how it loads, what a reload does, and the list of the calls.

A setting can be for everything or for a part. The first one that exists counts:

```text
workspace -> monitor -> global
identity of an input device -> its name -> its type -> global
```

`config()` sets the global value and `config_for()` one for a monitor or a workspace, also for a monitor that is
unplugged, by its identity. `shalec config` changes a running session, and the change ends with it.
Which keys a monitor or a workspace can have is in the column "Also for" of the [settings](settings.md); any other one is an error.

## Load and reload

The file is normal Lua with its standard libraries. `require("name")` loads `name.lua` or `name/init.lua` beside it. A
load that takes longer than 2 s ends with an error.

The signal `SIGUSR1` reloads the file in your own config folder: the first config has it on Super+Shift+R, and
`pkill -USR1 -x shale` does it from a terminal. A reload compares the file with what the last load applied, and applies
only what changed: a save without a change does nothing. A config key that `init.lua` no longer sets
returns to its built-in default. What was set over IPC stays, also for a key that the file sets, until its
line in the file changes. A new start of shale drops it. A reload runs the `autostart()` commands that the last
load did not have; a command whose text changed counts as new. A command that leaves the file runs on. [Below](#what-a-reload-changes-at-once) is what a reload does to the live session.

An error costs only the item it is in. This is the same at startup and on a reload:

| Error | Result |
| --- | --- |
| Unknown key or field, bad value, bad `bind`, `rule`, `workspace` or `autostart` entry | That item is skipped, all others apply. In a table (`config{}`, `monitor`, `animation`, `rule` or `bind` options) only the bad field is skipped. |
| `keyboard.*` keymap settings that do not compile | The five keymap keys are skipped together. |
| `require()` of a module that does not load, or that raises an error while it loads | What the module set before the error is dropped. Reload: the last good text of the module runs in its place, so its live settings stay. Startup, or a module that never loaded: `require` returns a stand-in (see below). |
| An error in a function of a module that `init.lua` calls, such as `require("rules").setup()` | Startup: what the function set before the error stays, the call returns the stand-in, and `init.lua` goes on with its next line. Reload: the same as an error in `init.lua` itself. |
| Bad `idle` entry, or a failed module when no other file calls `idle` | The live idle list stays whole. At startup the good entries apply. |
| Settings of a monitor that the kernel or the driver refuses | No monitor changes; names, workspaces and all other settings apply. |
| Syntax error or runtime error in `init.lua` itself | Reload: the live config stays whole. Startup: what was set before the error applies. |
| More than 2 s of evaluation, or no memory left | Nothing from the file applies: the live config stays, or startup uses the first config. |

An item that a reload skips keeps its live Lua value, if it has one and the file does not set it
in another place. Otherwise it gets the default. A startup or reload that ends without a single `bind`
adds the binds of the first config, and none of its settings, so the session is usable. Keys that are bound over IPC stay as they are, and
a built-in key that starts an IPC chain (`super+j` with `super+j;x`) is not added. One bind is there with each config:
`super+Tab` opens the Overview, until the file binds that key itself.

The stand-in is empty for `pairs`, `ipairs` and `#`, and each field, call, concatenation or arithmetic
on it gives the stand-in again. `config`, `bind`, `idle` and the other calls below refuse it: they
report the error and skip the item. If the last good text of a module fails too, because another
module changed, the reload keeps the live config whole.

Limits:

- At startup the caught calls are those of a function that is a direct field of the module table, or
  the module itself (`require("rules")()`). Calls such as `require("rules").ui.setup()`, and functions
  behind `__index`, are not: an error in them ends `init.lua`.
- A `pcall` in `init.lua` around a function that calls `require("name").setup()` does not see the error
  at startup. `pcall(require("name").setup)` does, and so does every `pcall` inside a module.
- At startup a module function that runs as a coroutine (`coroutine.wrap(m.fn)`) cannot yield, and an
  error in it does not reach `resume`.
- A stand-in is true in a condition. Comparing it (`m.n > 3`) or using it as a loop limit
  (`for i = 1, m.n`) is an error in the file that does it.
- `tostring` and `string.format` turn a stand-in into text such as `table: 0x7f...`, `table.concat` into
  an empty string, and `table.insert` puts the value into it. No error is reported for these.
- Globals that a module changed before it raised stay changed.

Each error names the file and line, except for the settings of a monitor that the driver refuses: that error names
only the reason. The log has them all. `config` in the session of the [event stream](stream.md#objects) has the
first 32 and the count of all until the next load.

A call through `pcall(config, key, value)` or `pcall(require, name)` returns the error to the
config and reports nothing. Use it for a key or a module that is not on every machine. The errors of
broken files are reported, once each, also when a `pcall` takes them:

- `pcall(require, name)` of a module that is found but does not load, or raises an error. The `pcall` gets
  the error, so the fallback of the config runs. A module that is not found and a loop of modules are not
  reported. But if a module of the live config hits a loop in a reload and does not load later in it, the
  loop is reported and the reload changes nothing. A module that uses the stand-in of another failed module, and then fails, is not reported either:
  the report of the other one names the cause.
- `pcall(require, name)` in a reload, for a module of the live config that now fails or is gone: its
  last good text runs, as with a plain `require`, and the `pcall` succeeds.
- `dofile(path)` of a file in the folder of `init.lua`, or below it, that exists and raises an error. The
  `pcall` gets the error.

## What a reload changes at once

"At once" means that open windows and running clients show the new value after the reload. "Next use" means
that a reload stores the value and the next action of that kind reads it. A key that `init.lua` no longer sets
goes to its default in the same way. A line that is the same as before does nothing.

| Setting | Effect of a reload |
| --- | --- |
| `border_width`, `outer_gap*`, `underscan.*`, `*_border_color`, `border.*`, `preselect.*`, `borderless_monocle`, `gapless_monocle` | At once |
| `opacity.*`, `corner.radius`, `shadow.*`, `blur.*`, `dim_unfocused.*` | At once |
| `config_for()` | At once, as the key itself |
| `cursor.*` | At once for the shale cursor and the X11 root. Running clients keep their own cursor |
| `keyboard.*` | At once, also for the clients. `keyboard.numlock` only for a keyboard that appears later |
| `input.*`, `input()` | At once for each device (not tested on hardware) |
| `monitor.primary` | At once |
| `mirror.<MONITOR>` | At once; a dropped line ends the mirror |
| `monitor()` fields | At once. A dropped field or call goes back to what a new monitor has: its preferred mode, scale 1, no rotation, a place next to the others, its connector as the name, on. A value that a command set since then stays, and so does the size of a monitor without a list of modes. A monitor that is asleep stays asleep and gets a new mode when it wakes |
| `rule()` `*_border_color`, `opacity`, `corner`, `blur*`, `dim_unfocused`, `animation*` | At once, also over IPC |
| `rule()` `private` | At once, also over IPC, for a recording that runs too |
| `rule()` `border` | At once, also over IPC; a tiled window keeps its place and its content gets the room of the border |
| `rule()` state, workspace, flags and the other options | Next window |
| `workspace()` | At once ([its rules](monitors.md#workspaces-and-monitors)) |
| `idle()` | At once. The idle time starts again, and a dimmed monitor or one that is asleep lights up |
| `gestures.follow_fingers` | Next swipe |
| `bind()`, `gesture()`, `bindings.*` | Next key press or gesture. A changed or dropped bind ends the chain, the key table or the held repeat that uses it |
| `overview.*` | At once, also in an open Overview. One that opened in the style `switcher` keeps it until it closes |
| `overview.card_fps` | At once |
| `split_ratio`, `floating.*_ratio`, `layout.min_window_*` | Next window or split; open windows keep their size |
| `layout.default` | At once, where the value changes. A subspace whose layout a command set keeps it until then |
| `columns.width` | At once for each column whose width nobody set |
| `columns.widths` | Next `node -r next` or `prev` |
| `canvas.width`, `canvas.height` | Next window; open windows keep their size |
| `tabs.new_window` | Next window |
| `tabs.*`, the others | At once. Without `tabs.enabled` each tab gets a cell of its own, and they stay apart when it is on again |
| `scratchpad.*_ratio` | Next time a scratchpad is shown |
| `scratchpad.*` | Next spawn; a running scratchpad stays |
| `focus_follows_pointer`, `pointer_*`, `floating.snap`, `navigation.cross_monitor`, `move_step` | Next motion, press, drag or focus change |
| `animation.*`, `animation()` | Next animation; one that runs goes on with its old values |
| `idle.dim_color`, `idle.fade_ms`, `idle.power_fade_ms` | Next dim or sleep (the last one from the code) |
| `zoom.max` | At once: a monitor with a higher level goes down to it |
| `zoom.duration_ms`, `zoom.curve` | Next new level; a move that runs goes on with its old values |
| `zoom.follow`, `zoom.smoothing`, `tilt` | At once |
| `hdr` | At once for the monitor; programs see the first one only after the next start of shale |
| `sdr_brightness` | At once |
| `render.allow_tearing`, `session.vt_switching` | Next frame or key press (from the code; not tested on hardware) |
| `xwayland.enabled` | At once for new programs; X11 programs that run stay |
| `autostart()` | A new or changed command runs at once; the others do not run again |

What stays through a reload: windows with their tree, state, focus and stacking order, the focus history, marks
and preselections, scratchpads, an open overview, a window drag, a started key chain, an open
key table, a held repeat, the elapsed idle time, and all that was set over IPC: configs, rules, binds,
and the scale, name and other settings of a monitor.

What a reload loses:

- the IPC value of a line that changed in the file; it does not come back when the line is dropped;
- that a command removed a rule of the file, when another `rule()` changed.

If a reload sets the animation durations to 0 while a window opens or moves, the window can stay drawn at its old
place until it moves again.

## Check a config without a session

```sh
shale --check-config                 # the init.lua that a session would load
shale --check-config ~/dots/shale    # a directory with an init.lua, or a file
```

This runs the real loader on the file and its `require()` modules, prints each error on its own line
on stderr, and exits with 1 if there is one, else 0. A file that does not exist is an error; there is
no fallback to the first config. It needs no monitor, GPU, socket or `XDG_RUNTIME_DIR`, so it
runs in a Nix build. libxkbcommon can add its own lines about a keyboard layout.

`autostart`, `idle` and `bind` commands never run. `os.execute` does nothing and returns 0, and
`io.popen` returns an empty stream. `os.exit` is an error, as in a session, which it would end. All other Lua code runs as usual, also code that writes files.

It cannot find an error that needs a real monitor: a mode that the monitor refuses, or a `config_for`
name that is no monitor or workspace, or a key only for monitors with the name of a workspace. A monitor in `workspace()` that no `monitor()` names is only a warning, because it can be
the connector of a monitor that is not there. `shale.monitors()` returns an empty list.

## The calls

| API | Accepted form | Effect |
| --- | --- | --- |
| `bind` | `bind(combo, shell_command or function[, {label="...", while_locked=true, repeat_delay_ms=N, repeat_interval_ms=N, repeats=false}])` | Binds a key, a mouse button, a scroll, the lid or tablet mode ([names](ipc.md)) to a shell command or a [Lua function](lua.md#functions). [`;`, `:`, `@` and `~`](ipc.md#wm--shale-itself) make chains, tables, a bind on the release and a key that the window gets too. [`while_locked=true`](ipc.md#a-bind-that-works-under-the-lock) lets it run while the session is locked. A repeat option that is left out is that of `bindings.repeat_*`; `repeats=false` or `repeat_delay_ms=0` turns the repeat of this bind off. An option that is negative, no whole number or unknown is skipped, and the key still works. |
| `gesture` | `gesture(name, shell_command or function[, {label="..."}])` | Runs once for a [touchpad gesture](ipc.md): `swipe:3:left` (or `right`, `up`, `down`; 3 to 5 fingers) or `pinch:2:in` (or `out`; 2 to 5 fingers). |
| `on` | `on(kind, function(new, old) ... end)` | Calls the function after each change of a `monitor`, `workspace`, `subspace`, `window`, `card` or `thumbnail`, the `focus`, the `stack`, the `session`, a `device`, the `overview` or `pick_place`: [hooks](lua.md#hooks). `on("exit", function() ... end)` calls it once, when shale ends. |
| `command` | `command(name, function(args) ... end)` | Names a function for `shalec lua NAME ARGS...`: [commands](lua.md#commands). |
| `layout` | `layout(name, function(area, windows) ... return boxes end)` | Names a function that gives the tiled windows their boxes: [layouts](lua.md#layouts). |
| `plugin` | `plugin(name[, {option=value, ...}])` | Runs the folder `plugins/<name>` with the options: [plugins](lua.md#plugins). |
| `rule` | `rule(pattern, {key=value, ...})` | Adds a [rule](windows.md#rules) for windows, bars and menus. |
| `config` | `config(key, value)` or `config({key=value, ...})` | Sets [settings](settings.md) for all of shale. A value is a text, a number or a boolean. |
| `config_for` | `config_for(scope, key, value)` | Sets a value for a monitor, a workspace or an EDID identity. Names are those after the `monitor` calls of the same load: the old name of a renamed monitor is an error. |
| `input` | `input(device, {option=value, ...})` | Sets `input.*` settings, without the `input.` in the name, for one [input device](settings.md#keyboard-and-input-devices): its identity, its name, or `type:` and its type. A keyboard can have its own `layout`, `variant`, `options`, `model` and `rules` too. |
| `animation` | `animation(name, definition)` | Makes or changes an [animation](lua.md#animations). |
| `monitor` | `monitor(identity, options)` | The [settings of a monitor](monitors.md#the-settings-of-a-monitor), by its identity. |
| `workspace` | `workspace(name, {monitor, ...}, ...)` | Declares a workspace and the monitors for each of its subspaces: [workspaces](monitors.md#workspaces-and-monitors). |
| `each` | `each("external"[, monitor, ...])` | In place of a list of monitors in `workspace()`: one subspace for each external monitor that no line names. |
| `autostart` | `autostart(command)` or `autostart({command, ...})` | Shell commands that run once after startup. A reload runs those that are new in the file. |
| `idle` | `idle({{timeout_ms=N, action=STRING[, power="battery"]}, ...})` | What happens after a time without input, in place of the last list. `dim` dims the monitors, `off` lets them sleep until the next input, and any other text is a shell command. A stage with `power="battery"` or `power="plugged_in"` counts only on that power. When the power changes while nobody is there, the time of the stages that are left starts again. |
| `shale.monitors` | `shale.monitors()` | The identities of the monitors that are plugged in, as a list. |
| `shale.run` | `shale.run(word, ...)` | Runs a command of `shalec` inside shale and returns its answer as text. A refused command is a Lua error. A number that names a window is its `id`, as in the [event stream](stream.md#commands). Only in a [function](lua.md#functions). |
| `shale.get` | `shale.get(kind)` | Returns the objects of a kind as a table by `id`, or the one of `focus`, `stack`, `session`, `overview` and `pick_place`. The last two are `nil` while there is none. They are as at the end of the last change, so without what the running function did. Only in a function. |
| `shale.query` | `shale.query(word, ...)` | Runs [`shalec query`](ipc.md#query--what-the-event-stream-does-not-have) inside shale and returns its answer as a table, such as `shale.query("-T")` for the tree. Only in a function. |
| `shale.after` | `shale.after(ms, function() ... end)` | Calls the function once, after 10 ms to a day, and returns a function that stops it: [later](lua.md#later). |
| `shale.spawn` | `shale.spawn(shell_command)` | Starts a program and does not wait for it. Only in a function. |

Length limits, in bytes. A longer value, or more entries than the limit, is a
config error that names the line and skips the item; no value is cut. The
`config` key and value limits also apply to IPC `config` writes.

| Value | Limit |
| --- | --- |
| `bind` combo, `bind` command, `rule` pattern, `config` value, `idle` action | 255 |
| `rule` options, joined as `key=value key=value ...` | 511 |
| `autostart` command | 511 |
| `config` key, `config_for` scope | 127 |
| `input` device and option, together | 238 |
| `monitor` identity, a monitor in `workspace` | 255 |
| animation `curve` | 127 |
| `monitor` `name` and `mode` | 63 |
| `animation` and `workspace` names | 63 |
| `workspace` | 16 lists, 4 monitors in each |
| `idle` stages | 16 entries |

## Example

A config that uses most of the calls. `common` is a file of your own, `common.lua` beside it, here with `return {terminal = "foot"}`:

```lua
local common = require("common")

config({
    border_width = 2,
    outer_gap = 8,
    ["blur.enabled"] = true,
    ["animation.profile"] = "fast",
})
config_for("desk", "outer_gap", 12)

animation("fast", {
    open = {duration_ms = 140, tracks = {"opacity", "scale"},
            opacity_from = 0, opacity_to = 1, scale_from = 0.96,
            curve = "ease-out"},
    close = {duration_ms = 100, tracks = {"opacity"}},
})

monitor("DEL:U2720Q:ABC123", {
    position = {0, 0}, mode = "2560x1440@144", scale = 1,
    transform = "normal", enabled = true,
    name = "desk",
})
workspace("1", {"desk"}, each("external", "desk"))
workspace("2", {"desk", "any"})

rule("firefox:*:*", {workspace = "2", go_to_window = true})
bind("super+Return", common.terminal)
autostart({"waybar", "swaybg -i ~/wallpaper.png"})
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 600000, action = "swaylock -f"},
    {timeout_ms = 900000, action = "off"},
})
```
