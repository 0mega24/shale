> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Configuration and feature reference

This is the inventory of Shale's user-facing control surface as implemented in
the current source tree. It pulls together the Lua API, IPC commands, runtime
configuration keys, rules, events, that were previously
spread across `src/`, `docs/ipc.md`, the project roadmap (docs/roadmap.md), and the roadmap.

`docs/ipc.md` remains the normative wire contract. This document is a
discoverability reference: when it disagrees with the implementation, fix this
document; when the IPC implementation disagrees with `docs/ipc.md`, fix the
implementation or amend the protocol specification explicitly.

## Configuration layers and precedence

Shale has several distinct kinds of configuration. They do not all have the
same lifetime or precedence.

| Layer | Interface | Lifetime and ownership |
| --- | --- | --- |
| Runtime defaults | `src/config.c` and built-in bindings | Created on startup and recreated by `wm -r` |
| Startup fallback | built-in `init.lua` | Evaluated only when no user/system Lua config loads; not rerun by `wm -r` |
| Animation defaults | built-in named profiles | Created on startup and restored before each successful Lua profile apply |
| Persistent policy | `~/.config/shale/init.lua` | Evaluated at startup; Lua-owned state is staged and replaced by `SIGUSR1` reload; see TD-07 |
| Runtime configuration | `shalec config ...` | Immediate, IPC-owned, and preserved across Lua reload |
| Scoped configuration | `config_for()` or `config -m/-d` | Desktop → monitor → role → global lookup where a desktop context exists |
| Input devices | `input()` or `config -i` | Name → type → global lookup for each device |
| Window/layer rules | `rule()` or `shalec rule ...` | Override placement, state, flags, and effects for matching surfaces |
| Animation profiles | `profile()` | Named per-kind track definitions selected by config, rules, or layer namespace |
| Output profiles | `monitor()` or identity-targeted IPC | EDID-identity keyed; a changed field applies on reload, all of them on reconnect |
| Bindings | `bind()` or `wm --bind` | A reload replaces the ones that changed in the file; IPC-owned bindings survive it |
| Session policy | `autostart()`, `idle()`, `role()`, `group()` | Autostart runs once; idle, roles, and groups are rebuilt from Lua policy; IPC-owned roles and groups survive |

For effect and layout settings consumed in a desktop context, lookup is:

```text
desktop override -> monitor override -> monitor-role override -> global value
```

IPC exposes global, live-monitor, and live-desktop config. Lua additionally
supports role names and disconnected monitor identities through `config_for()`.
`xwayland.enabled` is global-only.

## Keyboard and input devices

Global `keyboard.rules`, `keyboard.model`, `keyboard.layout`, `keyboard.variant` and `keyboard.options` configure native keyboards. Empty strings inherit the corresponding XKB environment defaults. `keyboard.repeat_rate` defaults to 25 characters/second (0 disables client repeat), and `keyboard.repeat_delay_ms` defaults to 600 ms. Changes apply to connected devices and future hotplug; invalid XKB/repeat settings are refused and the prior value stays. Virtual keyboards retain their supplied keymaps. These settings control application repeat; compositor bindings retain their separate `bindings.repeat_*` settings.

The `input.*` settings apply to each connected device that has the option, and to one that comes later. An empty
value is the default of the device. `input()` sets them for one device or for one type of device:

```lua
config("input.natural_scroll", true)
input("type:touchpad", {tap_to_click = true, disable_while_typing = true, scroll_speed = 0.6})
input("Logitech G Pro", {accel_profile = "flat", natural_scroll = false})
```

The setting for the name wins over the one for the type, and that over the global one. The types are `keyboard`,
`pointer`, `touchpad`, `touch`, `tablet`, `tablet_pad` and `switch`; a pointer that knows taps is a `touchpad`.
`shalec query --devices` shows the name and the type of each device, and what is in effect. An option of `input()`
that the device does not have is in its `unsupported` list, and in the log once. Over IPC it is
`shalec config -i "type:touchpad" input.scroll_speed 0.6`. The tests have a touchpad and a mouse that are not real;
no real device has been tried. `input.tablet_output=""` uses the full layout; a connected output name maps tablet coordinates there. An unavailable name falls back to the layout and is resolved again on movement. It is for all tablets, not for `input()`.

`cursor.theme` and `cursor.size` reload the compositor cursor at once and show the default image until the focused client sets its cursor again; a cursor that the client hides stays hidden. Clients started after the change get `XCURSOR_THEME` and `XCURSOR_SIZE`; running clients keep their own cursor. An X11 window that sets no cursor of its own follows the change at once. The cursor of a transient seat (remote desktop) follows too, and keeps its shape.

`render.allow_tearing=false` is opt-in: when enabled, fullscreen application tearing hints may request an asynchronous DRM commit; unsupported attempts fall back to synchronized presentation. Fractional-scale protocol hints are supported, and an output takes a scale from 0.5 to 8, also a fraction. See the [protocol catalogue](wayland-protocols.md) for capability gates and exact validation limits, and [session integration](session-integration.md) for installed login/portal files.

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
| `input.tablet_output` | output name | empty | Map tablets to one output; empty uses the whole layout |
| `cursor.theme` | XCursor theme | empty | Compositor cursor theme, exported as `XCURSOR_THEME` to clients started later; empty uses the libxcursor default |
| `cursor.size` | integer px | `24` | Cursor size, 8 to 256, exported as `XCURSOR_SIZE` to clients started later |
| `render.allow_tearing` | boolean | `false` | Let fullscreen tearing hints request asynchronous commits |

## Lua configuration

### Load and reload behavior

Startup tries, in order:

1. `$XDG_CONFIG_HOME/shale/init.lua`, or `~/.config/shale/init.lua` when
   `XDG_CONFIG_HOME` is unset;
2. `/etc/xdg/shale/init.lua`;
3. the compiled-in minimal configuration in `src/config/lua_load.c`.

The script directory is added to `package.path` as `?.lua` and `?/init.lua`,
and the standard Lua libraries are open, so a configuration may use normal Lua
control flow and `require()` sibling modules. Evaluation is protected by
`lua_pcall`. An evaluation that runs longer than 2 s stops with a runtime error.

`SIGUSR1` reloads only the user path. It compares the file with what the last load applied, and applies
only what changed: a save without a change does nothing. A config key that `init.lua` no longer sets
returns to its built-in default. What was set over IPC stays, also for a key that the file sets, until its
line in the file changes. A restart drops it, and `wm -r` drops configs, rules and bindings, those of the file
too; the next reload sets the ones of the file again. `autostart()` runs only at startup: a new entry
in a reload does not run. The next section lists what a reload does to the live session.

An error costs only the item it is in. This is the same at startup and on a reload:

| Error | Result |
| --- | --- |
| Unknown key or field, bad value, bad `bind`, `rule`, `role`, `group` or `autostart` entry | That item is skipped, all others apply. In a table (`config{}`, `monitor`, `profile`, `rule` or `bind` options) only the bad field is skipped. |
| `keyboard.*` keymap settings that do not compile | The five keymap keys are skipped together. |
| `require()` of a module that does not load, or that raises an error while it loads | What the module set before the error is dropped. Reload: the last good text of the module runs in its place, so its live settings stay. Startup, or a module that never loaded: `require` returns a stand-in (see below). |
| An error in a function of a module that `init.lua` calls, such as `require("rules").setup()` | Startup: what the function set before the error stays, the call returns the stand-in, and `init.lua` goes on with its next line. Reload: the same as an error in `init.lua` itself. |
| Bad `idle` entry, or a failed module when no other file calls `idle` | The live idle list stays whole. At startup the good entries apply. |
| Outputs that the backend refuses | No output changes; names, desktops and all other settings apply. |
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
only the reason. The log and `shalec wm -d` (`config_errors`) show them until the
next load, and a reload sends one `config_reload_error` event with all of them. Both hold the first
32 errors and the count of all.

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
| `border_width`, `window_gap*`, `underscan.*`, `*_border_color`, `presel_feedback_*`, `borderless_monocle`, `gapless_monocle` | At once |
| `opacity.*`, `corner.radius`, `shadow.*`, `blur.*`, `dim_inactive.*` | At once |
| `config_for()` | At once, as the key itself |
| `cursor.*` | At once for the shale cursor and the X11 root. Running clients keep their own cursor |
| `keyboard.*` | At once, also for the clients. `keyboard.numlock` only for a keyboard that appears later |
| `input.*`, `input()` | At once for each device (not tested on hardware) |
| `monitor.primary` | At once |
| `mirror.<OUTPUT>` | At once; a dropped line ends the mirror |
| `monitor()` fields | At once. A dropped field or call goes back to what a new screen has: its preferred mode, scale 1, no rotation, a place next to the others, its connector as the name, on. A value that a command set since then stays, and so does the size of an output without a list of modes. A dark screen stays dark and gets a new mode when it wakes |
| `monitor()` `desktop` list | Nothing if the list is the same as before, so desktops that IPC added, renamed or removed stay so. A changed list applies at once (see below); a dropped one leaves the desktops |
| `rule()` `opacity`, `corner`, `blur*`, `dim_inactive`, `animation*` | At once, also over IPC |
| `rule()` `border` | At once, also over IPC; a tiled window keeps its place and its content gets the room of the border |
| `rule()` state, desktop, flags and the other options | Next window |
| `role()`, `group()` | At once. One changed line sets all roles and groups of the file again |
| `idle()` | At once. The idle time starts again, and a dimmed or dark screen lights up |
| `bind()`, `bindings.*` | Next key press. A changed or dropped bind ends the chain, the key table or the held repeat that uses it |
| `overview.*` | Next open; an open overview stays and takes new gaps and colors at once |
| `preview.max_fps` | At once |
| `split_ratio`, `floating.*`, `layout.min_window_*` | Next window or split; open windows keep their size |
| `scratch.*_ratio` | Next time a scratchpad is shown |
| `scratchpad.*` | Next spawn; a running scratchpad stays |
| `focus_follows_pointer`, `pointer_*`, `navigation.cross_monitor`, `move_step` | Next motion, press, drag or focus change |
| `animation.*`, `profile()` | Next animation; one that runs goes on with its old values |
| `idle.dim_color`, `idle.fade_duration_ms`, `idle.power_fade_duration_ms` | Next dim or power off (the last one from the code) |
| `render.allow_tearing`, `session.vt_switching` | Next frame or key press (from the code; not tested on hardware) |
| `xwayland.enabled` | At once for new programs; X11 programs that run stay |
| `autostart()` | Only at startup; a new entry does not run |

A changed `desktop` list replaces the desktops of that output, matched by name: a new name gets an empty desktop, and
a desktop that is not in the list goes, also one that IPC added. Its windows move to the desktop before it, or to the
first one in the list. The shown desktop stays; if it goes, the output shows the desktop that got its windows.
Desktops that an unplugged output left here stay. An output that is unplugged at the reload gets its new list when it
comes back.

What stays through a reload: windows with their tree, state, focus and stacking order, the focus history, marks
and preselections, scratchpads, an open overview, a window drag, a started key chain, a locked
key table, a held repeat, the elapsed idle time, and all that was set over IPC: configs, rules, binds, roles,
groups, and the scale, name and other settings of an output.

What a reload loses:

- the IPC value of a line that changed in the file; it does not come back when the line is dropped;
- that a command removed a rule, a role or a group of the file, when another `rule()`, or another `role()` or
  `group()`, changed.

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
`io.popen` returns an empty stream. `os.exit` is an error, because it would end the session. All other Lua code runs as usual, also code that writes files.

It cannot find an error that needs a real output: a mode that the monitor refuses, or a `config_for`
name that is no monitor, desktop or role. `shale.monitors()` returns an empty list.

### Global API

| API | Accepted form | Effect |
| --- | --- | --- |
| `bind` | `bind(combo, shell_command or function[, {repeat_delay_ms=N, repeat_interval_ms=N, repeats=false}])` | Adds a key binding that starts a shell command, or calls a [Lua function](#functions). Chords may use `;` one-shot or `:` locked chains, `@` release, and `~` replay prefixes. A repeat field left out inherits the global `bindings.repeat_*` value when the key fires; `repeats=false` (or `repeat_delay_ms=0`) disables repeat for this binding. A negative, non-integer or unknown option is skipped and the key still works. |
| `on` | `on(kind, function(new, old) ... end)` | Calls the function after each change of a `screen`, `workspace`, `section`, `window`, the `focus` or the `session`: [hooks](#hooks). |
| `plugin` | `plugin(name[, {option=value, ...}])` | Runs the folder `plugins/<name>` with the options: [plugins](#plugins). |
| `rule` | `rule(pattern, {key=value, ...})` | Adds a window/layer rule. String, number, and boolean values are accepted. |
| `config` | `config(key, value)` or `config({key=value, ...})` | Sets global configuration. Values may be strings, numbers, or booleans. |
| `config_for` | `config_for(scope, key, value)` | Sets a monitor, desktop, role, or EDID-identity scoped value. Names are those after the `monitor` and `role` calls of the same load: the old name of a renamed monitor is an error. |
| `input` | `input(device, {option=value, ...})` | Sets `input.*` settings, without the `input.` in the name, for one [input device](#keyboard-and-input-devices): its name, or `type:` and its type. |
| `profile` | `profile(name, definition)` | Creates or extends a named animation profile. |
| `monitor` | `monitor(identity, options)` | Declares a persistent EDID-keyed output/logical-monitor profile. |
| `role` | `role(name, options)` | Binds a logical role to a monitor identity and disconnect policy. |
| `group` | `group(name, {role=desktop, ...})` | Declares a multi-monitor workspace group. At most 32 members; a larger group is skipped. |
| `autostart` | `autostart(command)` or `autostart({command, ...})` | Stages shell commands to run once after compositor startup. |
| `idle` | `idle({{timeout_ms=N, action=STRING}, ...})` | Replaces ordered idle stages. `dim` fades to the dim color; `off` fades displays to black and powers them off until input resumes. Other strings spawn shell commands. |
| `shale.monitors` | `shale.monitors()` | Returns an array of connected monitor identity strings. |
| `shale.run` | `shale.run(word, ...)` | Runs a command of `shalec` inside shale and returns its answer as text. A refused command is a Lua error. A number that names a window is its `id`, as in the [event stream](stream.md#commands). Only in a [function](#functions). |
| `shale.get` | `shale.get(kind)` | Returns the objects of a kind as a table by `id`, or the one of `focus` and `session`. They are as at the end of the last change, so without what the running function did. Only in a function. |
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
| `config_for` key | 58 |
| `input` device and option, together | 113 |
| `monitor` identity and `name`, `role` `identity`, animation `curve` | 127 |
| `monitor` `mode` | 63 |
| `profile`, `role`, `group`, role, desktop and `fallback` names | 63 |
| `monitor` `desktop` list | 32 entries |
| `idle` stages | 16 entries |

### Functions

`bind` and `on` take a Lua function.

```lua
bind("super+Return", function()
    local gap = tonumber(shale.run("config", "window_gap"))
    shale.run("config", "window_gap", gap == 0 and 8 or 0)
end)
```

`shale.run` takes the words of `shalec`, one argument for each. The function runs inside shale, so shale stops for
everything else until it returns. These rules keep a mistake from costing the session:

- **Time:** a call that needs more than 100 ms of processor time ends with an error.
- **Errors:** an error ends only that call, and the repeat of a held key. The other functions go on. It is in the list of config errors (`wm -d`,
  and `config.errors` of the [event stream](stream.md)) until the next load.
- **Waiting:** what waits for a program or a pipe is an error in a call: `os.execute`, `io.popen`, `io.read`, and a file
  that is no plain file. `os.exit` too. `shale.spawn` starts a program.
- **Loading:** `bind`, `config` and the other calls of the table above, and a first `require` of a module, work only
  while the config loads.
- `ffi`, `jit` and `debug.sethook` are not there, also not in the load: they go around the time limit.

Known gap: the limit counts Lua steps, and one call of a string function is one step. A pattern with
more than one `.-` or `.*` on a long text can stop shale for seconds: `("a"):rep(1000):find(".-.-b")` takes 1.3 s, and
0.01 s on 200 characters, which is where shale cuts the texts of a hook. With three `.-` it takes 0.7 s there too, so
keep patterns simple.

All functions of one load share their variables, and a reload starts with new ones. A reload can not see whether a
function changed, so it always takes the new one, but a bind that a command put on the same keys stays. A `bind` with a
function that has a mistake in its keys or arguments is dropped until the file is right; one with a command keeps its
last value.

### Hooks

```lua
-- The music stops when the screen locks, and a video fills the screen from the start.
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
`old` is `nil` for a new object and `new` is `nil` for one that is gone. A field that is `null` in the stream is `nil`,
and a text ends after 200 bytes. All hooks of a kind get the same tables, so do not change them.

- **When:** after everything that belongs to the change is done. Several changes at once are one call for each object.
- **No loops:** what a hook changes calls no hook, not that one and no other. What an app does because of it does.
- **Start and reload:** what is there when the config loads calls no hook. A reload takes the old hooks away.
- **Time:** the 100 ms are for all calls of one hook after a change; the calls that are left do not run. A hook that is
  too slow three times in a row is off until the next load, with an error that says so.
- `shale --no-hooks` starts a session that calls none of them.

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

`contrib/plugins/smart_gaps` is an example: no gap around a window that is alone on its desktop. Copy the folder to
`plugins/` to use it. With Nix: `programs.shale.plugins.<name>` with `src`, `options` and `enable`.

### Structured Lua values

`monitor(identity, options)` accepts:

| Field | Type | Values |
| --- | --- | --- |
| `pos` | `{x, y}` | Integer layout coordinates |
| `mode` | string | `WIDTHxHEIGHT`, `WIDTHxHEIGHT@RATE` or `WIDTHxHEIGHT@RATEHz`; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `scale` | number | From 0.5 to 8, also a fraction such as 1.5 |
| `transform` | string | `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` |
| `enabled` | boolean | Physical output enabled state; the last enabled output is protected |
| `desktop` | string array | Desktops of the output, in this order |
| `name` | string | Stable logical output name |

`profile(name, definition)` recognizes the kinds `open`, `show`, `hide`,
`close`, and `geometry`. Each kind table may contain `duration_ms`,
`opacity_from`, `opacity_to`, `scale_from`, `offset_dx`, `offset_dy`, `curve`,
and `tracks = {"opacity", "scale", "offset"}`. A `curve` is `linear`, `ease-out` or
`cubic-bezier(x1,y1,x2,y2)` with x1 and x2 from 0 to 1.

The signature `profile(name, definition)` is frozen for v0.1 (decision
2026-12-08). The first argument is a profile name, not a kind: one call sets any
of the five kinds. The built-in profiles are `default`, `appear`, `slide-right`,
`slide-up`, `skippy`, and `none`. A call on a built-in name changes only the
kinds and fields it sets; a new name starts from `default`. Each load builds the
profile again from the built-in, so a field that `init.lua` no longer sets
returns to its built-in value. A reload without the call restores the built-in
profile and removes a Lua-only name.

`profile()` holds animation profiles only. Effects come from the `blur.*`, `shadow.*` and other effect keys,
`config_for()` and `rule()`.

`role(name, options)` requires `identity`; `policy` is `park` (default),
`collapse`, or `move_to_fallback`; `fallback` names another role. One role name
cannot name two identities: the second declaration is skipped. A name with a `:` is skipped too.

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
    desktop = {"1", "2", "3"}, name = "desk",
})
role("primary", {identity = "DEL:U2720Q:ABC123", policy = "park"})
group("work", {primary = "1"})

rule("firefox:*:*", {desktop = "2", follow = true})
bind("super+Return", common.terminal)
autostart({"waybar", "swaybg -i ~/wallpaper.png"})
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 600000, action = "swaylock -f"},
    {timeout_ms = 900000, action = "off"},
})
```

## Runtime configuration keys

Every key has a compiled default and a type in one schema (`src/config.c`). Lua `config()`,
`config_for()`, monitor profiles and IPC `config` check each write against it. A write with an
unknown key or a value that does not fit the type fails and changes nothing: in Lua the write is
reported and skipped, over IPC the command returns an error.

| Type | Accepted values |
|---|---|
| integer | decimal digits, 0 or more, in the 32-bit range, or empty. `border_width`, `window_gap` and `window_gap_inner` go up to 10000, `shadow.offset_x` and `shadow.offset_y` from -10000 to 10000. |
| number | a decimal number (no `nan`, `inf` or hex), or empty |
| boolean | `true`, `false`, `on`, `off`, `1`, `0`, or empty |
| color | `#RRGGBB` or `#RRGGBBAA` |
| text | any value |

An empty number or boolean makes the reader use its built-in fallback. Keys with a runtime name
part (`mirror.<output>`, `scratchpad.profile_<name>`, `animation.layer.<namespace>`) take text.
Ranges are still applied by the consumer through clamping.

### Tree, layout, navigation, and pointer

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `border_width` | integer px | `2` | Window and feedback border width; `0` hides the border |
| `underscan.top` | integer px | `0` | Top output inset, before panel reservations |
| `underscan.right` | integer px | `0` | Right output inset |
| `underscan.bottom` | integer px | `0` | Bottom output inset |
| `underscan.left` | integer px | `0` | Left output inset |
| `window_gap` | integer px | `0` | Outer edge gap |
| `window_gap_inner` | integer px | `0` | Total gap across a sibling split fence |
| `split_ratio` | number | `0.5` | Initial split ratio for newly created nodes |
| `borderless_monocle` | boolean | `true` | Remove borders in monocle |
| `gapless_monocle` | boolean | `true` | Remove outer gaps in monocle |
| `focused_border_color` | color | `#5CC4C4` | Focused window border |
| `normal_border_color` | color | `#2F4256` | Unfocused window border |
| `urgent_border_color` | color | `#E5533D` | Urgent window border |
| `presel_feedback_color` | color | `#5CC4C4` | Preselection outline/fill base |
| `presel_feedback_fill_alpha` | number | `0.12` | Preselection fill alpha |
| `presel_feedback_mode` | enum | `retile` | `retile` creates a live receptacle; `overlay` is visual-only |
| `floating.width_ratio` | number | `0.5` | Initial floating width; invalid ratios fall back to default |
| `floating.height_ratio` | number | `0.6` | Initial floating height; invalid ratios fall back to default |
| `layout.min_window_width` | integer px | `80` | Absolute minimum used by split feasibility |
| `layout.min_window_height` | integer px | `60` | Absolute minimum used by split feasibility |
| `layout.min_window_width_ratio` | number | `0.10` | Output-relative width floor |
| `layout.min_window_height_ratio` | number | `0.10` | Output-relative height floor |
| `navigation.cross_monitor` | boolean | `false` | Allow unqualified directional focus to cross outputs |
| `focus_follows_pointer` | boolean | `false` | The pointer gives keyboard focus to a window it enters |
| `pointer_follows_focus` | boolean | `false` | A keyboard focus change moves the pointer to the center of the focused window |
| `pointer_follows_monitor` | boolean | `false` | A monitor focus change moves the pointer to the center of that monitor |
| `pointer_modifier` | enum | `super` | `super`/`hyper`/`mod4`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod3` or `mod5` |
| `pointer_action1` | enum | `move` | Modifier + button 1: `move`, `resize_side`, `resize_corner`, or `focus`/`none` for a plain click |
| `pointer_action2` | enum | `resize_side` | Modifier + button 2, the same words |
| `pointer_action3` | enum | `resize_corner` | Modifier + button 3, the same words |
| `pointer_move_preview_color` | color | `#5CC4C4` | Tiled drag/drop preview color |
| `pointer_move_preview_fill_alpha` | number | `0.35` | Occupied-target preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_fill_alpha` | number | `0.14` | Empty-desktop preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_scale` | number | `0.72` | Empty target size, clamped to 0.1–1 |
| `pointer_move_preview_fade_duration_ms` | integer ms | `100` | Initial preview fade, clamped to 0–500 |
| `pointer_move_preview_duration_ms` | integer ms | `120` | Preview geometry transition, clamped to 0–500 |
| `move_step` | integer px | `20` | Distance `node -v DIR` moves a floating window |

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
| `blur.enabled` | boolean | `false` | Enable SceneFX backdrop blur |
| `blur.strength` | number | `-1` | `-1` means full/default; otherwise 0–10 mapped to 0–1 |
| `blur.exclude` | pattern list | empty | Comma/space separated `app_id=`, `class=`, `instance=`, or `title=` globs |
| `blur.xray` | boolean | `false` | Use optimized bottom-layer blur sampling |
| `blur.tiled_backdrop` | enum | `wallpaper` | `wallpaper`: tiled windows blur only the cached background, like SwayFX, so content changes never re-blur (neighbouring tiles no longer tint the outer edge of a window's blur). A tile that moves across others keeps to that too. `exact`: also sample neighbours within the kernel's reach, which keeps those windows on the per-frame live blur path |
| `blur.ignore_transparent` | boolean | `false` | Mask transparent client pixels out of blur |
| `blur.passes` | integer | `3` | Global SceneFX pass count, clamped to 0–10 |
| `blur.radius` | integer | `5` | Global SceneFX blur radius, clamped to 0–10 |
| `blur.noise` | number | `0.02` | Blur noise, clamped to 0–1 |
| `blur.brightness` | number | `0.9` | Blur brightness, clamped to 0–2 |
| `blur.contrast` | number | `0.9` | Blur contrast, clamped to 0–2 |
| `blur.saturation` | number | `1.1` | Blur saturation, clamped to 0–2 |
| `shadow.enabled` | boolean | `false` | Enable SceneFX window shadows |
| `shadow.blur_sigma` | number | `20` | Shadow blur sigma; negative becomes zero |
| `shadow.offset_x` | integer px | `0` | Horizontal shadow offset |
| `shadow.offset_y` | integer px | `0` | Vertical shadow offset |
| `shadow.color` | color | `#0000007F` | Shadow color and alpha |
| `dim_inactive.default` | number | `0.0` | Unfocused dim strength, clamped to 0–1 |
| `dim_inactive.unfocused_color` | color | `#000000FF` | Ordinary inactive overlay color |
| `dim_inactive.urgent_color` | color | `#900000FF` | Urgent inactive overlay color |
| `corner.radius` | integer px | `0` | Rounded-corner radius; `0` gives square corners |
| `animation.window_open` | integer ms | `0` | Legacy open duration extension |
| `animation.window_close` | integer ms | `0` | Legacy close duration extension |
| `animation.move` | integer ms | `0` | Legacy move duration extension |
| `animation.resize` | integer ms | `0` | Legacy resize duration extension |
| `animation.profile` | profile name | `default` | Default named animation profile |
| `animation.curve` | curve | empty | Global override: `linear`, `ease-out`, or cubic Bezier syntax |

Dynamic key `animation.layer.<namespace-glob>` selects a named animation
profile for matching layer-shell namespaces. It has no compiled entry because
the namespace suffix is user-defined.

The backend-wide blur grading keys (`passes`, `radius`, `noise`, `brightness`,
`contrast`, `saturation`) are global in practice. Per-window effect defaults
and animation selection are desktop/monitor/role scope-aware.

### Scratchpad, bindings, session, and idle

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `scratchpad.spawn_command` | shell command | `alacritty --class=shale-scratch` | Unnamed scratchpad spawn command |
| `scratchpad.default` | profile name | empty | Default named scratchpad profile |
| `scratch.width_ratio` | number | `0.5` | Centered scratchpad width ratio |
| `scratch.height_ratio` | number | `0.5` | Centered scratchpad height ratio |
| `bindings.chain_timeout_ms` | integer ms | `1000` | One-shot chain timeout |
| `bindings.repeat_delay_ms` | integer ms | `0` | Key-repeat initial delay; disabled by default, positive enables repeat globally |
| `bindings.repeat_interval_ms` | integer ms | `40` | Repeat interval; `0` disables repeat |
| `overview.mode` | enum | `expose` | Global per-monitor mosaic, centered `switch` filmstrip, `workspaces` carousel, or `activities` hybrid (workspace strip + mosaic); `workspaces` and `activities` are experimental |
| `overview.filter` | enum | `all-desktops` | `all-desktops`, `current-desktop`, or `current-app` |
| `overview.layout` | enum | `natural` | Spatially stable `natural` placement or common-scale packed `grid` |
| `overview.animation` | profile | `skippy` | Open, close, and geometry animation profile |
| `overview.blur` | boolean | `false` | SceneFX backdrop blur behind cards |
| `overview.focus_follows_mouse` | boolean | `true` | Hover changes the stable selection |
| `overview.switch_release_key` | keysym | `Super_L` | Release-to-commit key in switch mode |
| `overview.action` | IPC template | `node -f {}` | Action dispatched after selection; must contain `{}` |
| `overview.outer_gap` | integer px | `32` | Monitor-edge inset |
| `overview.inner_gap` | integer px | `20` | Gap between previews |
| `overview.section_gap` | integer px | `32` | Gap between desktop sections |
| `overview.section_label_height` | integer px | `0` | Reserved section-label space |
| `overview.min_preview_short_edge` | integer px | `48` | Preferred readability floor; falls back to 1px to keep every window visible |
| `overview.max_preview_scale` | number | `1.0` | Maximum preview scale; positive values cap upscaling |
| `overview.dim_color` | color | `#000000A0` | Backdrop spanning all connected monitors |
| `overview.selection_color` | color | `#5CC4C4FF` | Selected-card outline |
| `overview.selection_width` | integer px | `4` | Selected-card outline width, clamped to 1–32 |
| `overview.workspace_gap` | integer px | `20` | Gap between workspace miniatures |
| `overview.workspace_strip_height` | number | `0.30` | Fraction of each monitor reserved for its workspace strip |
| `overview.workspace_background_color` | color | `#20242bd9` | Workspace miniature background |
| `overview.activities_strip_height` | number | `0.16` | Fraction of each monitor reserved for the `activities` mode's workspace strip |
| `preview.max_fps` | integer | `30` | Frames per second of a hidden window whose card the Overview shows (1 to 1000). A recording of the window has no such limit |
| `session.vt_switching` | boolean | `true` | Permit compositor-handled VT switching |
| `xwayland.enabled` | boolean | `true` | Start/stop Xwayland; global-only |
| `monitor.primary` | monitor name | empty | Primary monitor by name, connector or `MAKE:MODEL:SERIAL`; empty or absent means the top-left monitor (position order). Mirrors are never primary |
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
scratchpad profile. Up to 16 named profiles are listed/managed by the current
scratchpad implementation.

## Rules

Patterns are fnmatch-style globs in `class`, `class:instance`, or
`class:instance:title` form. Missing parts and `*` match anything. For Wayland
clients, `class` maps to the app ID; Xwayland supplies class and instance.

| Option | Values | Effect |
| --- | --- | --- |
| `desktop` | selector | Initial desktop |
| `monitor` | selector | Initial monitor |
| `state` | `tiled`, `floating`, `fullscreen`, `scratch` | Initial management state; `floating` wins over a window that asks to open maximized |
| `layer` | `below`, `normal`, `above` | Stacking layer |
| `follow` | boolean | Follow routed window |
| `sticky`, `hidden`, `locked`, `marked`, `urgent`, `center` | boolean | Initial flags/placement behavior |
| `border` | boolean | Draw the border; without it the content takes its room. Open windows follow too |
| `focus` | boolean | Keyboard focus of an override-redirect X11 window |
| `opacity` | 0–1 | Per-window opacity override |
| `corner` | non-negative px | Corner-radius override |
| `blur` | boolean | Blur override |
| `blur_xray` | boolean, `auto` for a layer surface | Optimized blur override |
| `blur_ignore_transparent` | boolean | Transparent-pixel masking override |
| `dim_inactive` | 0–1 | Inactive dim override |
| `animation` | profile name | Per-window profile override |
| `animation_curve` | curve string | Per-window curve override |

Lua `rule()` reports and skips an option that is not in this table, a value that does not fit, and a
value with a space in it. `shalec rule -a` stores any token and ignores the ones it does not know. Rule changes are reapplied to already managed clients for effect
and animation fields.

## IPC command inventory

The transport is a mode-0600 Unix stream socket at
`$XDG_RUNTIME_DIR/shale-socket`. Requests are length-prefixed NUL-separated
argv; ordinary commands are one request per connection. `subscribe` keeps its
connection open. The protocol version is 2 and messages are capped at 1 MiB.

| Subject | Commands / flags |
| --- | --- |
| `node` | focus/activate; move to desktop/monitor/node; swap; flags; layer/state; preselection direction/ratio; split ratio; directional, drop-zone and chorded moves; floating move/resize; flip/equalize/balance/circulate; close/kill; insert receptacle; count-split |
| `desktop`, `workspace` | focus/activate; move to monitor; swap; layout; rename/remove/reset; add persistent void |
| `monitor` | focus; reset/add/reorder desktops; swap; rename; mode; scale; position; transform; enable/disable; primary; mirror |
| `group` | declare role; set missing-monitor policy/fallback; declare/activate group; reclaim/move role |
| `query` | nodes, desktops, monitors, tree, history, stack, windows, effects, performance; monitor/desktop/node scope; JSON modifier |
| `rule` | add, remove one/all, list |
| `config` | global get/set/reset; monitor- or desktop-scoped get/set |
| `wm` | dump state; soft/hard restart; quit; status; bind/unbind/list bindings |
| `scratchpad` | toggle, hide, hide focused, close, cycle, list profiles, promote, demote, move |
| `overview` | open, close, or toggle global Exposé, window-switcher, or workspace-carousel modes |
| `subscribe` | all or filtered events, terse or newline-delimited JSON |

For exact argument grammar and response schemas, use `docs/ipc.md` §5–§6.
The read-only JSON surfaces are:

- tree/subtree, focus history, and stacking order;
- all switchable windows;
- SceneFX/effect state;
- live performance counters;
- identity-bearing monitor objects;
- runtime state (config, rules, bindings, monitor desktop rings);
- newline-delimited event objects.

### Events

`subscribe` accepts the following 26 event filters. With no filters it receives
all events.

| Area | Events |
| --- | --- |
| Monitor | `monitor_connect`, `monitor_disconnect`, `monitor_focus`, `monitor_primary`, `monitor_geometry` |
| Desktop | `desktop_focus`, `desktop_layout` |
| Node | `node_add`, `node_remove`, `node_swap`, `node_transfer`, `node_focus`, `node_activate`, `node_presel`, `node_stack`, `node_geometry`, `node_state`, `node_flag` |
| Input/status | `pointer_action`, `report` |
| Configuration/session | `config_reload_error`, `idle_state` |
| Workspace roles | `role_park`, `role_collapse`, `role_move_to_fallback`, `role_restore` |

## Feature status and validation

The current inventory, debt, later-stage features and release gates live only in
`docs/roadmap.md`. This reference specifies available names and values;
`make docs-check` compares the names with the code.

Unknown keys and semantic value validation remain TD-06. Staging protects
syntax/runtime evaluation errors, but invalid binding application is not fully
atomic (TD-07). Read those items before relying on complete reload rollback.

## CRT underscan

`underscan.top`, `underscan.right`, `underscan.bottom`, and `underscan.left`
reserve space inside an output's edges. Values are logical pixels after output
scale and transform. They default to zero and resolve monitor → role → global;
desktop overrides do not apply. A negative value is an error, and
oversized pairs clamp to leave at least one pixel.

For a CRT, use its identity from `shalec query -M --json`:

```lua
local CRT = "Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000"
for _, edge in ipairs({"top", "right", "bottom", "left"}) do
    config_for(CRT, "underscan." .. edge, 40)
end
```

Tune a single edge live with `shalec config -m crt underscan.left 48`.
Set all four to zero to disable. Tiled and monocle layouts, maximized and
fullscreen windows, and layer-shell surfaces use the inset area. Existing
floating windows are fitted into it on reconfiguration; manually moving or
resizing a floating window remains possible. Fullscreen ignores panel
reservations but respects underscan. The physical output mode, cursor bounds,
and session-lock surface coverage remain unchanged. This reserves layout space;
it does not rescale the final framebuffer or implement driver underscan.

Monitor JSON includes `content_rectangle` in global logical coordinates, before
panel reservations. Quickshell uses its dimensions for drawers and its origin
for screenshot and recording coordinates. Session-lock surfaces still cover
the physical output for security.
