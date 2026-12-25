#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What shale promises about init.lua: what applies, what stays, and the exact error with its file and line.

A row of ITEMS is one bad line. A row of FILES is one load after the other. After each load comes the picture of the
config: all that is not as in an empty session. `shale --check-config` gives the same errors and starts nothing."""
import json
import os
import random
import re
import signal
import subprocess
import sys
import tempfile
from fnmatch import fnmatchcase
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Failed, Session  # noqa: E402

MONITOR = 'unknown:unknown:HEADLESS-1'  # "@" in the rows
HOME = Path(__file__).resolve().parents[2]

# The rest of the file: line 1 comes before the bad line, line 3 after it. AROUND is its picture.
BEFORE = 'long = ("a"):rep(600) config("border_width", 7) workspace("base", {"@"})'
AFTER = ('bind("super+z", "true") rule("foot", {state="floating"}) workspace("g", {"A:B:C"}) monitor("@", {scale=2}) '
         'idle({{timeout_ms=100000, action="dim"}})')
AROUND = 'border_width=7 z foot{state=floating} base[+] g[-] HEADLESS-1*2'
# The bad line --> its error, after init.lua:2 ==> what it still adds to the picture
ITEMS = r'''
bind("super+NotAKey", "true") --> bind('super+NotAKey'): unknown keysym 'NotAKey'
bind("super+c") --> bad argument #2 to 'bind' (command or function expected)
bind("super+c", "true", {no_such=1}) --> bind() has no option 'no_such' ==> c
bind("super+c", "true", {repeat_delay_ms=-1}) --> bind() option 'repeat_delay_ms' must be an integer of 0 or more ==> c
bind("super+c", "true", {label="Close it"}) config("no.key", 5) --> config: unknown config key 'no.key' ==> c/Close it
bind("super+c", "true", {label=5}) --> bind() option 'label' must be a text of 1 to 127 bytes ==> c
bind("super+c", "true", {label=long}) --> bind() option 'label' must be a text of 1 to 127 bytes ==> c
bind("super+c", "true", {while_locked=true}) config("no.key", 5) --> config: unknown config key 'no.key' ==> c/True
bind("super+c", "true", {while_locked=1}) --> bind() option 'while_locked' must be a boolean ==> c
bind("super+c;d", "true", {while_locked=true}) --> bind() option 'while_locked' is for one key with its modifiers, not for 'super+c;d' ==> c;d
bind("super+c:d", "true", {while_locked=true}) --> bind() option 'while_locked' is for one key with its modifiers, not for 'super+c:d' ==> c:d
bind("super+scroll_up", "true", {while_locked=true}) --> bind() option 'while_locked' is for one key with its modifiers, not for 'super+scroll_up' ==> scroll_up
bind("lid_close", "true", {while_locked=true}) --> bind() option 'while_locked' is for one key with its modifiers, not for 'lid_close' ==> lid_close
gesture("swipe:3:up", "true", {while_locked=true}) --> gesture() has no option 'while_locked' ==> swipe:3:up
gesture("swipe:3:up", "true", {label="Up"}) config("no.key", 5) --> config: unknown config key 'no.key' ==> swipe:3:up/Up
gesture("swipe:3:up", "true", {repeats=false}) --> gesture() has no option 'repeats' ==> swipe:3:up
pcall(os.exit) config("inner_gap", 4) --> os.exit would end the session ==> inner_gap=4
config("no_such.key", 5) --> config: unknown config key 'no_such.key'
config{["no_such.key"]=1, ["inner_gap"]=4} --> config: unknown config key 'no_such.key' ==> inner_gap=4
config("outer_gap", {}) --> config: outer_gap has an unsupported value type
config("monitor.primary", {"a", 1}) --> config: monitor.primary must be a list of names, without a ';'
config("monitor.primary", {"a;b"}) --> config: monitor.primary must be a list of names, without a ';'
config("monitor.primary", {x="a"}) --> config: monitor.primary must be a list of names
config("monitor.primary", {"a", ""}) --> config: invalid value 'a; ' for monitor.primary
config("border_width", "banana") --> config: invalid value 'banana' for border_width
config("border_width", "5px") --> config: invalid value '5px' for border_width
config("border_width", "99999999999") --> config: invalid value '99999999999' for border_width
config("border_width", -1) --> config: -1 for border_width is not from 0 to 10000
config("border_width", 10001) --> config: 10001 for border_width is not from 0 to 10000
config("border_width", 1e20) --> config: invalid value '1e+20' for border_width
config{border_width = "wide"} --> config: invalid value 'wide' for border_width
config("bindings.chain_timeout_ms", -5) --> config: -5 for bindings.chain_timeout_ms is not from 0 to 2147483647
config("move_step", 10001) --> config: 10001 for move_step is not from 0 to 10000
config("layout.min_window_width", 10001) --> config: 10001 for layout.min_window_width is not from 0 to 10000
config("shadow.offset_x", -10001) --> config: -10001 for shadow.offset_x is not from -10000 to 10000
config("keyboard.repeat_rate", 1001) --> config: 1001 for keyboard.repeat_rate is not from 0 to 1000
config("keyboard.layout", "nosuchlayout") --> keyboard settings are invalid (layout 'nosuchlayout')
config("input.accel_speed", 1.5) --> config: 1.5 for input.accel_speed is not from -1 to 1
config("input.accel_profile", "fast") --> config: invalid value 'fast' for input.accel_profile, not one of: adaptive flat
config("blur.tiled_backdrop", "wallpaper exact") --> config: invalid value 'wallpaper exact' for blur.tiled_backdrop, not one of: wallpaper exact
config("blur.enabled", "maybe") --> config: invalid value 'maybe' for blur.enabled
config("overview.style", "") --> config: invalid value '' for overview.style, not one of: workspaces windows switcher
config("overview.filter", "current") --> config: invalid value 'current' for overview.filter, not one of: all-workspaces current-workspace current-app
config("pointer.modifier", "mod2") --> config: invalid value 'mod2' for pointer.modifier, not one of: super hyper mod4 alt mod1 ctrl control shift mod3 mod5
config("pointer.left_drag", "resize") --> config: invalid value 'resize' for pointer.left_drag, not one of: move resize_side resize_corner focus none
config("pointer.middle_drag", "moves") --> config: invalid value 'moves' for pointer.middle_drag, not one of: move resize_side resize_corner focus none
config("pointer.right_drag", "close") --> config: invalid value 'close' for pointer.right_drag, not one of: move resize_side resize_corner focus none
config("split_ratio", 0/0) --> config: invalid value 'nan' for split_ratio
config("split_ratio", 1/0) --> config: invalid value 'inf' for split_ratio
config("split_ratio", "0.5x") --> config: invalid value '0.5x' for split_ratio
config("focused_border_color", "#12345") --> config: invalid value '#12345' for focused_border_color
config("focused_border_color", "#12345G") --> config: invalid value '#12345G' for focused_border_color
config("focused_border_color", "red") --> config: invalid value 'red' for focused_border_color
config("focused_border_color", "") --> config: invalid value '' for focused_border_color
config("focused_border_color", "45deg") --> config: invalid value '45deg' for focused_border_color
config("focused_border_color", "#112233,") --> config: invalid value '#112233,' for focused_border_color
config("focused_border_color", "#112233,#12345") --> config: invalid value '#112233,#12345' for focused_border_color
config("focused_border_color", "#112233,45deg,#445566") --> config: invalid value '#112233,45deg,#445566' for focused_border_color
config("focused_border_color", "#112233,#445566,361deg") --> config: invalid value '#112233,#445566,361deg' for focused_border_color
config("focused_border_color", "#112233,#445566,45") --> config: invalid value '#112233,#445566,45' for focused_border_color
config("unfocused_border_color", ("#112233,"):rep(8) .. "#112233") --> config: invalid value '#112233,#112233,#112233,#112233,#112233,#112233,#112233,#112233,#112233' for unfocused_border_color
config("sticky_border_color", "#112233,#445566") --> config: invalid value '#112233,#445566' for sticky_border_color
config("border.fade_ms", 10001) --> config: 10001 for border.fade_ms is not from 0 to 10000
config("border.turn_ms", 600001) --> config: 600001 for border.turn_ms is not from 0 to 600000
config("zoom.curve", "bogus") --> config: invalid value 'bogus' for zoom.curve
config{[5]=1} --> config: keys must be strings
config_for("DEL:U2720Q:ABC123", "xwayland.enabled", true) --> config: xwayland.enabled is only for all of shale
config_for("DEL:U2720Q:ABC123", "zoom.max", 2) --> config: zoom.max is only for all of shale
config_for("base", "mirror.DP-1", "primary") --> config: mirror.DP-1 is only for all of shale
idle({5}) --> idle(): stages must be tables
idle({{timeout_ms=5}}) --> idle(): stage without an action
idle({{timeout_ms=5, action="dim", power="ac"}}) --> idle(): power must be 'battery' or 'plugged_in', not 'ac'
idle({{timeout_ms=5, action="dim", power=1}}) --> idle(): power must be 'battery' or 'plugged_in', not '1'
monitor("G:H:I", {mode="wide"}) --> monitor('G:H:I', ...): invalid mode 'wide'
rule("x", {[1]=true}) --> rule('x', ...): option keys must be strings ==> x{}
config_for("", "outer_gap", 1) --> config_for scope is empty
config_for("DEL:U2720Q:ABC123", "no_such.key", 5) --> config: unknown config key 'no_such.key'
config_for("DEL:U2720Q:ABC123", "border_width", "wide") --> config: invalid value 'wide' for border_width
input("type:mouse", {natural_scroll = true}) --> input('type:mouse', ...): invalid value 'mouse' for type, not one of: keyboard pointer touchpad touch tablet tablet_pad switch
input("A: B Touchpad", {tablet_monitor = "DP-1"}) --> input('A: B Touchpad', ...): 'input.tablet_monitor' is not a setting of one device
input("A: B Touchpad", {scroll_speed = 101}) --> input('A: B Touchpad', ...): 101 for input.scroll_speed is not from 0 to 100
input("", {natural_scroll = true}) --> input(): the device name is empty
rule("x") --> bad argument #2 to 'rule' (table expected, got no value)
rule("x", {title={}}) --> rule('x', ...): option 'title' has an unsupported value type ==> x{}
rule("x", {desktop="2", sticky=true}) --> rule('x', ...): no option 'desktop' ==> x{sticky=true}
rule("x", {state="floaty"}) --> rule('x', ...): invalid value 'floaty' for state, not one of: tiled floating fullscreen maximized scratchpad ==> x{}
rule("x", {level="top"}) --> rule('x', ...): invalid value 'top' for level, not one of: below normal above ==> x{}
rule("x", {sticky="maybe"}) --> rule('x', ...): invalid value 'maybe' for sticky ==> x{}
rule("x", {private=true}) --> rule('x', ...): invalid value 'true' for private, not one of: false hide black ==> x{}
rule("x", {private="black"}) --> ==> x{private=black}
rule("x", {opacity="half"}) --> rule('x', ...): invalid value 'half' for opacity ==> x{}
rule("x", {focused_border_color="#112233, #445566"}) --> rule('x', ...): option 'focused_border_color' has a space in its value ==> x{}
rule("x", {focused_border_color="#112233,#445566,45deg"}) --> ==> x{focused_border_color=#112233,#445566,45deg}
rule("x", {focused_border_color=""}) --> rule('x', ...): invalid value '' for focused_border_color ==> x{}
rule("x", {marked_border_color=""}) --> ==> x{marked_border_color=}
rule("x", {corner=-1}) --> rule('x', ...): -1 for corner is not from 0 to 2147483647 ==> x{}
rule("x", {center=true, sticky=true}) --> rule('x', ...): no option 'center' ==> x{sticky=true}
rule("x", {workspace="two words"}) --> rule('x', ...): option 'workspace' has a space in its value ==> x{}
rule("x", {size="800"}) --> rule('x', ...): invalid value '800' for size ==> x{}
rule("x", {size="800x"}) --> rule('x', ...): invalid value '800x' for size ==> x{}
rule("x", {size="0x600"}) --> rule('x', ...): invalid value '0x600' for size ==> x{}
rule("x", {size="101%x5"}) --> rule('x', ...): invalid value '101%x5' for size ==> x{}
rule("x", {size="800x600px"}) --> rule('x', ...): invalid value '800x600px' for size ==> x{}
rule("x", {position="20"}) --> rule('x', ...): invalid value '20' for position: a place such as 50%,50% or 20,-40 ==> x{}
rule("x", {position="20x40"}) --> rule('x', ...): invalid value '20x40' for position: a place such as 50%,50% or 20,-40 ==> x{}
rule("x", {position="-5%,0"}) --> rule('x', ...): invalid value '-5%,0' for position: a place such as 50%,50% or 20,-40 ==> x{}
rule("x", {idle_inhibit=true}) --> rule('x', ...): invalid value 'true' for idle_inhibit, not one of: off visible focus fullscreen ==> x{}
rule("x", {activation="on"}) --> rule('x', ...): invalid value 'on' for activation, not one of: focus urgent off ==> x{}
monitor("G:H:I", {hdr=true, scale=1}) --> monitor('G:H:I', ...): no field 'hdr'
monitor("G:H:I", {vrr="fullscreen"}) -->
monitor("G:H:I", {vrr="yes"}) --> monitor('G:H:I', ...): vrr must be off, on or fullscreen, not 'yes'
monitor("G:H:I", {mode=1920}) --> monitor('G:H:I', ...): mode must be a string
monitor("G:H:I", {position={1}}) --> monitor('G:H:I', ...): position y must be a number from -1000000 to 1000000
monitor("G:H:I", {scale=9}) --> monitor('G:H:I', ...): scale must be from 0.5 to 8
monitor("G:H:I", {scale=0.25}) --> monitor('G:H:I', ...): scale must be from 0.5 to 8
monitor("G:H:I", {transform="45"}) --> monitor('G:H:I', ...): invalid transform '45'
monitor("G:H:I", {enabled="false"}) --> monitor('G:H:I', ...): enabled must be a boolean
monitor("G:H:I", {desktop={"1"}}) --> monitor('G:H:I', ...): no field 'desktop'
workspace("base", {"@", "any"}) --> workspace('base', ...): two subspaces start with @
workspace("x", {"a"}, {"a", "b"}) --> workspace('x', ...): two subspaces start with a
workspace("x", each("external"), each("external", "a")) --> workspace('x', ...): two subspaces start with each()
workspace("x") --> workspace('x', ...): needs 1 to 16 lists of monitors
workspace() --> bad argument #1 to 'workspace' (string expected, got no value)
workspace("", {"a"}) --> workspace('', ...): the name is empty, or has a ':' or '/'
workspace("a:b", {"a"}) --> workspace('a:b', ...): the name is empty, or has a ':' or '/'
workspace("a/b", {"a"}) --> workspace('a/b', ...): the name is empty, or has a ':' or '/'
workspace("x", "a") --> workspace('x', ...): a subspace must be a list of monitors
workspace("x", {"b"}, "a") --> workspace('x', ...): a subspace must be a list of monitors
workspace("x", {first="a"}) --> workspace('x', ...): a subspace must be a list of monitors
workspace("x", {}) --> workspace('x', ...): a subspace needs a monitor
workspace("x", {"a", "b", "c", "d", "e"}) --> workspace('x', ...): a subspace has more than 4 monitors
workspace("x", {{"a"}}) --> workspace('x', ...): a monitor must be a name
workspace("x", {1}) --> workspace('x', ...): a monitor must be a name
workspace("x", {""}) --> workspace('x', ...): a monitor must be a name
workspace("x", {"a", "a"}) --> workspace('x', ...): a subspace has 'a' twice
workspace("x", each("internal")) --> workspace('x', ...): each() takes "external" first
workspace("x", each()) --> workspace('x', ...): each() takes "external" first
workspace("x", each(nil, "a")) --> workspace('x', ...): each() takes "external" first
workspace("x", each("external", {"a"})) --> workspace('x', ...): a monitor must be a name
workspace(5, {"G:H:I", "b", "c", "any"}) --> ==> 5[+]
workspace("two", {"G:H:I"}, {"DP-1", "@"}) --> ==> two[+-]
workspace("x", {"@"}, each("external", "@")) --> ==> x[+]
monitor("@", {position={0, 1000001}}) --> monitor('@', ...): position y must be a number from -1000000 to 1000000
config("animation.profile", "no_such") --> animation.profile: no animation 'no_such'
config_for("base", "animation.profile", "no_such") --> animation.profile: no animation 'no_such'
rule("x", {animation="no_such", opacity=0.5}) --> rule('x', ...): no animation 'no_such' ==> x{opacity=0.5}
animation("x", {no_kind={}}) --> animation('x', ...): no kind 'no_kind'
animation("x", {open={duration=5}}) --> animation('x', ...) open: no field 'duration'
animation("x", {open={duration_ms="long"}}) --> animation('x', ...) open: duration_ms must be a number from 0 to 2147483647
animation("x", {open={offset_dx=10001}}) --> animation('x', ...) open: offset_dx must be a number from -10000 to 10000
animation("x", {open={curve="cubic-bezier(9,0,1,1)"}}) --> animation('x', ...) open: invalid curve 'cubic-bezier(9,0,1,1)'
animation("x", {open={tracks={"no_track"}}}) --> animation('x', ...) open: no track 'no_track'
autostart({{}, "true"}) --> autostart(): commands must be strings
autostart({cmd="foo"}) --> autostart(): commands must be a list
idle({timeout_ms=5, action="dim"}) --> idle(): stages must be a list of tables
require("gone") --> module 'gone' not found:*
require("raises") --> raises.lua:2: broken module
require("no_lua") --> error loading module 'no_lua' from file 'no_lua.lua':  no_lua.lua:2: '=' expected near 'is'
pcall(require, "raises") pcall(require, "gone") --> raises.lua:2: broken module
pcall(config, "no_such.key", 1) pcall(require, "gone") -->
pcall(rule, "x", {a=long}) -->
pcall(rule, long, {state="floating"}) -->
pcall(workspace, "x", {long}) -->
pcall(workspace, long, {"any"}) -->
pcall(bind, long:sub(1, 300), "foot") -->
pcall(bind, "super+y", long) -->
pcall(config, "scratchpad.default", long) -->
pcall(autostart, long) -->
pcall(idle, {{timeout_ms=5, action=long}}) -->
'''
MODULES = {'raises': 'local ok = 1\nerror("broken module")', 'no_lua': '\nthis is not lua'}

# The same with a module that is gone: what shale gets of it is an empty value. The items on line 2 were good before.
STAND_IN_LIVE = ('config("border_width", 5) rule("foot", {corner=5}) monitor("@", {scale=2}) workspace("g", {"A:B:C"}) '
                 'animation("p", {open={duration_ms=5}}) input("Pad", {scroll_speed=5})')
STAND_IN = r"""
for _ in pairs(s.list) do error("x") end s.a.b(1).c = 2 assert(#s == 0) -->
for _ in s.each() do error("x") end -->
bind("super+" .. s.key .. "x", "true") --> bind(): uses a module that did not load
bind("super+c", "true", s) --> bind(): uses a module that did not load
idle(s) --> idle(): uses a module that did not load
idle({s}) --> idle(): timeout_ms must be a number from 0 to 2147483647
idle({{timeout_ms=s.min * 60, action="dim"}}) --> idle(): timeout_ms must be a number from 0 to 2147483647
config(s) --> config(): uses a module that did not load
config{border_width=s.width} --> config: border_width has an unsupported value type ==> border_width=5
config_for("A:B:C", s) --> config_for(): uses a module that did not load
input("Pad", s) --> input(): uses a module that did not load ==> device:Pad:input.scroll_speed=5
rule("foot", s) --> rule(): uses a module that did not load ==> foot{corner=5}
rule("foot", {corner=s.corner}) --> rule('foot', ...): option 'corner' has an unsupported value type ==> foot{corner=5}
monitor("@", s) --> monitor(): uses a module that did not load ==> HEADLESS-1*2
monitor("@", {scale=s.scale}) --> monitor('@', ...): scale must be a number ==> HEADLESS-1*2
animation("p", s) --> animation(): uses a module that did not load
animation("p", {open=s.open}) --> animation('p', ...): open must be a table
animation("p", {open={tracks=s.tracks}}) --> animation('p', ...) open: tracks come from a module that did not load
workspace("g", s) --> workspace(): uses a module that did not load ==> g[+]
workspace("g", {s.desk}) --> workspace('g', ...): a monitor must be a name ==> g[+]
autostart(s) --> autostart(): uses a module that did not load
autostart({s}) --> autostart(): commands must be strings
"""

# A file that init.lua reads. The file ;; init.lua --> the errors. d is dofile, t the path of the file, f() binds super+f:
# the fallback of the config runs. raises: the error ends init.lua too, so nothing of it applies.
READ = r"""
return 1 ;; assert(pcall(d, t)) f() -->
 ;; if not pcall(d, t) then f() end -->
not lua ;; if not pcall(d, t) then f() end --> init.lua:3: theme.lua:1: unexpected symbol near 'not'
\nerror("boom") ;; if not pcall(d, t) then f() end --> init.lua:3: theme.lua:2: boom
error({}) ;; if not pcall(d, t) then f() end --> init.lua:3: theme.lua: unknown Lua error
error("boom") ;; if not pcall(function() d(t) end) then f() end --> init.lua:3: theme.lua:1: boom
error("boom") ;; pcall(d, t) f() pcall(d, t) --> init.lua:3: theme.lua:1: boom
error("boom") ;; f() d(t) --> init.lua:3: theme.lua:1: boom ==> raises
error("boom") ;; require("m").setup() f() --> m.lua:1: theme.lua:1: boom
error("boom") ;; if not pcall(d, t:gsub("theme", "../out")) then f() end -->
 ;; if not pcall(require, "theme") then f() end -->
require("theme") ;; if not pcall(require, "theme") then f() end -->
not lua ;; if not pcall(require, "theme") then f() end --> init.lua:3: error loading module 'theme' from file 'theme.lua':  theme.lua:1: unexpected symbol near 'not'
error("boom") ;; if not pcall(require, "theme") then f() end --> init.lua:3: theme.lua:1: boom
error({}) ;; if not pcall(require, "theme") then f() end --> init.lua:3: theme: unknown Lua error
error("boom") ;; pcall(require, "theme") f() pcall(require, "theme") --> init.lua:3: theme.lua:1: boom
local ok, e = pcall(require, "gone") error(e) ;; if not pcall(require, "theme") then f() end --> init.lua:3: theme.lua:1: module 'gone' not found:*
if require("bad").n > 3 then end ;; if not pcall(require, "theme") then f() end --> theme.lua:1: bad.lua:1: bad
if require("bad").n > 3 then end ;; require("bad") if not pcall(require, "theme") then f() end --> init.lua:3: bad.lua:1: bad
error("size " .. (n or 1)) ;; pcall(d, t) n = 12 pcall(d, t) f() --> init.lua:3: theme.lua:1: size 1 && init.lua:3: theme.lua:1: size 12
error("", 0) ;; pcall(d, t) f() error("other") --> init.lua:3:  && init.lua:3: other ==> raises
error("a", 0) ;; pcall(d, t) config("no_such.a", 1) f() --> init.lua:3: a && init.lua:3: config: unknown config key 'no_such.a'
error("boom") ;; local _, e = xpcall(function() d(t) end, debug.traceback) f() error(e, 0) --> init.lua:3: theme.lua:1: boom ==> raises
error({}) ;; local _, e = pcall(d, t) f() error(e) --> init.lua:3: theme.lua: unknown Lua error ==> raises
error("boom") ;; local _, e = pcall(d, t) pcall(require, "bad") f() error(e) --> init.lua:3: theme.lua:1: boom && init.lua:3: bad.lua:1: bad ==> raises
"""

# A text of n fill characters: with this many the line loads, with one more it is an error.
LIMITS = [
    ('bind("super+q", s)', 'a', 255), ('bind(s .. "a", "true")', '~', 254), ('rule(s, {state="floating"})', 'a', 255),
    ('rule("x", {workspace=s})', 'a', 501), ('config("scratchpad.default", s)', 'a', 255),
    ('config{["scratchpad.default"] = s}', 'a', 255), ('config("animation.layer." .. s, "none")', 'a', 111),
    ('config_for("A:B:" .. s, "border_width", 1)', 'a', 251), 
    ('animation(s, {})', 'a', 63), ('animation("p", {open={curve=s .. "linear"}})', ' ', 121),
    ('monitor("A:B:" .. s, {scale=1})', 'a', 251), ('monitor("A:B:C", {mode="1920x1080@60." .. s})', '0', 50),
    ('monitor("A:B:C", {name=s})', 'a', 63), ('workspace(s, {"any"})', 'a', 63), ('workspace("w", {"A:B:" .. s})', 'a', 251),
    ('autostart(s)', 'a', 511), ('idle({{timeout_ms=100000, action=s}})', 'a', 255),
    ('local t = {} for i = 1, n do t[i] = {"s" .. i} end workspace("w", unpack(t))', '', 16),
    ('local t = {} for i = 1, n do t[i] = {timeout_ms=100000, action="x"} end idle(t)', '', 16),
]

# A step is the files with their errors and the picture, 'start' for a new start with them, $ and a command, ! and a signal
# (HUP takes the monitor away, USR2 brings it back) or = and the picture.
A = 'bind("super+a", "true") '
OPT = '''bind("super+1", "true")
return {cmd = "good"}'''
OPTIONAL = '''local ok, m = pcall(require, "opt")
assert(not pcall(require, "gone"))
bind("super+2", ok and m.cmd or "fallback")'''
KEPT = 'border_width=3 a w[+]'
NO_DESK = "init.lua:2: config_for('desk', ...): no such monitor or workspace"
FILES = [
    ('what a file sets', [
        ({'init': A + '''rule("Alacritty", {state="floating", opacity="0.9"}) config("border_width", "9")
          config{outer_gap = 12, split_ratio = 0.4, ["overview.style"] = "switcher", ["pointer.right_drag"] = "none"}
          config("focused_border_color", "#11223344") config("unfocused_border_color", "#aabbcc") config("keyboard.layout", "")
          config("animation.layer.dunst", "slide-right") config("mirror.DEL:U2720Q:ABC123", "primary")
          config("input.accel_speed", -0) config("shadow.offset_x", -4) config_for("@", "outer_gap", 6)
          monitor("@", {scale=2, transform="flipped-90", name="desk", position={10, 20}}) 
          monitor("G:H:I", {enabled=false, mode="1920x1080@59.94"})
          workspace("mail", {"desk"}, {"AUO:B140HAN:0", "desk"}) workspace("web", {"AUO:B140HAN:0"})'''}, '',
         'border_width=9 input.accel_speed=-0 outer_gap=12 split_ratio=0.4 focused_border_color=#11223344 '
         'unfocused_border_color=#aabbcc shadow.offset_x=-4 overview.style=switcher pointer.right_drag=none '
         'animation.layer.dunst=slide-right mirror.DEL:U2720Q:ABC123=primary desk:outer_gap=6 a '
         'Alacritty{opacity=0.9 state=floating} mail[++] web[-] desk*2~flipped-90@10,20')]),
    ('what the file no longer has goes, what a command set stays', [
        (A + 'bind("super+b", "true") config("border_width", 7) workspace("w", {"A:B:C"})', '', 'border_width=7 a b w[+]'),
        '$ wm --bind super+z -- live', '$ config outer_gap 5', '$ rule -a mine state=floating',
        (A, '', 'outer_gap=5 z=live a mine{state=floating}'),
        ('', '', 'outer_gap=5 builtin z=live mine{state=floating}')]),
    ('workspaces are in the order of their lines', [
        ('workspace("a", {"@"}) workspace("b", {"@"})', '', 'builtin a[+] b[+]'),
        # d has no monitor here and is there; each() has no other monitor yet, so e is not
        ('workspace("b", {"@"}) workspace("c", {"A:B:C"}, {"@"}) workspace("d", {"A:B:C"}) workspace("e", each("external")) '
         'workspace("a", {"@"})', '', 'builtin b[+] c[+-] d[-] a[+]')]),
    ('an animation can stand below what names it', [
        ('config("animation.layer.dunst", "mine") rule("x", {animation="mine"}) animation("mine", {})', '', 'animation.layer.dunst=mine builtin x{animation=mine}')]),
    ('an error that ends the file', [
        (A + 'config("border_width", 3) workspace("w", {"A:B:C"})', '', KEPT),
        ('config("border_width", 77) bind("super+c", "true")\nerror("boom")', 'init.lua:2: boom', KEPT),
        ('config("border_width", 77) bind("super+c" -- no end',
         "init.lua:2: ')' expected (to close '(' at line 1) near '<eof>'", KEPT),
        ({'init': 'config("border_width", 77)\nrequire("m").setup()', 'm': 'return {setup = function() error("boom") end}'},
         'm.lua:1: boom', KEPT),
        ('local function f() return 1 + f() end\nf()', 'stack overflow', KEPT),
        ('config("border_width", 77)\nwhile true do pcall(function() while true do end end) end',
         'init.lua:2: config evaluation exceeded 2 s', KEPT)]),
    ('no file', [({}, '', 'builtin')]),
    ('a skipped item keeps what it had', [
        ('''bind("super+a", "live", {repeat_delay_ms=70}) bind("super+b", "live", {repeat_delay_ms=80})
rule("foot", {state="floating", opacity=0.5}) rule("mpv", {opacity=0.4}) rule("vlc", {opacity=0.6}) rule("*", {opacity=0.3})
config{border_width=7, ["keyboard.layout"]="ru", ["keyboard.variant"]="phonetic"} config_for("@", "border_width", 8)
monitor("@", {scale=2, transform="90"}) workspace("w", {"D:E:F"}) input("Pad: B", {scroll_speed=3})''', '',
         'border_width=7 keyboard.layout=ru keyboard.variant=phonetic device:Pad: B:input.scroll_speed=3 HEADLESS-1:border_width=8 a=live/70 b=live/80 '
         'foot{opacity=0.5 state=floating} mpv{opacity=0.4} vlc{opacity=0.6} *{opacity=0.3} w[+] HEADLESS-1*2~90'),
        ('''local long = ("a"):rep(600)
bind("super+a", long)
bind("super+b", "new", {repeat_delay_ms="x"})
rule("foot", {state="tiled", opacity="half"})
rule("mpv", {workspace=long})
rule("vlc", {workspace=long}) rule("*", {opacity=0.2})
config{border_width="x", outer_gap=3, ["keyboard.layout"]="nosuchlayout"}
config_for("@", "border_width", "x")
monitor("@", {scale=99, transform="180"})
workspace("w", {5})
input("Pad: B", {scroll_speed="x"})''', ' && '.join([
            'init.lua:2: bind command is longer than 255 bytes',
            "init.lua:3: bind() option 'repeat_delay_ms' must be an integer of 0 or more",
            "init.lua:4: rule('foot', ...): invalid value 'half' for opacity",
            'init.lua:5: rule options are longer than 511 bytes',
            'init.lua:6: rule options are longer than 511 bytes',
            "init.lua:7: config: invalid value 'x' for border_width",
            "init.lua:8: config: invalid value 'x' for border_width",
            "init.lua:9: monitor('@', ...): scale must be from 0.5 to 8",
            "init.lua:10: workspace('w', ...): a monitor must be a name",
            "init.lua:11: input('Pad: B', ...): invalid value 'x' for input.scroll_speed",
            "init.lua:7: keyboard settings are invalid (layout 'nosuchlayout')"]),
         'border_width=7 keyboard.layout=ru keyboard.variant=phonetic outer_gap=3 device:Pad: B:input.scroll_speed=3 HEADLESS-1:border_width=8 b=new/80 a=live/70 '
         'foot{opacity=0.5 state=tiled} mpv{opacity=0.4} vlc{opacity=0.6} *{opacity=0.2} w[+] HEADLESS-1*2~180')]),
    ('a whole keyboard, in any order', [
        '$ config keyboard.layout ru', '$ config keyboard.variant phonetic',
        (A + 'config("keyboard.layout", "fr") config("keyboard.variant", "")', '', 'keyboard.layout=fr a')]),
    # each starts with a[+] b[+-] c[+]
    ] + [(f'a refused workspace() keeps its subspaces and its place: {text or "a file that is refused"}', [
        ('workspace("a", {"@"}) workspace("b", {"@"}, {"A:B:C"}) workspace("c", {"@"})', '', 'builtin a[+] b[+-] c[+]'),
        (text or 'workspace("a", {"@"}', '*' if text else "init.lua:2: ')' expected (to close '(' at line 1) near '<eof>'", f'builtin {after}')]) for text, after in (
            ('workspace("a", {"@"}) workspace("b", {5}) workspace("c", {"@"})', 'a[+] b[+-] c[+]'),
            ('workspace("c", {"@"}) workspace("b", {5})', 'b[+-] c[+]'), ('workspace("new", {"@"}) workspace("b", {5})', 'b[+-] new[+]'),
            ('workspace("b", {5}) workspace("b", {"D:E:F"})', 'b[+]'), ('workspace("new", {5}) workspace("b", {"D:E:F"})', 'b[+]'),
            ('', 'a[+] b[+-] c[+]'))] + [
    ('a name that comes later in the file', [
        (A + 'config_for("later", "outer_gap", 5) workspace("later", {"@"})', '', 'later:outer_gap=5 a later[+]'),
        (A + 'config_for("later", "outer_gap", 5) monitor("@", {name="later"})', '', 'later:outer_gap=5 a later')]),
    ('a setting of a monitor is none of a workspace', [
        (A + 'workspace("later", {"@"}) config_for("@", "tilt", 1)\nconfig_for("later", "tilt", 2)',
         "init.lua:2: config_for('later', ...): tilt is for a monitor and not for a workspace", 'a later[+]')]),
    ('config_for and the name of a monitor', [
        (A + 'monitor("@", {name="desk"}) config_for("desk", "outer_gap", 5)', '', 'desk:outer_gap=5 a desk'),
        (A + 'monitor("@", {name=("m"):rep(63)}) config_for(("m"):rep(63), "border_width", 6)\nconfig_for("desk", "outer_gap", 5)',
         NO_DESK, f'{"m" * 63}:border_width=6 a {"m" * 63}'),
        (A + 'monitor("@", {name="desk"})', '', 'a desk'),
        (A + 'monitor("@", {name="new"})\nconfig_for("desk", "outer_gap", "bad")',
         "init.lua:2: config: invalid value 'bad' for outer_gap", 'a new'),
        (A + 'monitor("@", {name="desk"})', '', 'a desk'), '!HUP',
        (A + 'monitor("@", {name="new"})\nconfig_for("desk", "outer_gap", 5)', NO_DESK),
        '!USR2', '= a new',
        (A + 'monitor("@", {name="desk"}) monitor("@", {name="new"})\nconfig_for("desk", "outer_gap", 5)', NO_DESK, 'a new'),
        (A + 'workspace("b", {"@"})\nconfig_for("1", "outer_gap", 5)',
         "init.lua:2: config_for('1', ...): no such monitor or workspace", 'a b[+]'),
        ({'init': A + 'monitor("@", {name="new"}) require("stale")\nconfig_for("new", "outer_gap", 5)',
          'stale': 'monitor("@", {name="a"})\nerror("boom")'}, 'init.lua:1: stale.lua:2: boom', 'new:outer_gap=5 a new')]),
    ('the last monitor stays on', [
        (A + 'monitor("@", {scale=2}) config("border_width", 4)', '', 'border_width=4 a HEADLESS-1*2'),
        ('monitor("@", {enabled=false, scale=3, name="new"}) config("border_width", 6)\nbind("super+b", "true") monitor("A:B:C", {scale=1})',
         'monitor(): the last monitor that is on cannot be turned off', 'border_width=6 b new*2'), '!HUP', '!USR2', '= border_width=6 b new*2']),
    ('no good bind: the built-in ones', [
        (A, '', 'a'), ('bind("super+NotAKey", "true")', "init.lua:1: bind('super+NotAKey'): unknown keysym 'NotAKey'", 'builtin'),
        ('bind("super+h", ("x"):rep(600))', 'init.lua:1: bind command is longer than 255 bytes', 'builtin'),
        '$ wm --bind super+h -- mine', '$ wm --bind Super+J;x -- mine',
        ('bind("super+NotAKey", "true")', "init.lua:1: bind('super+NotAKey'): unknown keysym 'NotAKey'",
         'builtin-h-j h=mine Super+J;x=mine')]),
    ('a module that fails', [
        ({'init': '''local s = require("raises") assert(require("raises") == s) require("inner")
require("missing")
if not pcall(require, "optional") then bind("super+3", "true") end''',
          'inner': 'bind("super+1", "true") rule("inner", {state="floating"})',
          'raises': 'bind("super+2", "true") rule("raises", {state="floating"})\nrule("live", {title={}})\nrequire("inner")\nerror("boom")'},
         "raises.lua:2: rule('live', ...): option 'title' has an unsupported value type && init.lua:1: raises.lua:4: boom && "
         "init.lua:2: module 'missing' not found:*", '1 3 inner{state=floating}'),
        ({'init': 'require("raises")\nbind("super+4", "true")', 'inner': 'require("raises")', 'raises': 'require("inner")'},
         "raises.lua:1: loop or previous error loading module 'raises'", '1 4 inner{state=floating}'),
        ({'init': 'require("raises")', 'inner': 'bind("super+5", "true") return {n = 1}',
          'raises': 'bind("super+" .. 5 + require("inner").n, "true")'}, '', '5 6'),
        ({'init': 'require("raises")', 'inner': 'return {}', 'raises': 'bind("super+" .. 5 + require("inner").n, "true")'},
         "init.lua:1: raises.lua:1: attempt to perform arithmetic on field 'n' (a nil value) && "
         "init.lua:1: raises.lua (last good):1: attempt to perform arithmetic on field 'n' (a nil value)", '5 6')]),
    ('the last good text of a module', [
        ({'init': 'require("outer")', 'inner': 'bind("super+1", "true") rule("foot", {opacity=0.5})',
          'outer': 'rule("a", {corner=1}) require("inner") bind("super+2", "true")'}, '', '1 2 a{corner=1} foot{opacity=0.5}'),
        *[({'init': 'require("outer")', 'inner': 'this is not lua', 'outer': 'require("inner") error("boom")'},
            "outer.lua:1: error loading module 'inner' from file 'inner.lua':  inner.lua:1: '=' expected near 'is' && "
            "init.lua:1: outer.lua:1: boom", '1 2 foot{opacity=0.5} a{corner=1}')] * 3,
        *[({'init': 'require("outer")', 'inner': 'rule("foot", {workspace=("x"):rep(600)})',
            'outer': 'rule("a", {corner=1}) require("inner")\nerror("boom")'},
            'inner.lua:1: rule options are longer than 511 bytes && init.lua:1: outer.lua:2: boom', '2 foot{opacity=0.5} a{corner=1}')] * 3]),
    ('an optional module', [
        (OPTIONAL, '', '2=fallback'), ({'init': OPTIONAL, 'opt': OPT}, '', '1 2=good'),
        *[({'init': OPTIONAL, **({'opt': text} if text else {})}, 'init.lua:1: ' + error, '1 2=good') for text, error in (
            ('this is not lua', "error loading module 'opt' from file 'opt.lua':  opt.lua:1: '=' expected near 'is'"),
            ('error("boom")', 'opt.lua:1: boom'), ('', "module 'opt' not found:*"),
            ('require("opt")', "loop or previous error loading module 'opt'"),
            ('error("loop or previous error loading module x")', 'opt.lua:1: loop or previous error loading module x')) for _ in range(2)]]),
    ('modules that need each other', [
        *[({'init': 'require("a") require("opt")', 'a': 'pcall(require, "opt")', 'opt': 'require("a") bind("super+1", "true")'}, '', '1')] * 3,
        ({'init': 'require("a")', 'a': 'pcall(require, "opt")', 'opt': 'error(require("a"))'},
         "a.lua:1: loop or previous error loading module 'a'", '1')]),
    ('a start with errors keeps what loaded', [
        ('start', 'config("border_width", 7) bind("super+x", "true")\nconfig_for("gone", "outer_gap", 1)',
         "init.lua:2: config_for('gone', ...): no such monitor or workspace", 'border_width=7 x'),
        ('start', 'config("border_width", 7) bind("super+x", "true")\nerror("boom")', 'init.lua:2: boom', 'border_width=7 x'),
        ('start', 'config("border_width", 7)\nbind("super+NotAKey", "true")',
         "init.lua:2: bind('super+NotAKey'): unknown keysym 'NotAKey'", 'border_width=7 builtin'),
        ('start', 'config("border_width", 7)\nthis is not lua', "init.lua:2: '=' expected near 'is'", 'builtin'),
        ('start', 'config("border_width", 7) bind("super+x", "true")\nwhile true do end',
         'init.lua:2: config evaluation exceeded 2 s', 'outer_gap=8 inner_gap=8 builtin'),
        ('start', {}, '', 'outer_gap=8 inner_gap=8 builtin'), (A, '', 'a')]),
    ('a start with modules that fail', [
        ('start', {'init': '''if not pcall(require("inner").setup) then bind("super+2", "true") end
require("outer").setup().next()
bind("super+3", "true")''', 'inner': 'return {setup = function() error("boom") end}',
                   'outer': '''local inner = require("inner")
return {setup = function() if not pcall(function() inner.setup() end) then bind("super+1", "true") end inner.setup() end}'''},
         'init.lua:2: inner.lua:1: boom', '2 1 3'),
        ('start', {'init': '''local n = require("inner")(1)
require("inner")(n)
if not pcall(require("inner"), n) then bind("super+3", "true") end''',
                   'inner': 'return function(n) bind("super+" .. n, "true") if n == 2 then error("boom") end return n + 1 end'},
         'init.lua:2: inner.lua:1: boom', '1 2 3')]),
]


# --check-config: what is wrong, the files, and the lines that it prints. These differ from a reload.
SETUP = 'return {{setup = function() {} end}}'
CHECKS = [
    ('one setup() does not hide the next',
     {'init': 'require("one").setup()\nrequire("two").setup()', 'one': SETUP.format('error("first")'),
      'two': SETUP.format('config("no_such.key", 1)')},
     "init.lua:1: one.lua:1: first && two.lua:1: config: unknown config key 'no_such.key'"),
    ('a loop', '\nwhile true do end', 'init.lua:2: config evaluation exceeded 2 s'),
    ('more errors than the stream keeps', 'for i = 1, 40 do config("no_such." .. i, 1) end',
     ' && '.join(f"init.lua:1: config: unknown config key 'no_such.{i}'" for i in range(1, 41))),
    ('a monitor that nobody knows can be a connector', 'workspace("1", {"desk", "any"}) workspace("2", {"dekc"}, {"desk"})\n'
     'workspace("3", {"dekc"}) monitor("D:E:F", {name="desk"})',
     "init.lua:1: warning: workspace('2', ...): no monitor() has the name 'dekc', and no monitor had it so far"),
    ('a monitor that is not here', 'config_for("DP-1", "outer_gap", 4) assert(#shale.monitors() == 0)', ''),
    ('nothing runs', '''autostart("touch ran") idle({{timeout_ms = 0, action = "touch ran"}}) os.execute("touch ran")
local p = io.popen("touch ran; echo host") assert(p:read("*l") == nil) p:close()''', ''),
]
# The arguments, from the folder of the config, with the status and the output. {} is that folder.
PATHS = [('init.lua', 0, ''), ('./init.lua', 0, ''), ('.', 0, ''), ('{}', 0, ''), ('{}/none', 1, '{}/none'),
         ('{}/none/init.lua', 1, '{}/none/init.lua'), ('{}/pkg/none', 1, '{}/pkg/none'), ('{} stray', 2, "unexpected argument 'stray'"), (str(HOME/'contrib/reference-config.lua'), 0, '')]

# A config in several files, one module for each topic: its setup() writes V. The last one is V of the picture.
TOPICS = [('config', 'config("border_width", V)', 'border_width={}'), ('monitors', 'monitor("@", {position={V, 0}})', 'HEADLESS-1@{},0'),
          ('rules', 'rule("foot", {corner=V})', 'foot{{corner={}}}'), ('workspaces', 'workspace("w" .. V, {"A:B:C"})', 'w{}[+]'),
          ('keybinds', 'bind("super+F" .. V, "true") for _, w in ipairs(require("monitors").WORKSPACES) do bind("super+" .. w, "true") end',
           'F{}')]
BREAKS = ['this is not lua', 'bind("super+F12", "true") error("boom")', None, 'in setup']

# One line of a random file; n and m are small numbers. The bad ones are refused.
RANDOM = """bind("super+{n}", "echo {m}")
bind("super+{n}", ("x"):rep(600))
bind("super+{n}", "true", {{repeat_delay_ms={m}}})
bind("super+{n}", "true", {{repeat_delay_ms="x"}})
rule("r{n}", {{corner={m}}})
rule("r{n}", {{workspace=("x"):rep(600)}})
rule("r{n}", {{opacity={{}}}})
config("outer_gap", {n} + {m})
config("border_width", {n} + {m})
config("border_width", "x{n}")
config_for("@", "border_width", {m})
config_for("@", "border_width", "x")
monitor("@", {{position={{{m}, 0}}}})
monitor("@", {{position={{"x"}}, scale=99}})
animation("p{n}", {{open={{duration_ms={m}}}}})
animation("p{n}", {{open={{duration_ms="x"}}, close=5}})
workspace("o{n}", {{"A:B:{m}"}})
workspace("o{n}", {{"@", "A:B:{m}"}}, each("external"))
workspace("o{n}", {{5}})
idle({{{{timeout_ms=100000 + {n}, action="dim"}}}})
idle({{{{timeout_ms="x{n}"}}}})
autostart({{"true", {{}}}})
idle(require("m{n}"))
rule("r{n}", require("m{n}"))
require("m{n}")
require("m{n}").f()
pcall(require, "m{n}")""".splitlines()


# The settings of the pictures, in their order. The last ones have no default. SCOPED can be of one monitor or workspace.
SETTINGS = ['border_width', 'input.accel_speed', 'keyboard.layout', 'keyboard.variant', 'outer_gap', 'inner_gap', 'split_ratio',
            'focused_border_color', 'unfocused_border_color', 'shadow.offset_x', 'overview.style', 'pointer.right_drag', 'scratchpad.default',
            'animation.layer.dunst', 'mirror.DEL:U2720Q:ABC123']
DEVICES, SCOPED = ('Pad', 'Pad: B'), ('border_width', 'outer_gap')


class Config(Session):
    def __enter__(self):
        self.prefix = self.env['XDG_CONFIG_HOME'] + '/shale/'  # of an error; Path makes a long one short
        self.folder = Path(self.prefix)
        self.folder.mkdir(parents=True, exist_ok=True)
        super().__enter__()
        self.save({'init': ''})
        self.empty = self.settings()
        self.builtin = self.binds()
        self.save({'init': 'bind("super+a", "true")'})
        self.always = self.binds().keys() - {'super+a'}
        return self

    def write(self, files):
        """These are all the files of the folder. shale loads them."""
        for file in self.folder.iterdir():
            file.unlink()
        for name, text in files.items():
            (self.folder/f'{name}.lua').write_text(text.replace('"@"', f'"{MONITOR}"') + '\n')

    def save(self, files):
        self.write(files)
        self.signal(signal.SIGUSR1)

    def setting(self, *key):
        try:
            return self.ipc('config', *key)
        except Failed:  # nobody set it, and it has no default
            return None

    def settings(self):
        return {**{key: self.setting(key) for key in SETTINGS},
                **{f'device:{name}:input.scroll_speed': self.setting('-i', name, 'input.scroll_speed') for name in DEVICES}}

    def binds(self):
        return {bind['keys']: bind for bind in json.loads(self.ipc('wm', '--binds'))}

    def errors(self):
        return [error.replace(self.prefix, '').replace(MONITOR, '@') for error in self.config_errors()]

    def picture(self):
        """All that is not as in an empty session, as one line. A workspace has a mark for each subspace: + it is on a monitor,
        - it waits for one. When no line names a monitor that is here, all are on one."""
        settings, state = self.settings(), self.state()
        monitors = state.monitors.values()
        workspaces = {w['name']: [] for w in sorted(state.workspaces.values(), key=lambda w: w['order'])}
        for s in sorted(state.subspaces.values(), key=lambda s: (s['monitor'] is None, s['order'])):
            workspaces[state.workspaces[str(s['workspace'])]['name']].append('+' if s['monitor'] else '-')
        if workspaces.keys() == {*'1234567890'}:
            workspaces = {}
        parts = [f'{key}={value}' for key, value in settings.items() if value != self.empty[key]]
        inherited = {(key, None) for key in SCOPED} | {(key, settings[key]) for key in SCOPED}
        for scope, names in ('-m', [m['name'] for m in monitors]), ('-w', list(workspaces)):
            own = [(name, key, self.setting(scope, name, key)) for name in names for key in SCOPED]
            parts += [f'{name}:{key}={value}' for name, key, value in own if (key, value) not in inherited]
            inherited |= {(key, value) for _, key, value in own}  # a workspace has the value of its monitor
        binds = self.binds()
        other = sorted(combo for combo, bind in self.builtin.items() if binds.get(combo) != bind)
        if len(other) < len(self.builtin) / 2:
            parts.append('builtin' + ''.join(combo.replace('super+', '-') for combo in other))
            binds = {combo: b for combo, b in binds.items() if combo not in self.builtin or combo in other}
        for combo, bind in binds.items():
            if combo not in self.always:
                command = bind['command'].removeprefix('/bin/sh -c ')
                parts.append(combo.replace('super+', '') + ('' if command == 'true' else f'={command}') +
                             ''.join(f'/{v}' for k, v in bind.items() if k not in ('keys', 'command')))
        parts += ['{1}{{{2}}}'.format(*rule.split(' ', 2)) for rule in self.ipc('rule', '-l').splitlines()]
        parts += [name + '[' + ''.join(states) + ']'
                  for name, states in workspaces.items()]
        for m in monitors:
            box = m['box']
            text = (f'*{m["scale"]:g}' if m['scale'] != 1 else '') + (f'~{m["transform"]}' if m['transform'] != 'normal' else '') + (
                f'@{box["x"]},{box["y"]}' if box['x'] or box['y'] else '')
            if text or m['name'] != m['connector']:
                parts.append(m['name'] + text)
        return ' '.join(parts).replace(MONITOR, '@')

    def empty_session(self):
        self.save({'init': ''})
        assert self.picture() == 'builtin', self.picture()

    def check(self, errors):
        """What --check-config says about the same folder, without a display and a runtime directory."""
        env = {k: v for k, v in self.env.items() if k not in ('WAYLAND_DISPLAY', 'DISPLAY', 'XDG_RUNTIME_DIR')}
        run = subprocess.run([os.environ['SHALE_BIN'], '--check-config'], cwd=self.path, env=env, capture_output=True, text=True,
                             timeout=HANG)
        lines = (run.stdout + run.stderr).replace(self.prefix, '').replace(MONITOR, '@').splitlines()
        got = [line for line in lines if '.lua:' in line and ('warning: ' in errors or 'warning: ' not in line)]
        want = errors.split(' && ') if errors else []
        bad = any('warning: ' not in line for line in want)
        assert len(got) == len(want) and all(map(same, got, want)) and run.returncode == bad, (
            f'--check-config ends with {run.returncode}:\n    {got}, not\n    {want}')

    # --- the steps of a row
    def load(self, files, errors='', picture=None):
        """Saves the files, reloads, and compares the errors (&& between them, * for any text) and the picture."""
        if isinstance(files, str):
            files = {'init': files}
        self.save(files)
        self.expect(errors, picture)

    def start(self, files, errors='', picture=None):
        """The same at a start of shale."""
        self.write({'init': files} if isinstance(files, str) else files)
        self.unwatch(self.events)
        self.ipc('wm', '-q')
        assert self.server.wait(HANG) == 0, 'shale ends with an error'
        super().__enter__()
        self.expect(errors, picture)

    def expect(self, errors, picture=None):
        want = [error for error in errors.split(' && ') if error]
        got = self.errors()
        assert len(got) == min(len(want), 32) and all(map(same, got, want)), f'the errors are\n    {got}, not\n    {want}'
        got = self.picture()
        assert picture is None or got == picture or {*got.split(' ')} == picture, f'the config is\n    {got}, not\n    {picture}'


def same(got, want):
    return got == want or '*' in want and fnmatchcase(got, want.replace('[', '[[]'))


def rows(table):
    """The code of each line, its errors and what it adds."""
    for line in table.strip('\n').splitlines():
        code, _, rest = line.partition(' -->')
        errors, _, more = rest.partition(' ==> ')
        yield code, [error for error in errors[1:].split(' && ') if error], more


class Table:
    """Runs the rows. Each starts with an empty config."""

    def __init__(self, stage, words):
        self.stage, self.words, self.red = stage, words, []

    def row(self, what, steps, check=True):
        """check: --check-config says the same as the last step."""
        if self.words and not any(word in what for word in self.words):
            return
        try:
            for step in steps:
                if step[0] == '$':
                    self.stage.ipc(*step[2:].split(' '))
                elif step[0] == '!':
                    self.stage.signal(getattr(signal, f'SIG{step[1:]}'))
                elif step[0] == '=':
                    assert self.stage.picture() == step[2:], self.stage.picture()
                elif step[0] == 'start':
                    self.stage.start(*step[1:])
                else:
                    self.stage.load(*step)
                    errors = step[1]
            if check:
                self.stage.check(errors)
        except (AssertionError, Failed) as error:
            self.red.append(f'RED {what}: {error}'[:1500])
        if any(step[0] == '$' for step in steps):  # what a command set stays through a reload
            self.stage.start('')
        self.stage.empty_session()

    def items(self):
        for code, errors, more in rows(ITEMS):
            self.row(code, [({**MODULES, 'init': '\n'.join([BEFORE, code, AFTER])},
                             ' && '.join('init.lua:2: ' + error for error in errors), {*AROUND.split(' '), *more.split()})])
        for code, errors, more in rows(STAND_IN):
            errors = ' && '.join(["init.lua:1: module 'gone' not found:*", *('init.lua:2: ' + error for error in errors)])
            self.row(code, [(STAND_IN_LIVE, ''), ('local s = require("gone")\n' + code + '\nbind("super+z", "true")', errors,
                                                  {'z', *more.split()})])
        for code, errors, more in rows(READ):
            text, init = code.split(' ;; ')
            files = {'init': 'd, t = dofile, os.getenv("XDG_CONFIG_HOME") .. "/shale/theme.lua"\n'
                             'local function f() bind("super+f", "true") end\n' + init, 'bad': 'error("bad")',
                     '../out': 'error("boom")', 'm': 'return {setup = function() pcall(dofile, t) end}'}
            if text.strip():
                files['theme'] = text.replace('\\n', '\n')
            self.row(code, [(files, ' && '.join(errors), 'builtin' if more else 'f')])

    def limits(self):
        for code, fill, most in LIMITS:
            for n in most, most + 1:
                text = f'config("border_width", 5) local n = {n} local s = ("{fill}"):rep(n)\n{code}'
                self.row(f'{n}: {code}', [(text, '' if n == most else 'init.lua:2: *')], check=False)

    def files(self):
        for what, steps in FILES:
            self.row(what, steps, check=False)

    def modules(self):
        """Each module breaks in each way, in two reloads: the others have what is new, and the broken one keeps what it had.
        An error in setup() keeps all. Then it is good again."""
        def texts(value, broken=None, how=None):
            text = {'init': '\n'.join(f'require("{name}").setup()' for name, *_ in TOPICS)}
            for name, code, _ in TOPICS:
                bad = how if name == broken else ''
                text[name] = (f'local V = {value} local M = {{WORKSPACES = {{V}}}}\n{"" if bad == "in setup" else bad}\n'
                              f'function M.setup() {code} {"error()" if bad == "in setup" else ""} end return M')
                if bad is None:
                    del text[name]
            return text

        def picture(value, broken=None, old=None):
            values = {name: old if name == broken else value for name, *_ in TOPICS}
            return {want.format(values[name]) for name, _, want in TOPICS} | {str(values['monitors'])}
        for broken, *_ in TOPICS:
            for how in BREAKS:
                steps = [(texts(5), '', picture(5))]
                for value in 6, 7:
                    old = picture(5) if how == 'in setup' else picture(value, broken, 5)
                    steps.append((texts(value, broken, how), '*', old))
                self.row(f'{broken} breaks: {how}', [*steps, (texts(8), '', picture(8))], check=False)
        for how in BREAKS:
            lost = {'HEADLESS-1@7,0', '7'} if how != 'in setup' else set()
            self.row(f'monitors breaks at the start: {how}', [('start', texts(7, 'monitors', how), '*', picture(7) - lost),
                                                              (texts(8), '', picture(8))], check=False)

    def random(self):
        """The same files give the same config again, and good ones give that of an empty session, whatever was there before."""
        seed = int(os.environ.get('RANDOM_SEED', 1))
        rng = random.Random(seed)

        def text(end):
            lines = [rng.choice(RANDOM).format(n=rng.randrange(5), m=rng.randrange(1, 9)) for _ in range(rng.randrange(12))]
            return '\n'.join([*lines, *{0: ['error("boom")'], 1: ['this is not lua']}.get(rng.randrange(end), ['return {f = function() end}'])])

        def result():
            return sorted(self.stage.errors()), self.stage.picture()  # the fields of a Lua table have no order
        for load in range(200):
            files = {f'm{i}': text(6) for i in range(5) if rng.randrange(8)} | {'init': text(12)}
            self.stage.save(files)
            first = result()
            self.stage.save(files)
            again = result()
            if not first[0]:
                self.stage.empty_session()
                self.stage.save(files)
                again = result()
            if first != again:
                self.red.append(f'RED seed {seed}, load {load}: {files}\n{first}\n{again}')
        self.stage.empty_session()

    def command_line(self):
        for what, files, errors in CHECKS:
            self.stage.write({'init': files} if isinstance(files, str) else files)
            try:
                self.stage.check(errors)
                assert not (self.stage.path/'ran').exists(), 'the check ran a command'
            except AssertionError as error:
                self.red.append(f'RED {what}: {error}')
        self.stage.write({'init': 'config("border_width", require("pkg"))'})
        (self.stage.folder/'pkg').mkdir()
        (self.stage.folder/'pkg/init.lua').write_text('return 5')
        for args, status, says in PATHS:
            run = subprocess.run([os.environ['SHALE_BIN'], '--check-config', *args.format(self.stage.folder).split()],
                                 cwd=self.stage.folder, env=self.stage.env, capture_output=True, text=True, timeout=HANG)
            says, got = says.format(self.stage.folder), run.stdout + run.stderr
            if run.returncode != status or (says not in got if says else got):
                self.red.append(f'RED --check-config {args}: {run.returncode}, {got}')

    def old_names(self):
        """Each old name in the table of docs/removed.md is refused, and the error has the new one."""
        table = (HOME/'docs/removed.md').read_text().split('The old names\n')[1].split('These change without an error')[0]
        code = {'setting': 'config("{}", 1)', 'rule option': 'rule("x", {{{}=1}})', '`state` of a rule': 'rule("x", {{state="{}"}})',
                '`overview.style`': 'config("overview.style", "{}")', 'animation': 'config("overview.animation", "{}")',
                '`monitor()`': 'monitor("A:B:C", {{{}={{1, 1}}}})', '`on()`, `shale.get()`': 'on("{}", print)', 'function': '{}'}
        lines, want = [], []
        for what, old, new in re.findall(r'^\| ([^|]+) \| `([^`]+)` \| `([^` ]+(?: --[a-z-]+)?)', table, re.M):
            if what in code:
                lines.append(code[what].format(old))
                want.append(new)
            words = {'flag': old.split(), 'filter': ['node', f'focused.{old}', '-f'], 'flag of `node -g`': ['node', '-g', old],
                     'layout': ['subspace', '-l', old], 'animation': ['config', 'overview.animation', old], 'rule option': ['rule', '-a', 'x', f'{old}=on'],
                     '`state` of a rule': ['rule', '-a', 'x', f'state={old}']}.get(what)
            if words is None:
                assert what in code, what
                continue
            answer = self.stage.refused(*words)
            if f': it is {new.split()[-1]}' not in answer:
                self.red.append(f'RED {" ".join(words)}: {answer}')
        self.stage.write({'init': '\n'.join(lines)})
        run = subprocess.run([os.environ['SHALE_BIN'], '--check-config'], cwd=self.stage.path, env=self.stage.env, capture_output=True,
                             text=True, timeout=HANG)
        said = dict(re.findall(r'init\.lua:(\d+): (.*)', run.stdout + run.stderr))
        for number, (line, new) in enumerate(zip(lines, want), 1):
            if f': it is {new}' not in said.get(str(number), ''):
                self.red.append(f'RED {line}: {said.get(str(number))}, not {new}')
        assert len(lines) > 50, lines

    def docs(self):
        """The example of the docs loads. The file with every setting loads too, and changes nothing."""
        text = (HOME/'docs/configuration.md').read_text().split('\n## Example\n')[1]
        text = text.split('```lua\n')[1].split('```')[0].replace('DEL:U2720Q:ABC123', '@')
        self.row('the example of the docs', [({'init': text, 'common': 'return {terminal = "foot"}'}, '')])
        assert 'autostart(' in text and 'idle(' in text, text
        text = (HOME/'contrib/reference-config.lua').read_text() + 'config("scratchpad.default", "loaded")'
        self.row('the reference config', [({'init': text}, '', 'scratchpad.default=loaded builtin')])
        model = json.loads(subprocess.check_output([sys.executable, str(HOME/'scripts/gen-reference.py'), '--json', '/dev/stdout']))
        for key, want in ((entry['key'], entry['default']) for entry in model['config'] if entry['default'] is not None):
            got = self.stage.setting(key)
            if got != want and (not got or not want or float(got) != float(want)):
                self.red.append(f'RED the reference config: {key} is {got!r}, not {want!r}')
        # A setting is for a monitor or a workspace where the docs say so, and nowhere else.
        for entry in model['config']:
            for flag, scopes in ('-m', ('monitor', 'workspace')), ('-w', ('workspace',)):
                answer = self.stage.command('config', flag, 'focused', entry['key'], entry['default'])
                if answer['ok'] != (entry['doc']['scope'] in scopes):
                    self.red.append(f'RED config {flag} {entry["key"]}: {answer}')
        self.stage.start('')


def long_names(monitors):
    """A folder with a long path, a module with a long name, and monitors with an identity up to the limit: each part of the
    file finds the monitor, which comes after the load."""
    with tempfile.TemporaryDirectory() as folder:
        edid = Path(folder)/'edid'
        shim = {'FAKE_EDID': str(edid), 'LD_PRELOAD': os.environ['FAKE_EDID_SO']} if monitors else {}
        with Config(WLR_HEADLESS_OUTPUTS='1', XDG_CONFIG_HOME=folder + '/.' * 500, **shim) as stage:
            module = 'm' * 200
            broken = "*init.lua:1: error loading module 'mmm*mmm.lua:1: '=' expected near 'is'"
            init = 'require(("m"):rep(200))\nbind("super+2", "true")'
            stage.load({'init': init, module: 'bind("super+1", "true") if n then error("boom") end'}, '', '1 2')
            stage.load({'init': init, module: 'this is not lua'}, broken, '1 2')
            stage.load({'init': 'n = 1 ' + init, module: 'this is not lua'}, broken + ' && *mmm.lua (last good):1: boom', '1 2')
            for length in (1, 63, 64, 118, 119, 246) if monitors else ():
                name = f'{"x" * length}:E:F'
                stage.load(f'bind("super+a", "true") monitor("{name}", {{scale=1.5, name="desk"}}) workspace("home", {{"@"}}) workspace("w", {{"{name}"}}) '
                           f'config_for("{name}", "outer_gap", 12)', '', 'a home[+] w[-]')
                edid.write_text(f'DP-1 {"x" * length} E F')
                stage.signal(signal.SIGUSR2)
                want = {'desk:outer_gap=12', 'a', 'home[+]', 'w[+]', 'desk*1.5@1280,0'}
                got = stage.picture()
                assert {*got.split(' ')} == want and stage.ipc('config', '-m', name, 'outer_gap') == '12', f'{length}: {got}'
                stage.load(f'config("outer_gap", #shale.monitors()[2])')
                assert stage.ipc('config', 'outer_gap') == str(len(name)), stage.picture()
                stage.signal(signal.SIGHUP)


def programs():
    """What the file starts: autostart at a start, then only its new lines, and the idle stages of the last good list."""
    with Config(WLR_HEADLESS_OUTPUTS='1') as stage:
        said, fifo = [], stage.path/'said'
        os.mkfifo(fifo)
        pipe = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
        stage.watch(pipe, lambda: said.extend(os.read(pipe, 4096).decode().split()))

        def says(word):
            stage.wait(lambda: word in said, lambda: f'{word}: {said}')
            said.remove(word)
        stage.start(f'autostart({{"echo one >{fifo}", "echo two >{fifo}"}}) '
                    f'idle({{{{timeout_ms=1, action="echo idle >{fifo}"}}}})', '', 'builtin')
        for word in 'one', 'two', 'idle':
            says(word)
        stage.load(f'autostart("echo again >{fifo}") idle({{{{timeout_ms=1, action="echo new >{fifo}"}}, {{timeout_ms="x"}}}})',
                   'init.lua:1: idle(): timeout_ms must be a number from 0 to 2147483647')
        says('again')
        hand = stage.client()

        def key(word):
            hand('key', '30', '1')
            hand('key', '30', '0')
            says(word)
        key('idle')
        stage.load(f'idle({{{{timeout_ms=1, action="echo new >{fifo}"}}}})')
        says('new')
        stage.load('require("gone")', '*')  # it can be the one with idle()
        key('new')
        stage.load(f'idle({{{{timeout_ms=1, action="echo more >{fifo}"}}}}) require("gone")', '*')
        says('more')
        hand.kill()
        lines = f'"echo one >{fifo}", "echo two >{fifo}"'
        for text, errors, words in (f'autostart({{{lines}}})', '', ['one', 'two']), (f'autostart({{{lines}, "echo three >{fifo}"}})', '', ['three']), (
                f'autostart({{{lines}}}) autostart("echo again >{fifo}")', '', ['again']), ('autostart(', '*', []), ('error("no")', '*', []):
            stage.load(text, errors)
            for word in words:
                says(word)
        stage.start(f'autostart("echo last >{fifo}")', '', 'builtin')
        says('last')
        assert not {'again', 'one', 'two', 'three'} & {*said}, said
        os.close(pipe)


def main():
    part, words = sys.argv[1], sys.argv[2:]
    with Config(WLR_HEADLESS_OUTPUTS='1') as stage:
        table = Table(stage, words)
        for run in {'lines': (table.items, table.limits), 'files': (table.files, table.modules, table.docs, table.old_names),
                    'random': (table.random, table.command_line)}[part]:
            run()
    assert not table.red, '\n'.join([*table.red, f'{len(table.red)} rows are red'])
    if part == 'random':
        programs()
        long_names(not os.environ['BUNDLED'])


main()
