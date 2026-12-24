# Configuration

Shale reads the first of these files: `$XDG_CONFIG_HOME/shale/init.lua` (or `~/.config/shale/init.lua`),
`/etc/xdg/shale/init.lua`, and a small built-in one. [contrib/reference-config.lua](../contrib/reference-config.lua) has
every key with its default, and `make docs-check` compares the names and defaults on this page with the code.

A setting can be for everything or for a part. The first one that exists counts:

```text
workspace -> monitor -> global
name of an input device -> its type -> global
```

`config()` sets the global value and `config_for()` one for a monitor or a workspace, also for a monitor that is not
connected, by its identity. `shalec config` changes a running session, and the change ends with it.
`xwayland.enabled` is only global.

## Keyboard and input devices

A change holds for the devices that are connected and for later ones. A keymap that does not compile is refused, and the old
one stays. Virtual keyboards keep their own keymap. `keyboard.repeat_*` is the repeat in applications; binds have
`bindings.repeat_*`. An output name in `input.tablet_output` that is not there means the whole layout.

An `input.*` setting counts only where the device has the option. An empty value is the default of the device.
`input()` sets them for one device or one type, except `input.tablet_output`:

```lua
config("input.natural_scroll", true)
input("type:touchpad", {disable_while_typing = true, scroll_speed = 0.6})
input("Logitech G Pro", {accel_profile = "flat", natural_scroll = false})
```

The types are `keyboard`, `pointer`, `touchpad`, `touch`, `tablet`, `tablet_pad` and `switch`; a pointer that knows taps
is a `touchpad`. `shalec query --devices` has the name and the type of each device. An option of `input()` that the
device lacks is in its `unsupported` list, and once in the log.

The cursor changes at once, also over an X11 window that sets none and in a remote desktop. Programs that run keep their
own cursor, and later ones get `XCURSOR_THEME` and `XCURSOR_SIZE`.

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `keyboard.rules` | XKB string | empty | XKB rules; empty inherits `XKB_DEFAULT_RULES` |
| `keyboard.model` | XKB string | empty | XKB model; empty inherits the environment |
| `keyboard.layout` | XKB string | empty | Comma-separated layouts, e.g. `us,de` |
| `keyboard.variant` | XKB string | empty | Per-layout variants |
| `keyboard.options` | XKB string | empty | XKB options, e.g. `caps:escape` |
| `keyboard.repeat_rate` | integer Hz | `25` | Application key repeat rate; `0` disables client repeat |
| `keyboard.numlock` | boolean | `false` | Turn Num Lock on when a keyboard appears (startup and hotplug); reloads leave it alone |
| `keyboard.repeat_delay_ms` | integer ms | `600` | Application key repeat delay |
| `input.tap_to_click` | boolean | `true` | A tap on the touchpad is a click |
| `input.drag_lock` | boolean | empty | A drag that began with a tap goes on for a moment after the finger lifts |
| `input.natural_scroll` | boolean | empty | The content follows the fingers or the wheel |
| `input.left_handed` | boolean | empty | Swap the left and the right button |
| `input.accel_speed` | number | empty | Pointer acceleration, -1 to 1 |
| `input.accel_profile` | enum | empty | `adaptive` or `flat` |
| `input.scroll_method` | enum | empty | What scrolls: `none`, `two_finger`, `edge` or `on_button_down` |
| `input.scroll_speed` | number | `1` | Factor for the distance of each scroll, 0 to 100 |
| `input.click_method` | enum | empty | Which button a press of the touchpad is: `button_areas` (by place), `clickfinger` (by the number of fingers) or `none` |
| `input.middle_emulation` | boolean | empty | The left and the right button together are the middle button |
| `input.disable_while_typing` | boolean | empty | The touchpad does nothing while you type |
| `gestures.follow` | boolean | `false` | Three fingers to the side pull the next workspace in, or move a [row of columns](#the-scrolling-layout) or the view of a [canvas](#the-canvas); see [gestures](ipc.md) |
| `input.tablet_output` | output name | empty | Map tablets to one output; empty uses the whole layout |
| `cursor.theme` | XCursor theme | empty | Compositor cursor theme, exported as `XCURSOR_THEME` to clients started later; empty uses the libxcursor default |
| `cursor.size` | integer px | `24` | Cursor size, 8 to 256, exported as `XCURSOR_SIZE` to clients started later |
| `render.allow_tearing` | boolean | `false` | Let fullscreen tearing hints request asynchronous commits |

## Lua configuration

### Load and reload behavior

The script directory is added to `package.path` as `?.lua` and `?/init.lua`,
and the standard Lua libraries are open, so a configuration may use normal Lua
control flow and `require()` sibling modules. Evaluation is protected by
`lua_pcall`. An evaluation that runs longer than 2 s stops with a runtime error.

`SIGUSR1` reloads only the user path. It compares the file with what the last load applied, and applies
only what changed: a save without a change does nothing. A config key that `init.lua` no longer sets
returns to its built-in default. What was set over IPC stays, also for a key that the file sets, until its
line in the file changes. A new start of shale drops it. A reload runs the `autostart()` commands that the last
load did not have; a command whose text changed counts as new. A command that leaves the file runs on. The next section lists what a reload does to the live session.

An error costs only the item it is in. This is the same at startup and on a reload:

| Error | Result |
| --- | --- |
| Unknown key or field, bad value, bad `bind`, `rule`, `workspace` or `autostart` entry | That item is skipped, all others apply. In a table (`config{}`, `monitor`, `profile`, `rule` or `bind` options) only the bad field is skipped. |
| `keyboard.*` keymap settings that do not compile | The five keymap keys are skipped together. |
| `require()` of a module that does not load, or that raises an error while it loads | What the module set before the error is dropped. Reload: the last good text of the module runs in its place, so its live settings stay. Startup, or a module that never loaded: `require` returns a stand-in (see below). |
| An error in a function of a module that `init.lua` calls, such as `require("rules").setup()` | Startup: what the function set before the error stays, the call returns the stand-in, and `init.lua` goes on with its next line. Reload: the same as an error in `init.lua` itself. |
| Bad `idle` entry, or a failed module when no other file calls `idle` | The live idle list stays whole. At startup the good entries apply. |
| Outputs that the backend refuses | No output changes; names, workspaces and all other settings apply. |
| Syntax error or runtime error in `init.lua` itself | Reload: the live config stays whole. Startup: what was set before the error applies. |
| More than 2 s of evaluation, or no memory left | Nothing from the file applies: the live config stays, or startup uses the built-in configuration. |

An item that a reload skips keeps its live Lua value, if it has one and the file does not set it
in another place. Otherwise it gets the default. A startup or reload that ends without a single `bind`
adds the built-in bindings, so the session is usable. Keys that are bound over IPC stay as they are, and
a built-in key that starts an IPC chain (`super+j` with `super+j;x`) is not added.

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

Each error names the file and line, except for outputs that the backend refuses: that error names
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

### What a reload changes at once

"At once" means that open windows and running clients show the new value after the reload. "Next use" means
that a reload stores the value and the next action of that kind reads it. A key that `init.lua` no longer sets
goes to its default in the same way. A line that is the same as before does nothing.

| Setting | Effect of a reload |
| --- | --- |
| `border_width`, `window_gap*`, `underscan.*`, `*_border_color`, `border.*`, `presel_feedback_*`, `borderless_monocle`, `gapless_monocle` | At once |
| `opacity.*`, `corner.radius`, `shadow.*`, `blur.*`, `dim_inactive.*` | At once |
| `config_for()` | At once, as the key itself |
| `cursor.*` | At once for the shale cursor and the X11 root. Running clients keep their own cursor |
| `keyboard.*` | At once, also for the clients. `keyboard.numlock` only for a keyboard that appears later |
| `input.*`, `input()` | At once for each device (not tested on hardware) |
| `monitor.primary` | At once |
| `mirror.<OUTPUT>` | At once; a dropped line ends the mirror |
| `monitor()` fields | At once. A dropped field or call goes back to what a new monitor has: its preferred mode, scale 1, no rotation, a place next to the others, its connector as the name, on. A value that a command set since then stays, and so does the size of an output without a list of modes. A dark monitor stays dark and gets a new mode when it wakes |
| `rule()` `*_border_color`, `opacity`, `corner`, `blur*`, `dim_inactive`, `animation*` | At once, also over IPC |
| `rule()` `capture` | At once, also over IPC, for a recording that runs too |
| `rule()` `border` | At once, also over IPC; a tiled window keeps its place and its content gets the room of the border |
| `rule()` state, workspace, flags and the other options | Next window |
| `workspace()` | At once ([see below](#workspaces-and-monitors)) |
| `idle()` | At once. The idle time starts again, and a dimmed or dark monitor lights up |
| `gestures.follow` | Next swipe |
| `bind()`, `gesture()`, `bindings.*` | Next key press or gesture. A changed or dropped bind ends the chain, the key table or the held repeat that uses it |
| `overview.*` | At once, also in an open Overview. The switch row stays the switch row until it closes |
| `preview.max_fps` | At once |
| `split_ratio`, `floating.*`, `layout.min_window_*` | Next window or split; open windows keep their size |
| `layout.mode` | At once, where the value changes. A subspace whose layout a command set keeps it until then |
| `scroll.width` | At once for each column whose width nobody set |
| `scroll.widths` | Next `node -r next` or `prev` |
| `canvas.width`, `canvas.height` | Next window; open windows keep their size |
| `scratch.*_ratio` | Next time a scratchpad is shown |
| `scratchpad.*` | Next spawn; a running scratchpad stays |
| `focus_follows_pointer`, `pointer_*`, `navigation.cross_monitor`, `move_step` | Next motion, press, drag or focus change |
| `animation.*`, `profile()` | Next animation; one that runs goes on with its old values |
| `idle.dim_color`, `idle.fade_duration_ms`, `idle.power_fade_duration_ms` | Next dim or power off (the last one from the code) |
| `zoom.max` | At once: a monitor with a higher level goes down to it |
| `zoom.duration_ms`, `zoom.curve` | Next new level; a move that runs goes on with its old values |
| `zoom.follow`, `zoom.smoothing`, `tilt` | At once |
| `hdr` | At once for the monitor; programs see the first one only after the next start of shale |
| `sdr_brightness` | At once |
| `render.allow_tearing`, `session.vt_switching` | Next frame or key press (from the code; not tested on hardware) |
| `xwayland.enabled` | At once for new programs; X11 programs that run stay |
| `autostart()` | A new or changed command runs at once; the others do not run again |

What stays through a reload: windows with their tree, state, focus and stacking order, the focus history, marks
and preselections, scratchpads, an open overview, a window drag, a started key chain, a locked
key table, a held repeat, the elapsed idle time, and all that was set over IPC: configs, rules, binds,
and the scale, name and other settings of an output.

What a reload loses:

- the IPC value of a line that changed in the file; it does not come back when the line is dropped;
- that a command removed a rule of the file, when another `rule()` changed.

If a reload sets the animation durations to 0 while a window opens or moves, the window can stay drawn at its old
place until it moves again (shale-neu).

### Check a config without a session

```sh
shale --check-config                 # the init.lua that a session would load
shale --check-config ~/dots/shale    # a directory with an init.lua, or a file
```

This runs the real loader on the file and its `require()` modules, prints each error on its own line
on stderr, and exits with 1 if there is one, else 0. A file that does not exist is an error; there is
no fallback to the built-in configuration. It needs no display, GPU, socket or `XDG_RUNTIME_DIR`, so it
runs in a Nix build. libxkbcommon can add its own lines about a keyboard layout.

`autostart`, `idle` and `bind` commands never run. `os.execute` does nothing and returns 0, and
`io.popen` returns an empty stream. `os.exit` is an error, as in a session, which it would end. All other Lua code runs as usual, also code that writes files.

It cannot find an error that needs a real output: a mode that the monitor refuses, or a `config_for`
name that is no monitor or workspace. A monitor in `workspace()` that no `monitor()` names is only a warning, because it can be
the port of a monitor that is not there. `shale.monitors()` returns an empty list.

### Global API

| API | Accepted form | Effect |
| --- | --- | --- |
| `bind` | `bind(combo, shell_command or function[, {repeat_delay_ms=N, repeat_interval_ms=N, repeats=false}])` | Binds a key, a mouse button, a scroll, the lid or tablet mode ([names](ipc.md)) to a shell command or a [Lua function](#functions). Chords may use `;` one-shot or `:` locked chains, `@` release, and `~` replay prefixes. A repeat field left out inherits the global `bindings.repeat_*` value when the key fires; `repeats=false` (or `repeat_delay_ms=0`) disables repeat for this binding. A negative, non-integer or unknown option is skipped and the key still works. |
| `gesture` | `gesture(name, shell_command or function)` | Runs once for a [touchpad gesture](ipc.md): `swipe:3:left` (or `right`, `up`, `down`; 3 to 5 fingers) or `pinch:2:in` (or `out`; 2 to 5 fingers). |
| `on` | `on(kind, function(new, old) ... end)` | Calls the function after each change of a `monitor`, `workspace`, `subspace`, `window`, `card` or `panel`, the `focus`, the `stack`, the `session`, the `overview` or the `move`: [hooks](#hooks). `on("exit", function() ... end)` calls it once, when shale ends. |
| `command` | `command(name, function(args) ... end)` | Names a function for `shalec lua NAME ARGS...`: [commands](#commands). |
| `layout` | `layout(name, function(area, windows) ... return boxes end)` | Names a function that gives the tiled windows their boxes: [layouts](#layouts). |
| `plugin` | `plugin(name[, {option=value, ...}])` | Runs the folder `plugins/<name>` with the options: [plugins](#plugins). |
| `rule` | `rule(pattern, {key=value, ...})` | Adds a window/layer rule. String, number, and boolean values are accepted. |
| `config` | `config(key, value)` or `config({key=value, ...})` | Sets global configuration. Values may be strings, numbers, or booleans. |
| `config_for` | `config_for(scope, key, value)` | Sets a value for a monitor, a workspace or an EDID identity. Names are those after the `monitor` calls of the same load: the old name of a renamed monitor is an error. |
| `input` | `input(device, {option=value, ...})` | Sets `input.*` settings, without the `input.` in the name, for one [input device](#keyboard-and-input-devices): its name, or `type:` and its type. |
| `profile` | `profile(name, definition)` | Creates or extends a named animation profile. |
| `monitor` | `monitor(identity, options)` | Declares a persistent EDID-keyed output/logical-monitor profile. |
| `workspace` | `workspace(name, {monitor, ...}, ...)` | Declares a workspace and the monitors for each of its subspaces: [workspaces](#workspaces-and-monitors). |
| `each` | `each("external"[, monitor, ...])` | In place of a list of monitors in `workspace()`: one subspace for each external monitor that no line names. |
| `autostart` | `autostart(command)` or `autostart({command, ...})` | Shell commands that run once after startup. A reload runs those that are new in the file. |
| `idle` | `idle({{timeout_ms=N, action=STRING}, ...})` | Replaces ordered idle stages. `dim` fades to the dim color; `off` fades displays to black and powers them off until input resumes. Other strings spawn shell commands. |
| `shale.monitors` | `shale.monitors()` | Returns an array of connected monitor identity strings. |
| `shale.run` | `shale.run(word, ...)` | Runs a command of `shalec` inside shale and returns its answer as text. A refused command is a Lua error. A number that names a window is its `id`, as in the [event stream](stream.md#commands). Only in a [function](#functions). |
| `shale.get` | `shale.get(kind)` | Returns the objects of a kind as a table by `id`, or the one of `focus`, `stack`, `session`, `overview` and `move`. The last two are `nil` while there is none. They are as at the end of the last change, so without what the running function did. Only in a function. |
| `shale.after` | `shale.after(ms, function() ... end)` | Calls the function once, after 10 ms to a day, and returns a function that stops it: [later](#later). |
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
| `config_for` key | 55 |
| `input` device and option, together | 113 |
| `monitor` identity, a monitor in `workspace` | 255 |
| animation `curve` | 127 |
| `monitor` `name` and `mode` | 63 |
| `profile` and `workspace` names | 63 |
| `workspace` | 16 lists, 4 monitors in each |
| `idle` stages | 16 entries |

### Functions

`bind`, `gesture`, `on` and `command` take a Lua function.

```lua
bind("super+Return", function()
    local gap = tonumber(shale.run("config", "window_gap"))
    shale.run("config", "window_gap", gap == 0 and 8 or 0)
end)
```

`shale.run` takes the words of `shalec`, one argument for each. The function runs inside shale, so shale stops for
everything else until it returns. These rules keep a mistake from costing the session:

- **Time:** a call that needs more than 100 ms of processor time ends with an error.
- **Errors:** an error ends only that call, and the repeat of a held key. The other functions go on. It is in the list of config errors
  (`config.errors` of the [event stream](stream.md)) until the next load.
- **Waiting:** what waits for a program or a pipe is an error in a call: `os.execute`, `io.popen`, `io.read`, and to read
  or write a file that is no plain file. `os.exit` too. `shale.spawn` starts a program.
- **Loading:** `bind`, `config` and the other calls of the table above, and a first `require` of a module, work only
  while the config loads.
- **Reading:** `shale.get` has the windows, monitors and workspaces. The tree, the input devices and the effects are in
  `shalec query`, as JSON: Lua has no reader for it, so a program is the better place for them.
- `ffi`, `jit` and `debug.sethook` are not there, also not in the load: they go around the time limit.

Known gap: the limit counts Lua steps, and one call of a string function is one step. A pattern with
more than one `.-` or `.*` on a long text can stop shale for seconds: `("a"):rep(1000):find(".-.-b")` takes 1.3 s, and
0.01 s on 200 characters, which is where shale cuts the texts of a hook. With three `.-` it takes 0.7 s there too, so
keep patterns simple.

All functions of one load share their variables, and a reload starts with new ones. A reload can not see whether a
function changed, so it always takes the new one, but a bind that a command put on the same keys stays. A `bind` with a
function that has a mistake in its keys or arguments is dropped until the file is right; one with a command keeps its
last value.

### Commands

```lua
-- shalec lua gap 12
command("gap", function(args)
    shale.run("config", "window_gap", args[1])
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

### Layouts

```lua
-- The windows one above the other.
layout("rows", function(area, windows)
    local total, y, boxes = 0, 0, {}
    for _, window in ipairs(windows) do
        total = total + window.share_y
    end
    for i, window in ipairs(windows) do
        local height = area.height * window.share_y / total
        boxes[i] = {x = 0, y = y, width = area.width, height = height}
        y = y + height
    end
    return boxes
end)
config("layout.mode", "rows")
```

A layout gives the tiled windows of a subspace their boxes. `area` is `{x = 0, y = 0, width, height}`: the subspace, counted from
its own corner. `windows` is a list of `{id, share_x, share_y}` in the order of the split tree, which stays below the layout. The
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
  there, and a drag onto a window does the same. `node -B` and `-E` set all shares back to 1. A flip, a ratio, a void and a
  preselection belong to the tree and do not show.
- **Inside:** `shale.run`, `shale.get` and `shale.spawn` are errors, because the windows are in the middle of a change.
- **Names:** as for [commands](#commands), and no word that `shalec subspace -l` has already.

Three are in `contrib/plugins`: [`columns`, `master_stack` and `centred_master`](#plugins).

### Hooks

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

### Later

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

### Plugins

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

Six are in `contrib/plugins`. Copy a folder to `plugins/` to use it. With Nix: `programs.shale.plugins.<name>` with
`src`, `options` and `enable`.

- `smart_gaps`: no gap around a window that is alone on its subspace. It uses `on`.
- `columns`, `master_stack` and `centred_master`: a [layout](#layouts) each, with the name of the plugin. `columns` has the windows side by
  side. `master_stack` has the first one at the left and all others one above the other beside it. `centred_master` has
  the first one in the middle and the others in turn at its right and its left. The last two take `ratio` (0.5), the
  width of the first window as a part of the monitor.
- `focus`: a quiet time, with `on`, `command` and `shale.after`. `shalec lua focus 25` dims the windows without the focus for
  25 minutes. A new window waits on the workspace `later`, and a dialog stays. At the end, with a second `shalec lua focus` or after
  a reload, the windows come to the workspace that you look at. It needs the line `workspace("later", {"any"})` beside yours. Options: `minutes` (25), `dim` (0.5), `workspace` (`"later"`, the name of that workspace) and
  `done`, the command at the end (`notify-send`). When you take the `plugin` line away in the middle, end it first: nothing else
  brings the windows back.
- `restore`: after a login the programs of the last session start again, and each window goes back to its workspace, with its mode
  and, when it floats, its box. What a program had open is its own job. The splits and the ratios of the tiles do not come
  back: the programs start in the order that the windows had in the tree, and the faster one is there first.
  - Options: `programs = {["app-id"] = "command"}` for a program without a file `APP-ID.desktop`, or one that runs in a
    terminal; `skip = {"app-id"}` for what `autostart` or systemd starts: it gets its place and no second copy; `wait` (3), the
    seconds in which what comes by itself takes its place first; `give_up` (60), the seconds until it no longer waits
    for a program that does not come.
  - A program starts once, and again only when 5 s after its window a place is still free. A browser opens all of its windows itself.
    When its first window closes and another one comes, that one gets the place. So does a window that you open yourself in the first minute.
  - It writes 2 s after a change to `$XDG_STATE_HOME/shale/restore`, for each window the app id, the workspace, the monitor, the mode
    and the box, no title. Only you can read it. Dialogs and the scratchpad are left out.
  - When the last session crashed during its restore or less than a minute after it, no program starts, so that one that brings
    shale down does not do it at each login. The log says so. A logout is no crash. It saves nothing, so a change of the last 2 s is
    lost. One that closes the windows itself and then takes over 2 s saves the shorter list.
  - A reload starts nothing: during a restore it goes on with the places. A shale in a window of another session does nothing.

### Workspaces and monitors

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

A monitor is the `name` that `monitor()` gave it, its port, its identity, or `any`. Without a `workspace()` line there are the
workspaces `1` to `9` and `0`, each `{"any"}`.

- **`any`** is each monitor. When it stands first, the workspace has no place until somebody opens it. It then opens on the
  focused monitor and stays there.
- **An unplug** changes no list. The subspaces of the monitor go to the next one of their list, and home when the monitor is
  back. A subspace without a next one waits, and `subspace -f` refuses it.
- **Side by side:** only subspaces of the same workspace share a monitor. An empty one takes no space.
- **A monitor that no line names** is blank until somebody opens a workspace there. The first window takes a hidden
  workspace without windows. When only such monitors are connected, each list acts as if it ends with `any`, so a laptop at a
  foreign projector with a closed lid shows its windows.
- **`each("external", ...)`** is for the monitors on each port but eDP, LVDS and DSI. One that a line names gets no subspace
  from it: the `desk` above has none of `music`.
- **`layout.span`** makes the monitors of a workspace one, for each workspace by itself: `config_for("code", "layout.span", true)`.
  When the monitor with the focus has a tile, a new tiled window takes an empty monitor of the workspace, the nearest in the order
  of its line, and gets the focus. It opens beside the focus when no monitor is empty, or when you chose its place with a
  preselection or an empty cell. A rule with a monitor or a workspace decides before all this. `node -f DIR` goes over to
  the next monitor of the workspace, and `node -B` and `subspace -l` act on all of them. No tile lies over a bezel: each monitor has a tree
  of its own, because monitors differ in size, scale and position, and each tile must stay whole when one of them goes.
- **The order** of the lines is the order of the workspaces.
- **The same name twice** adds subspaces. Two subspaces of a workspace that start with the same monitor are an error.
- **A reload** matches a subspace by its workspace and the text of its first monitor, and keeps the windows, the layout and the
  place. The windows of a subspace that is gone go to another one of its workspace, else to the workspace before it.

### The scrolling layout

`config("layout.mode", "scroll")` puts the windows of a subspace in a row of columns that is wider than its monitor. One
workspace can have it alone: `config_for("web", "layout.mode", "scroll")`.

- A new window opens as a column of its own at the right of the focused one. No other window gets smaller.
- The column with the focus is always whole in view, and the row moves only as far as it must for that. With
  `focus_follows_pointer` a column that is partly in view gets the focus and stays where it is, until a click or a key.
- A column that is wholly out of view draws nothing. One that is partly in view ends at the edge of the subspace: nothing of
  it shows on the next monitor. A menu can lie over that edge, but while the row moves it ends at the edge of the monitor.
- `node -f west` and `east` go along the row, and `node -v west` and `east` move a window along it: one that is alone in its
  column passes the next column, and one of several gets a column of its own.
- `node -D SEL north` or `south`, or a drag to the upper or lower edge of a window, puts a window into a column. A drag to the
  left or right edge puts it between two columns.
- `node -r 0.4` sets the width of a column, `node -r next` and `prev` step through `scroll.widths`, and a drag of an edge
  changes only the column at its left.
- With `gestures.follow` three fingers to the side move the row, when a column at that side is not whole in view. The row stops
  at a column, which gets the focus. Else they pull the next workspace in.
- In the Overview a small workspace shows its whole row, scaled to fit.
- `subspace -l scroll` and `subspace -l tiled` change the layout of one subspace. The windows of a column are tiled as ever, and
  no change of the layout loses a window or its place.

### The canvas

`config("layout.mode", "canvas")` puts the windows of a subspace on a plane without an end, and the subspace shows a part of
it: the view. One workspace can have it alone: `config_for("mail", "layout.mode", "canvas")`.

- A new window takes `canvas.width` and `canvas.height` of the view and touches the focused window: at its right, below it, at
  its left or above it. A free side that is in view comes first. No other window moves or gets smaller.
- No two windows overlap. One that closes or floats leaves a hole, and a later window can take it.
- The window with the focus is whole in view when a command or a click gives it the focus. The view moves only as far as it must
  for that. With `focus_follows_pointer` a window that is partly in view gets the focus and the view stays, until a click or a key.
- With `gestures.follow` three fingers move the view in each direction, and it stays where they let go. A workspace without a
  window is pulled as ever, and a [gesture](ipc.md) with four fingers can change the workspace. `subspace -v DX DY` moves the
  view too: `subspace -v 0.5 0` by half of its width to the right.
- When the view leaves the window with the focus, the window nearest to the middle gets it. When none is in view, none has the
  focus, and `node focused -f` goes back to the last one. A strip of the plane with a window always stays in view.
- `node -v DIR` moves a window to the next free place on that side, over other windows if it must. `node -s` lets two windows
  change places, and `node -D` puts one beside another.
- A drag puts a window at the free place nearest to where you let go, and the preview shows it. At the edge of the monitor the
  view goes along.
- `node -r 0.4` sets the width of a window, and `next` and `prev` step through `scroll.widths`. `node -z` and a drag of an edge
  change one side. A window that gets larger pushes what is in its way, and one that gets smaller pulls nothing back.
- A canvas ends at the edges of its subspace, but the plane does not. So only `node -m` or a drag takes a window to the next
  monitor. `node -f DIR` goes there when no window of the canvas is on that side and `navigation.cross_monitor` is set.
- In the Overview a small workspace shows all of its windows, scaled to fit.
- Dialogs and other floating windows stay on the monitor when the view moves.
- `subspace -l canvas` and `subspace -l tiled` change the layout of one subspace. At first each window lies where it was. Later
  the canvas has the places that it had, and the tree has its own. Preselections and empty cells are only for the tree.

### Structured Lua values

`monitor(identity, options)` accepts:

| Field | Type | Values |
| --- | --- | --- |
| `pos` | `{x, y}` | Integer layout coordinates, from -1000000 to 1000000 |
| `mode` | string | `WIDTHxHEIGHT`, `WIDTHxHEIGHT@RATE` or `WIDTHxHEIGHT@RATEHz`; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `scale` | number | From 0.5 to 8, also a fraction such as 1.5 |
| `vrr` | string | Variable refresh rate: `off` (default), `on`, or `fullscreen`, only while a fullscreen window is on the monitor. A monitor without support gets a line in the log and no error. See `--vrr` in [the IPC page](ipc.md) |
| `transform` | string | `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` |
| `enabled` | boolean | Physical output enabled state; the last enabled output is protected |
| `name` | string | Stable logical output name |

`profile(name, definition)` recognizes the kinds `open`, `show`, `hide`,
`close`, and `geometry`. Each kind table may contain `duration_ms`,
`opacity_from`, `opacity_to`, `scale_from`, `offset_dx`, `offset_dy`, `curve`,
and `tracks = {"opacity", "scale", "offset"}`. A `curve` is `linear`, `ease-out` or
`cubic-bezier(x1,y1,x2,y2)` with x1 and x2 from 0 to 1. An offset is from -10000 to 10000 px.

The first argument is a profile name, not a kind: one call sets any
of the five kinds. The built-in profiles are `default` (fade and scale),
`appear` (only a fast fade, for bars), `slide-right` (notifications), `slide-up` (menus),
`skippy` (a small, fast scale, for the Overview) and `none`. A call on a built-in name changes only the
kinds and fields it sets; a new name starts from `default`. Each load builds the
profile again from the built-in, so a field that `init.lua` no longer sets
returns to its built-in value. A reload without the call restores the built-in
profile and removes a Lua-only name.

`profile()` holds animation profiles only. Effects come from the `blur.*`, `shadow.*` and other effect keys,
`config_for()` and `rule()`.

Example covering every Lua API:

```lua
local common = require("common")

config({
    border_width = 2,
    window_gap = 8,
    ["blur.enabled"] = true,
    ["animation.profile"] = "fast",
})
config_for("desk", "window_gap", 12)

profile("fast", {
    open = {duration_ms = 140, tracks = {"opacity", "scale"},
            opacity_from = 0, opacity_to = 1, scale_from = 0.96,
            curve = "ease-out"},
    close = {duration_ms = 100, tracks = {"opacity"}},
})

monitor("DEL:U2720Q:ABC123", {
    pos = {0, 0}, mode = "2560x1440@144", scale = 1,
    transform = "normal", enabled = true,
    name = "desk",
})
workspace("1", {"desk"}, each("external", "desk"))
workspace("2", {"desk", "any"})

rule("firefox:*:*", {workspace = "2", follow = true})
bind("super+Return", common.terminal)
autostart({"waybar", "swaybg -i ~/wallpaper.png"})
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 600000, action = "swaylock -f"},
    {timeout_ms = 900000, action = "off"},
})
```

## Runtime configuration keys

Every key has a compiled default and a type in one schema (`src/config/config.c`). Lua `config()`,
`config_for()`, monitor profiles and IPC `config` check each write against it. A write with an
unknown key or a value that does not fit the type fails and changes nothing: in Lua the write is
reported and skipped, over IPC the command returns an error.

| Type | Accepted values |
|---|---|
| integer | decimal digits, 0 or more, in the 32-bit range, or empty. `border_width`, `window_gap` and `window_gap_inner` go up to 10000, `shadow.offset_x` and `shadow.offset_y` from -10000 to 10000. |
| number | a decimal number (no `nan`, `inf` or hex), or empty |
| boolean | `true`, `false`, `on`, `off`, `1`, `0`, or empty |
| color | `#RRGGBB` or `#RRGGBBAA`; for "color or none" also empty |
| colors | 1 to 8 colors with `,` between them, and after them the angle of the gradient, `0deg` to `360deg`: `#5CC4C4,#C678DD,45deg` |
| widths | 1 to 16 shares of the subspace with spaces between them, more than 0 and up to 1: `1/3 0.5 1` |
| list of monitors | `{"desk", "laptop"}` in Lua, a list in Nix, and one text with `;` between the names over IPC |
| text | any value |

An empty number or boolean makes the reader use its built-in fallback. Keys with a runtime name
part (`mirror.<output>`, `scratchpad.profile_<name>`, `animation.layer.<namespace>`) take text.
Ranges are still applied by the consumer through clamping.

### Tree, layout, navigation, and pointer

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `border_width` | integer px | `2` | Window and feedback border width; `0` hides the border |
| `zoom.max` | number | `1` | The largest level of the zoom, 1 to 8; with 1 there is none |
| `zoom.duration_ms` | integer ms | `0` | How long the zoom takes to a new level, 0 to 10000; `0`: it is there at once |
| `zoom.curve` | curve | `ease-out` | How the zoom goes to a new level: `linear`, `ease-out` or `cubic-bezier(X1,Y1,X2,Y2)`, as the `curve` of a `profile()` |
| `zoom.follow` | `edge`, `center` | `edge` | What the zoom shows: it moves when the pointer is near its edge, or keeps the pointer in the middle |
| `zoom.smoothing` | integer ms | `0` | How long the zoom takes to come after the pointer, 0 to 10000; `0`: it moves with it |
| `underscan.top` | integer px | `0` | Top output inset, before panel reservations |
| `underscan.right` | integer px | `0` | Right output inset |
| `underscan.bottom` | integer px | `0` | Bottom output inset |
| `underscan.left` | integer px | `0` | Left output inset |
| `tilt` | number | `0` | Turns the picture of a monitor clockwise, -5 to 5 degrees |
| `hdr` | boolean | `false` | Drives a monitor in HDR, if it can |
| `sdr_brightness` | number | `203` | Light of white on a monitor in HDR in nits, 80 to 1000. A window with HDR keeps its own |
| `window_gap` | integer px | `0` | Outer edge gap. At the ends of a row in the layout `scroll` it is at least half of `window_gap_inner` |
| `window_gap_inner` | integer px | `0` | Total gap across a sibling split fence |
| `split_ratio` | number | `0.5` | Initial split ratio for newly created nodes |
| `borderless_monocle` | boolean | `true` | Remove borders in monocle |
| `gapless_monocle` | boolean | `true` | Remove outer gaps in monocle |
| `focused_border_color` | colors | `#5CC4C4` | Focused window border: one color or a [gradient](#borders) |
| `normal_border_color` | colors | `#2F4256` | Unfocused window border |
| `urgent_border_color` | colors | `#E5533D` | Urgent window border |
| `marked_border_color` | color or none | empty | Shown in the border of a marked window, beside the color of the focus |
| `locked_border_color` | color or none | empty | The same for a locked window |
| `sticky_border_color` | color or none | empty | The same for a sticky window |
| `floating_border_color` | color or none | empty | The same for a floating window |
| `border.fade_ms` | integer ms | `0` | How long a border takes to other colors, 0 to 10000; `0`: at once |
| `border.turn_ms` | integer ms | `0` | How long one turn of the gradient of the focused window takes, 0 to 600000; `0`: it stands still |
| `presel_feedback_color` | color | `#5CC4C4` | Preselection outline/fill base |
| `presel_feedback_fill_alpha` | number | `0.12` | Preselection fill alpha |
| `floating.width_ratio` | number | `0.5` | Initial floating width; invalid ratios fall back to default |
| `floating.height_ratio` | number | `0.6` | Initial floating height; invalid ratios fall back to default |
| `layout.mode` | `tiled`, `monocle`, `scroll`, `canvas` or a name | `tiled` | The layout of a subspace: a tree of tiles, one window at a time, [a row of columns](#the-scrolling-layout), [a plane without an end](#the-canvas), or a [`layout()`](#layouts) of the config |
| `layout.span` | boolean | `false` | The monitors of a workspace [are one](#workspaces-and-monitors): a new window takes an empty one |
| `scroll.width` | number | `0.5` | Width of a new column as a share of the subspace, 0.05 to 1 |
| `scroll.widths` | widths | `1/3 1/2 2/3 1` | The steps of `node -r next` and `prev` |
| `canvas.width` | number | `0.5` | Width of a new window on a [canvas](#the-canvas) as a share of the subspace, 0.05 to 1 |
| `canvas.height` | number | `1` | Height of a new window on a [canvas](#the-canvas) as a share of the subspace, 0.05 to 1 |
| `layout.min_window_width` | integer px | `80` | Absolute minimum used by split feasibility, clamped to 0–10000 |
| `layout.min_window_height` | integer px | `60` | Absolute minimum used by split feasibility, clamped to 0–10000 |
| `layout.min_window_width_ratio` | number | `0.10` | Output-relative width floor |
| `layout.min_window_height_ratio` | number | `0.10` | Output-relative height floor |
| `navigation.cross_monitor` | boolean | `false` | Allow unqualified directional focus to cross outputs |
| `focus_follows_pointer` | boolean | `false` | The pointer gives keyboard focus to a window it enters |
| `pointer_follows_focus` | boolean | `false` | A keyboard focus change moves the pointer to the center of the focused window |
| `pointer_follows_monitor` | boolean | `false` | A monitor focus change moves the pointer to the center of that monitor |
| `pointer_modifier` | enum | `super` | `super`/`hyper`/`mod4`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod3` or `mod5`. A bind of the same button wins over `pointer_action1/2/3` |
| `pointer_action1` | enum | `move` | Modifier + button 1: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer_action2` | enum | `resize_side` | Modifier + button 2, the same words |
| `pointer_action3` | enum | `resize_corner` | Modifier + button 3, the same words |
| `pointer_move_preview_color` | color | `#5CC4C4` | Tiled drag/drop preview color |
| `pointer_move_preview_fill_alpha` | number | `0.35` | Occupied-target preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_fill_alpha` | number | `0.14` | Empty-subspace preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_scale` | number | `0.72` | Empty target size, clamped to 0.1–1 |
| `pointer_move_preview_fade_duration_ms` | integer ms | `100` | Initial preview fade, clamped to 0–500 |
| `pointer_move_preview_duration_ms` | integer ms | `120` | Preview geometry transition, clamped to 0–500 |
| `move_step` | integer px | `20` | Distance `node -v DIR` moves a floating window, clamped to 0–10000 |

A click, a touch or a pen tap never moves the pointer, and a pointer that a focus change moved
gives no focus. When the window and the monitor change together, `pointer_follows_focus` wins. The
three keys do nothing while the session is locked, the Overview is open, or a button, a touch or pen
drag, or a grab (a popup menu, a drag and drop) is held.

Pointer actions other than `move`, `resize_side`, and `resize_corner` resolve
to no action.

### Effects and animations

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `opacity.enabled` | boolean | `true` | Master per-window opacity switch |
| `opacity.default` | number | `1.0` | Window opacity, clamped to 0–1 |
| `blur.enabled` | boolean | `false` | Enable the blur behind windows. A window also needs a rule: `rule("*", {blur = true})` for all of them |
| `blur.strength` | number | `-1` | `-1` means full/default; otherwise 0–10 mapped to 0–1 |
| `blur.xray` | boolean | `false` | Use optimized bottom-layer blur sampling |
| `blur.tiled_backdrop` | enum | `wallpaper` | `wallpaper`: tiled windows blur only the cached background, like SwayFX, so content changes never re-blur (neighbouring tiles no longer tint the outer edge of a window's blur). A tile that moves across others keeps to that too. `exact`: also sample neighbours within the kernel's reach, which keeps those windows on the per-frame live blur path |
| `blur.ignore_transparent` | boolean | `false` | Mask transparent client pixels out of blur |
| `blur.passes` | integer | `3` | Pass count of the blur, for all windows, clamped to 0–10 |
| `blur.radius` | integer | `5` | Radius of the blur, for all windows, clamped to 0–10 |
| `blur.noise` | number | `0.02` | Blur noise, clamped to 0–1 |
| `blur.brightness` | number | `0.9` | Blur brightness, clamped to 0–2 |
| `blur.contrast` | number | `0.9` | Blur contrast, clamped to 0–2 |
| `blur.saturation` | number | `1.1` | Blur saturation, clamped to 0–2 |
| `shadow.enabled` | boolean | `false` | Enable window shadows. A tile and its shadow end at the edge of the monitor; a floating window and its shadow can lie over the next one |
| `shadow.blur_sigma` | number | `20` | Shadow blur sigma; negative becomes zero |
| `shadow.offset_x` | integer px | `0` | Horizontal shadow offset |
| `shadow.offset_y` | integer px | `0` | Vertical shadow offset |
| `shadow.color` | color | `#0000007F` | Shadow color and alpha |
| `dim_inactive.default` | number | `0.0` | Unfocused dim strength, clamped to 0–1 |
| `dim_inactive.fade_ms` | integer ms | `0` | How long the dimming takes to change, for example when the focus goes, 0 to 10000; `0`: at once |
| `dim_inactive.unfocused_color` | color | `#000000FF` | Ordinary inactive overlay color |
| `dim_inactive.urgent_color` | color | `#900000FF` | Urgent inactive overlay color |
| `corner.radius` | integer px | `0` | Rounded-corner radius; `0` gives square corners |
| `animation.profile` | profile name | `default` | Default named animation profile |

Dynamic key `animation.layer.<namespace-glob>` selects a named animation
profile for matching layer-shell namespaces. It has no compiled entry because
the namespace suffix is user-defined.

The backend-wide blur grading keys (`passes`, `radius`, `noise`, `brightness`,
`contrast`, `saturation`) are global in practice. Per-window effect defaults
and animation selection can be for a monitor or a workspace.

### Scratchpad, bindings, session, and idle

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `scratchpad.default` | profile name | empty | Default named scratchpad profile |
| `scratch.width_ratio` | number | `0.5` | Centered scratchpad width ratio |
| `scratch.height_ratio` | number | `0.5` | Centered scratchpad height ratio |
| `bindings.chain_timeout_ms` | integer ms | `1000` | One-shot chain timeout |
| `bindings.repeat_delay_ms` | integer ms | `0` | Key-repeat initial delay; disabled by default, positive enables repeat globally |
| `bindings.repeat_interval_ms` | integer ms | `40` | Repeat interval; `0` disables repeat |
| `overview.arrangement` | enum | `workspaces` | `workspaces`: each workspace is a small copy of its monitor; `rows`: all windows in rows, those of a workspace together; `switch`: one row in the middle, for a held key ([pictures of each](ipc.md#overview--all-windows-at-a-glance)) |
| `overview.min_scale` | number | `0.5` | The least size of a small workspace, as a part of its monitor (0.05 to 1). When all of them fit larger than this they are larger, so one workspace alone is as large as fits. When they do not fit, the ones at the ends are past the edge |
| `overview.direction` | enum | `horizontal` | The small workspaces from left to right, or `vertical`: from top to bottom, with the names beside them |
| `overview.empty_workspaces` | boolean | `false` | Show each empty workspace. Without it only the current one, and one after the last window as a place to drop a window |
| `overview.filter` | enum | `all-workspaces` | `all-workspaces`, `current-workspace`, or `current-app` |
| `overview.animation` | profile | `skippy` | Open, close, and geometry animation profile |
| `overview.blur` | boolean | `false` | Blur behind cards |
| `overview.focus_follows_mouse` | boolean | `true` | Hover changes the stable selection |
| `overview.switch_release_key` | keysym | `Super_L` | Release-to-commit key in switch mode |
| `overview.outer_gap` | integer px | `32` | Distance to the edge of the monitor, and to the bar |
| `overview.inner_gap` | integer px | `20` | Gap between the windows, where they are not in their own places |
| `overview.subspace_gap` | integer px | `32` | Gap between the workspaces |
| `overview.subspace_label_height` | integer px | `40` | Room for the name of a workspace, which a shell draws ([`label`](stream.md#objects)) |
| `overview.max_preview_scale` | number | `1.0` | The largest scale of a window in the rows and in the switch row |
| `overview.dim_color` | color | `#000000A0` | What darkens the wallpaper behind the cards; in the switch row, the desktop |
| `overview.selection_color` | color | `#5CC4C4FF` | The mark of the chosen card: a ring around its border |
| `overview.selection_width` | integer px | `4` | Selected-card outline width, clamped to 1–32 |
| `preview.max_fps` | integer | `30` | Frames per second of a hidden window whose card the Overview shows (1 to 1000). A recording of the window has no such limit |
| `session.vt_switching` | boolean | `true` | Permit compositor-handled VT switching |
| `xwayland.enabled` | boolean | `true` | Start/stop Xwayland; global-only |
| `monitor.primary` | list of monitors | empty | Primary monitor, the best one first, each by name, connector or `MAKE:MODEL:SERIAL`: `{"desk", "laptop"}`, and over IPC `"desk; laptop"`. The first connected one is primary. When none is connected, or without a list, it is the top-left monitor (position order). A monitor that sleeps stays primary, a mirror never is. When shale starts it is also the first `wl_output`, which some programs take for fullscreen |
| `idle.dim_color` | color | `#00000090` | Internal full-scene idle dim overlay |
| `idle.fade_duration_ms` | integer ms | `500` | Smooth dim and undim transition; `0` makes it immediate, maximum `60000` |
| `idle.power_fade_duration_ms` | integer ms | `500` | Fade to black before output power-off and fade in after power-on, including output-power protocol requests; `0` makes it immediate, maximum `60000` |

Dynamic key `mirror.<CONNECTOR|MAKE:MODEL:SERIAL>` clones a source onto that
output whenever both are connected: `primary` or a monitor name, connector or
identity. Clearing the key restores the output; mirrors started with
`monitor --mirror` are not affected by these keys. Example:
`config("mirror.HDMI-A-1", "primary")` for a projector.

Placing an output so it overlaps another (with `monitor(... {pos = ...})`,
`monitor --pos` or output-management) makes it a region mirror: it leaves the
logical layout like any mirror and shows only the part of the larger output
it covers, black where it hangs past the edge. Equal sizes keep the primary,
then the earlier-connected output, as the source. Moving it clear restores
it as a normal monitor at the new position.

Dynamic key `scratchpad.profile_<NAME>` defines the spawn command for a named
scratchpad profile.

## Rules

Patterns are fnmatch-style globs in `class`, `class:instance`, or
`class:instance:title` form. Missing parts and `*` match anything. For Wayland
clients, `class` maps to the app ID; Xwayland supplies class and instance.

| Option | Values | Effect |
| --- | --- | --- |
| `workspace` | [selector](ipc.md#4-selectors) | The workspace it opens on: `3`, or `desk/3` for its subspace on that monitor |
| `monitor` | [selector](ipc.md#4-selectors) | Initial monitor |
| `state` | `tiled`, `floating`, `fullscreen`, `scratch` | Initial management state; `floating` wins over a window that asks to open maximized |
| `layer` | `below`, `normal`, `above` | Stacking layer |
| `follow` | boolean | Follow routed window |
| `sticky` | boolean | The window floats, and is on each subspace that its output shows |
| `hidden`, `marked`, `urgent` | boolean | Initial flags |
| `locked` | boolean | The window opens locked: `node -c` and a taskbar do not close it. `node -k` and the window itself still do. `node -g locked=off` unlocks it |
| `size` | `WIDTHxHEIGHT`, each in px or % | Size with the border when the window floats for the first time, or as a scratchpad: `800x600`, `50%x80%`. A % is of the subspace without the bars. A larger size is cut to that room. A window of one fixed size keeps it |
| `position` | `X,Y`, each in px or % | Place of a window that has no tile, at the same time as `size` and in the same subspace. `20,40` is from the left and top edge, `-20,-40` from the right and bottom one. A % is a part of the free room: `50%,100%` is in the middle at the bottom. The window stays in the subspace. No rule: the middle |
| `idle_inhibit` | `visible`, `focus`, `fullscreen`, `off` | Holds the idle stages and the idle clients while the window is on the monitor, has the focus, or is fullscreen on the monitor. `off`: not even when the window asks for it. A locked session is never held |
| `activation` | `focus`, `urgent`, `off` | What the window gets when it asks for the focus: the focus, also with no press or key before it and also on a hidden subspace; the urgent mark; or nothing. No rule: the focus after a press or key, else the mark. A new window gets its first focus as before, and a click or a bar can always focus it |
| `border` | boolean | Draw the border; without it the content takes its room. Open windows follow too |
| `capture` | boolean, or `"block"` | `false`: a picture of the monitor leaves the window out and shows what is behind it. `"block"`: it is black there. The monitor shows it as always; see [private windows](#private-windows). Open windows follow too |
| `focus` | boolean | Keyboard focus of an override-redirect X11 window |
| `opacity` | 0–1 | Per-window opacity override |
| `corner` | non-negative px | Corner-radius override |
| `blur` | boolean | Blur override |
| `blur_xray` | boolean, `auto` for a layer surface | Optimized blur override |
| `blur_strength` | 0–10 | Blur strength of a layer surface, up to the strongest `blur.strength`. A lower one is blurred again on each change below or in it, also with xray |
| `blur_ignore_transparent` | boolean | Transparent-pixel masking override |
| `dim_inactive` | 0–1 | Inactive dim override |
| `animation` | profile name | Per-window profile override |
| `focused_border_color`, `normal_border_color`, `urgent_border_color` | colors, without a space | The [border](#borders) of the window in this state |
| `marked_border_color`, `locked_border_color`, `sticky_border_color`, `floating_border_color` | color, or empty for none | What its border shows for this flag |

For `capture` the title of a window counts as it is now; the other options look at it when the window opens or the rules change.

Lua `rule()` reports and skips an option that is not in this table, a value that does not fit, and a
value with a space in it. `shalec rule -a` stores any token and ignores the ones it does not know. Rule changes are reapplied to already managed clients for effect
and animation fields.

### Borders

```lua
config("focused_border_color", "#5CC4C4,#C678DD,45deg")
config("sticky_border_color", "#E5C07B")
config("border.fade_ms", 150)
config("border.turn_ms", 6000)
rule("ghostty", {focused_border_color = "#98C379,#5CC4C4,90deg"})
```

- A gradient goes over the whole window, from the first color to the last one. The angle says where the last one is:
  `0deg` right, `90deg` at the bottom, and so on clockwise. Without an angle it is `0deg`.
- A marked, locked, sticky or floating window shows the color of that flag as the last one of its border, so the color
  of the focus stays beside it. More than 8 colors do not fit: then the last ones of the gradient are left out.
- `border.fade_ms` counts for each change of the colors: the focus, the urgent mark, a flag or a setting. The angle does not fade.
- `border.turn_ms` turns the gradient of the focused window, in at most 30 steps in a second. Each step draws only the
  pixels of the border. It stands still while no pixel of the border is seen, while the session is locked or idle,
  in the Overview, on a text console, and on battery. Shale looks for the battery every 10 s.

### Private windows

```lua
rule("org.keepassxc.KeePassXC", {capture = "block"})
rule("firefox:*:*Private Browsing*", {capture = false})
```

Such a window looks normal on the monitor, in the Overview and on a mirror. A picture of a monitor
(wlr-screencopy, ext-image-copy-capture) has something else in its place:

- `capture = false`: what is behind it, as if the window was not there. Its border and shadow are not there either.
- `capture = "block"`: black. Who sees the picture knows that a window is there, and how large it is.
  Its border and the colors of it stay visible.

The same holds for its popups and X11 menus, the popup of an input method, what is dragged out of it, and its last
picture while it fades out. The glass of a bar or a window beside it shows nothing of it in the picture. The monitor does
not change. If shale cannot draw what is behind a window, the window is black.
A capture of the window alone gets no picture, and one that runs ends when the window gets the rule.
A mirror is black as a whole in a recording while its source shows such a window.

- A dialog is a window of its own and needs a rule that matches it too.
- A title counts from the moment the program sets it, which can be after its first picture. The class has no such gap.
- X11 programs can read each other's windows through Xwayland. Shale does not see that.
- With `capture = false`, a window that is all behind the private one can stand still in a recording: programs do not draw
  while nobody sees them on the monitor.
- `shalec rule -a` takes any value, and one that is no boolean makes the window black. In Lua it is an error and the
  option is skipped, so run `shale --check-config` after an edit.
- The title and the app ID stay in the window list. A window of the event stream says `private`, so that a bar can leave
  its title out of the picture.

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
- A screenshot, a recording and a mirror show the larger picture. A [private window](#private-windows) stays black in it.
- A capture of a window does not have the zoom. To record without it, capture the window.
- The lock turns it off at once, and so does a monitor that is disabled or becomes a mirror.

## CRT underscan

`underscan.*` keeps the edges of an output free, for a monitor that does not show them. The values are logical pixels.
They can be for a monitor, not for a workspace, and a pair that is too large leaves one pixel.

```lua
local CRT = "Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000" -- `identity` in shalec watch --once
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
