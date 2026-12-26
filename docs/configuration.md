# Configuration

This page covers how shale finds, loads and reloads its config file, what happens when the file has an error, and every function the
file can call. The individual settings are on [Settings](settings.md).

The config is one Lua file. Shale loads the first of these that exists: `$XDG_CONFIG_HOME/shale/init.lua` (or
`~/.config/shale/init.lua`), `/etc/xdg/shale/init.lua`, and the [default config](first-steps.md), which is built into shale.

| To find | See |
|---|---|
| A bar, a launcher, a screen lock | [First steps](first-steps.md) |
| The default key bindings, and a short example for each feature | [Keys](keys.md) |
| Every setting of `config()` with its default | [Settings](settings.md), or as a file: [reference-config.lua](../contrib/reference-config.lua) |
| `monitor()`, `workspace()`, mirrors, zoom, HDR | [Monitors and workspaces](monitors.md) |
| `rule()`, borders, private windows, the columns and canvas layouts | [Windows](windows.md) |
| Lua functions, hooks, layouts, Lua plugins | [Lua](lua.md) |

A setting can apply globally or to one monitor, workspace or input device. The most specific value that exists wins:

```text
workspace -> monitor -> global
identity of an input device -> its name -> its type -> global
```

`config()` sets the global value. `config_for()` sets a value for one monitor or workspace; you can address a monitor by its identity
even while it is unplugged. `shalec config` changes the running session without touching the file. The **Also for** column on
[Settings](settings.md) lists which settings a monitor or a workspace can have; setting any other one for them is an error.

## Load and reload

The file is ordinary Lua with its standard libraries. `require("name")` loads `name.lua` or `name/init.lua` from the folder of
`init.lua`. A load that takes longer than 2 s ends with an error.

The signal `SIGUSR1` reloads `init.lua` from your config folder. The default config binds it to Super+Shift+R, and
`pkill -USR1 -x shale` sends it from a terminal. A reload compares the file with what the last load applied:

- It applies only the settings that changed, so saving the file without a change leaves them as they are. Lua functions and
  hooks are always replaced ([Lua](lua.md#functions)).
- A setting that `init.lua` no longer sets returns to its built-in default.
- A value set over IPC survives a reload, even for a setting that the file also sets, until that line of the file changes.
  Restarting shale discards IPC values.
- It runs the `autostart()` commands that the last load did not have. A command whose text changed counts as new. A command removed
  from the file keeps running.

[What a reload changes](#what-a-reload-changes) lists when each new value reaches the running session.

### Key bindings when the file has none

A startup or reload that ends without a single `bind` adds the key bindings of the default config, but none of its settings, so the
session stays usable. Keys bound over IPC stay as they are, and a default key that starts a chain bound over IPC (`super+j` with
`super+j;x`) is not added. One binding comes with every config: `super+Tab` opens the Overview, until the file binds that key itself.

## What a reload changes

"Immediately" means that open windows and running applications show the new value after the reload. "On the next ..." means that
the reload stores the value and the next action of that kind uses it. A setting that `init.lua` no longer sets returns to its
default in the same way. A line that did not change does nothing.

| Setting | When the new value applies |
| --- | --- |
| `border_width`, `outer_gap*`, `underscan.*`, `*_border_color`, `border.*`, `preselect.*`, `borderless_monocle`, `gapless_monocle` | Immediately |
| `opacity.*`, `corner.radius`, `shadow.*`, `blur.*`, `dim_unfocused.*` | Immediately |
| `config_for()` | Immediately, as for the setting itself |
| `cursor.*` | Immediately for the shale cursor and the X11 root window. Running applications keep their own cursor |
| `keyboard.*` | Immediately, for applications too. `keyboard.numlock` applies only to a keyboard connected later |
| `input.*`, `input()` | Immediately for each device (not tested on hardware) |
| `monitor.primary` | Immediately |
| `mirror.<MONITOR>` | Immediately; removing the line ends the mirror |
| `monitor()` fields | Immediately. A removed field or call reverts to what a newly connected monitor gets: its preferred mode, scale 1, no rotation, a position next to the others, its connector as its name, and enabled. A value that a command set since then stays, and so does the size of a monitor without a list of modes. A monitor that is asleep stays asleep and gets its new mode when it wakes |
| `rule()` `*_border_color`, `opacity`, `corner`, `blur*`, `dim_unfocused`, `animation*` | Immediately, also for rules set over IPC |
| `rule()` `private` | Immediately, also for rules set over IPC, and for a recording that is running |
| `rule()` `border` | Immediately, also for rules set over IPC. A tiled window keeps its tile, and its content grows or shrinks by the border |
| `rule()` window state, workspace, flags and the other options | On the next window |
| `workspace()` | Immediately (see [how a reload matches subspaces](monitors.md#workspaces-and-monitors)) |
| `idle()` | Immediately. The idle time starts again, and a dimmed or sleeping monitor lights up |
| `gestures.follow_fingers` | On the next swipe |
| `bind()`, `gesture()`, `bindings.*` | On the next key press or gesture. A changed or removed binding ends a chain, key table or held repeat that uses it |
| `overview.*` | Immediately, also in an open Overview. An Overview opened in the `switcher` style keeps that style until it closes |
| `overview.card_fps` | Immediately |
| `split_ratio`, `floating.*_ratio`, `layout.min_window_*` | On the next window or split; open windows keep their size |
| `layout.default` | Immediately, on each subspace where the value changes. A subspace whose layout a command set keeps that layout until the value changes |
| `columns.width` | Immediately, for each column whose width you have not set |
| `columns.widths` | On the next `node -r next` or `prev` |
| `canvas.width`, `canvas.height` | On the next window; open windows keep their size |
| `tabs.new_window` | On the next window |
| `tabs.*`, all others | Immediately. Turning `tabs.enabled` off gives each tab a tile of its own, and they stay separate when it is turned on again |
| `scratchpad.*_ratio` | The next time a scratchpad is shown |
| `scratchpad.*` | On the next spawn; a running scratchpad stays |
| `focus_follows_pointer`, `pointer_*`, `floating.snap`, `navigation.cross_monitor`, `move_step` | On the next pointer motion, button press, drag or focus change |
| `animation.*`, `animation()` | On the next animation; a running animation finishes with its old values |
| `idle.dim_color`, `idle.fade_ms`, `idle.power_fade_ms` | On the next dim or sleep (for `idle.power_fade_ms` from reading the code) |
| `zoom.max` | Immediately: a monitor zoomed in further than the new maximum zooms out to it |
| `zoom.duration_ms`, `zoom.curve` | On the next change of the zoom level; a zoom in progress finishes with its old values |
| `zoom.follow`, `zoom.smoothing`, `tilt` | Immediately |
| `hdr` | Immediately for the monitor. Applications can send HDR content only when `hdr` was on for a monitor at startup, so turning it on for the first time takes effect for them after a restart of shale |
| `sdr_brightness` | Immediately |
| `render.allow_tearing`, `session.vt_switching` | On the next frame or key press (from reading the code; not tested on hardware) |
| `xwayland.enabled` | Immediately for applications started afterwards; running X11 applications keep running |
| `autostart()` | A new or changed command runs immediately; the others do not run again |

A reload keeps windows with their tree, window state, focus and stacking order, the focus history, marks and preselections,
scratchpads, an open Overview, a window drag, a started key chain, an open key table, a held repeat, the elapsed idle time, and
everything set over IPC: settings, rules, key bindings, and the scale, name and other settings of a monitor.

A reload loses:

- the IPC value of a setting whose line in the file changed. Removing the line later does not bring the value back.
- the removal of a file rule by a command, when any other `rule()` line changed. The rule comes back.

If a reload sets the animation durations to 0 while a window opens or moves, the window can stay drawn at its old position until it
moves again.

## Errors in the config

Most errors skip only the item they are in, but some keep more of the old config or discard more of the file. Startup and reload
handle them as follows:

| Error | Result |
| --- | --- |
| Unknown setting or field, bad value, bad `bind`, `rule`, `workspace` or `autostart` entry | Shale skips that item and applies all others. In a table (`config{}`, `monitor`, `animation`, `rule` or `bind` options) it skips only the bad field. |
| `keyboard.*` keymap settings that do not compile | Shale skips the five keymap settings together. |
| `require()` of a module that does not load, or that raises an error while it loads | Shale drops what the module set before the error. On a reload, the last good text of the module runs in its place, so its settings stay. At startup, or for a module that never loaded, `require` returns a [placeholder](#the-placeholder-for-a-failed-module). |
| An error in a module function that `init.lua` calls, such as `require("rules").setup()` | At startup, what the function set before the error stays, the call returns the placeholder, and `init.lua` continues with its next line. On a reload, it is handled as an error in `init.lua` itself. |
| Bad `idle` entry, or a failed module when no other file calls `idle` | The running idle list stays complete. At startup the valid entries apply. |
| Monitor settings that the kernel or the driver rejects | No monitor changes. Names, workspaces and all other settings apply. |
| Syntax error or runtime error in `init.lua` itself | On a reload, the running config stays unchanged. At startup, what was set before the error applies. |
| More than 2 s of evaluation, or no memory left | Nothing from the file applies: the running config stays, or at startup shale uses the default config. |

When a reload skips an item, the item keeps the value that the last load gave it, if it has one and the file does not set it
elsewhere. Otherwise it returns to its default.

Each error names the file and line, except for monitor settings that the driver rejects: that error names only the reason. The log
has all errors. The `config` field of the session in the [event stream](stream.md#objects) has the first 32 and the total count,
until the next load.

### The placeholder for a failed module

When a module fails to load at startup, `require` returns a placeholder, so the rest of `init.lua` keeps running. The placeholder
looks empty to `pairs`, `ipairs` and `#`, and any field access, call, concatenation or arithmetic on it returns the placeholder
again. `config`, `bind`, `idle` and the other [calls](#the-calls) reject it: they report the error and skip the item. If the last
good text of a module fails on a reload too, because another module changed, the reload keeps the running config unchanged.

Limits:

- At startup, shale catches errors only in a function that is a direct field of the module table, or in the module itself
  (`require("rules")()`). Calls such as `require("rules").ui.setup()`, and functions reached through `__index`, are not caught: an
  error in them ends `init.lua`.
- At startup, a `pcall` in `init.lua` around a function that calls `require("name").setup()` does not see the error.
  `pcall(require("name").setup)` does, and so does every `pcall` inside a module.
- At startup, a module function that runs as a coroutine (`coroutine.wrap(m.fn)`) cannot yield, and an error in it does not reach
  `resume`.
- The placeholder is true in a condition. Comparing it (`m.n > 3`) or using it as a loop limit (`for i = 1, m.n`) is an error in
  the file that does it.
- `tostring` and `string.format` turn the placeholder into text such as `table: 0x7f...`, `table.concat` into an empty string, and
  `table.insert` adds the value to it. None of these reports an error.
- Globals that a module changed before its error stay changed.

### Errors caught with pcall

A call through `pcall(config, key, value)` or `pcall(require, name)` returns the error to your config and reports nothing. Use it
for a setting or a module that does not exist on every machine. A file that exists but is broken is handled differently, and its
error is reported once, even under `pcall`:

- `pcall(require, name)` of a module that is found but does not load, or raises an error, is reported. The `pcall` receives the
  error, so your fallback runs. A module that is not found and a loop of modules are not reported, with one exception: if a module
  of the running config hits a loop during a reload and does not load later in that reload, the loop is reported and the reload
  changes nothing. A module that uses the placeholder of another failed module and then fails is not reported either; the report of
  the other module names the cause.
- `pcall(require, name)` during a reload, for a module of the running config that now fails or is gone, runs the last good text of
  the module, as a plain `require` does, and the `pcall` succeeds.
- `dofile(path)` of an existing file in the folder of `init.lua`, or below it, that raises an error is reported. The `pcall`
  receives the error.

## Check a config without a session

```sh
shale --check-config                 # the init.lua that a session would load
shale --check-config ~/dots/shale    # a directory with an init.lua, or a file
```

This runs the real loader on the file and its `require()` modules, prints each error on its own line on stderr, and exits with 1 if
there is an error, else 0. A file that does not exist is an error; there is no fallback to the default config. It needs no monitor,
GPU, socket or `XDG_RUNTIME_DIR`, so it runs in a Nix build. libxkbcommon can add its own lines about a keyboard layout.

The check runs your Lua code, including code that writes files. Only these are different:

- `autostart`, `idle` and `bind` commands never run.
- `os.execute` does nothing and returns 0, and `io.popen` returns an empty stream.
- `os.exit` is an error, as in a session, which it would end.
- `shale.monitors()` returns an empty list.

It cannot find errors that need a real monitor:

- a mode that the monitor rejects
- a `config_for` name that matches no monitor or workspace
- a monitor-only setting given for a workspace name

A monitor in `workspace()` that no `monitor()` call names is only a warning, because it can be the connector of a monitor that is
not connected.

## The calls

| Call | Form | Effect |
| --- | --- | --- |
| `bind` | `bind(combo, shell_command or function[, {label="...", while_locked=true, repeat_delay_ms=N, repeat_interval_ms=N, repeats=false}])` | Binds a key, a mouse button, a scroll direction, the lid or tablet mode ([names](ipc.md)) to a shell command or a [Lua function](lua.md#functions). [`;`, `:`, `@` and `~`](ipc.md#wm-for-shale-itself) create chains, key tables, a binding on key release, and a binding that also passes the key to the window. [`while_locked=true`](ipc.md#key-bindings-that-work-while-the-session-is-locked) lets it run while the session is locked. An omitted repeat option uses `bindings.repeat_*`; `repeats=false` or `repeat_delay_ms=0` turns repeat off for this binding. An option that is negative, not a whole number or unknown is skipped, and the binding still works. |
| `gesture` | `gesture(name, shell_command or function[, {label="..."}])` | Runs once per [touchpad gesture](ipc.md): `swipe:3:left` (or `right`, `up`, `down`; 3 to 5 fingers) or `pinch:2:in` (or `out`; 2 to 5 fingers). |
| `on` | `on(kind, function(new, old) ... end)` | Calls the function after each change to a `monitor`, `workspace`, `subspace`, `window`, `card` or `thumbnail`, the `focus`, the `stack`, the `session`, a `device`, the `overview` or `pick_place`: see [hooks](lua.md#hooks). `on("exit", function() ... end)` calls it once, when shale exits. |
| `command` | `command(name, function(args) ... end)` | Registers a function that `shalec lua NAME ARGS...` calls: see [commands](lua.md#commands). |
| `layout` | `layout(name, function(area, windows) ... return boxes end)` | Registers a function that returns the boxes of the tiled windows: see [layouts](lua.md#layouts). |
| `plugin` | `plugin(name[, {option=value, ...}])` | Loads the Lua plugin in the folder `plugins/<name>` with these options: see [Lua plugins](lua.md#plugins). |
| `rule` | `rule(pattern, {key=value, ...})` | Adds a [rule](windows.md#rules) for windows, bars and menus. |
| `config` | `config(key, value)` or `config({key=value, ...})` | Sets [settings](settings.md) for all of shale. A value is a string, a number or a boolean. |
| `config_for` | `config_for(scope, key, value)` | Sets a value for one monitor, workspace or EDID identity. Names are those that exist after the `monitor` calls of the same load, so the old name of a renamed monitor is an error. |
| `input` | `input(device, {option=value, ...})` | Sets `input.*` settings, without the `input.` prefix, for one [input device](settings.md#keyboard-and-input-devices): by its identity, its name, or `type:` followed by its type. A keyboard can also have its own `layout`, `variant`, `options`, `model` and `rules`. |
| `animation` | `animation(name, definition)` | Creates or changes an [animation](lua.md#animations). |
| `monitor` | `monitor(identity, options)` | Sets the [settings of a monitor](monitors.md#monitor-settings), by its identity. |
| `workspace` | `workspace(name, {monitor, ...}, ...)` | Declares a workspace and the monitors for each of its subspaces: see [workspaces](monitors.md#workspaces-and-monitors). |
| `each` | `each("external"[, monitor, ...])` | Used in place of a monitor list in `workspace()`: one subspace for each external monitor that no line names. |
| `autostart` | `autostart(command)` or `autostart({command, ...})` | Shell commands that run once after startup. A reload runs those that are new in the file. |
| `idle` | `idle({{timeout_ms=N, action=STRING[, power="battery"]}, ...})` | Sets what happens after a time without input, and replaces the previous list. `dim` dims the monitors, `off` puts them to sleep until the next input, and any other string is a shell command. A stage with `power="battery"` or `power="plugged_in"` applies only on that power source. When the power source changes while the session is idle, the remaining stages start their timers again. |
| `shale.monitors` | `shale.monitors()` | Returns the identities of the connected monitors, as a list. |
| `shale.run` | `shale.run(word, ...)` | Runs a `shalec` command inside shale and returns its answer as a string. A rejected command raises a Lua error. A number that names a window is its `id`, as in the [event stream](stream.md#commands). Only inside a [function](lua.md#functions). |
| `shale.get` | `shale.get(kind)` | Returns the objects of a kind as a table keyed by `id`, or the single object for `focus`, `stack`, `session`, `overview` and `pick_place`. The last two are `nil` while none exists. The objects show the state at the end of the last change, without what the running function did. Only inside a function. |
| `shale.query` | `shale.query(word, ...)` | Runs [`shalec query`](ipc.md#query-for-what-the-event-stream-does-not-have) inside shale and returns its answer as a table, such as `shale.query("-T")` for the tree. Only inside a function. |
| `shale.after` | `shale.after(ms, function() ... end)` | Calls the function once, after 10 ms to one day, and returns a function that cancels it: see [timers](lua.md#timers). |
| `shale.spawn` | `shale.spawn(shell_command)` | Starts a program without waiting for it. Only inside a function. |

Values have length limits, in bytes. A value that is too long, or a list with too many entries, is a config error that names the
line, and the item is skipped. Shale never truncates a value. The limits for `config` keys and values also apply to `config` writes
over IPC.

| Value | Limit |
| --- | --- |
| `bind` combo, `bind` command, `rule` pattern, `config` value, `idle` action | 255 |
| `rule` options, joined as `key=value key=value ...` | 511 |
| `autostart` command | 511 |
| `config` key, `config_for` scope | 127 |
| `input` device and option, combined | 238 |
| `monitor` identity, a monitor in `workspace` | 255 |
| animation `curve` | 127 |
| `monitor` `name` and `mode` | 63 |
| `animation` and `workspace` names | 63 |
| `workspace` | 16 lists, 4 monitors in each |
| `idle` stages | 16 entries |

## Example

A config that uses most of the calls. `common` is a module of your own: `common.lua` in the folder of `init.lua`, here containing
`return {terminal = "foot"}`.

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
