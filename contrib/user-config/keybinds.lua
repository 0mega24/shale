-- keybinds.lua: ported from ~/.config/sxhkd/sxhkdrc, merged with the
-- extra scratchpad-profile and emergency-quit binds
-- test/phase4_tty_daily_drive.sh / test/phase4_daily_startup.sh added on
-- the shale side (kept permanently here rather than only in the TTY soak
-- script -- an emergency quit bind costs nothing and is worth always
-- having). `shalec` is called directly rather than through a `bspc`
-- wrapper/PATH shim, so these work regardless of how shale was launched.

local M = {}

local SHALEC = "shalec"

-- Staged bindings use the compositor native chain syntax.
local LEADER = "super+w"

local function leader_bind(key, command)
	bind(LEADER .. ";" .. key, command)
end

local function mode_bind(key, command)
	bind(LEADER .. ":" .. key, command)
end

-- super+{h,j,k,l} focus a direction, super+shift+{h,j,k,l} swap into it --
-- sxhkdrc's `super + {_,shift + }{h,j,k,l}` -> `bspc node -{f,s} {...}`.
local DIRECTIONS = {h = "west", j = "south", k = "north", l = "east"}

local function directional_binds()
	for key, dir in pairs(DIRECTIONS) do
		bind("super+" .. key, SHALEC .. " node -f " .. dir)
		bind("super+shift+" .. key,
		     SHALEC .. " node -s " .. dir .. ".tiled")
	end
end

-- super+{1-9,0} activate the paired workspace group, super+shift+{1-9,0}
-- send the focused node to that desktop on its own monitor -- sxhkdrc's
-- `super + {_,shift + }{1-9,0}` -> `bspc {desktop -f, node -d}
-- '^{1-9,10}'`. shale has no bspwm-style `^N` ordinal desktop selector
-- (.wiki/reference/ipc.md §4), so this targets desktops by NAME instead -- same
-- "1".."9","0" numbering as the sxhkdrc ring (0 is the tenth desktop),
-- now declared per-monitor in monitors.lua.
--
-- Now that monitors.lua pairs desktop N across every live monitor into
-- group N (.wiki/reference/ipc.md §13), super+N activates the whole group rather
-- than just focusing desktop N on the currently-focused monitor -- so
-- "workspace 3" switches the laptop panel and both dock externals
-- together instead of leaving the other outputs on whatever they were
-- last showing. `group -a` silently skips members with no live monitor,
-- so this still works with only the laptop panel connected.
local WORKSPACES = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"}

local function workspace_binds()
	for _, name in ipairs(WORKSPACES) do
		bind("super+" .. name, SHALEC .. " group -a " .. name)
		bind("super+shift+" .. name, SHALEC .. " node -d " .. name)
	end
end

-- super+shift+{arrows} expands a tiled edge outward, super+ctrl+{arrows}
-- contracts it inward, plain super+{arrows} moves a floating window --
-- sxhkdrc's three `node -z`/`node -v` blocks, unchanged deltas (20px).
local EDGES = {
	Left = {expand = "left -20 0", contract = "right -20 0", move = "-20 0"},
	Down = {expand = "bottom 0 20", contract = "top 0 20", move = "0 20"},
	Up = {expand = "top 0 -20", contract = "bottom 0 -20", move = "0 -20"},
	Right = {expand = "right 20 0", contract = "left 20 0", move = "20 0"},
}

local function resize_and_move_binds()
	for key, spec in pairs(EDGES) do
		bind("super+shift+" .. key, SHALEC .. " node -z " .. spec.expand)
		bind("super+ctrl+" .. key, SHALEC .. " node -z " .. spec.contract)
		bind("super+" .. key, SHALEC .. " node -v " .. spec.move)
	end
end

local function easymotion_binds()
	-- Overview is the visual all-window picker. EasyMotion remains available
	-- for choosing a visible window before a specific IPC action.
	bind("super+Tab", SHALEC .. " overview toggle")
	-- Release-triggered so the modal launcher runs exactly once rather than
	-- entering the normal held-key repeat loop.
	bind("@super+e", SHALEC .. " easymotion")
	bind("super+shift+Tab", SHALEC .. " easymotion node {} -c")
	bind("super+ctrl+Tab", SHALEC .. " easymotion node {} -t floating")

	leader_bind("e", SHALEC .. " easymotion")
	leader_bind("q", SHALEC .. " easymotion node {} -c")
	leader_bind("f", SHALEC .. " easymotion node {} -t fullscreen")
	leader_bind("space", SHALEC .. " easymotion node {} -t floating")
	leader_bind("m", SHALEC .. " easymotion node {} -g marked=toggle")

	-- Choose a visible window, then send it to the numbered workspace.
	for _, name in ipairs(WORKSPACES) do
		leader_bind(name, SHALEC .. " easymotion node {} -d " .. name)
	end
end

local function media_binds()
	bind("XF86MonBrightnessDown", "brightnessctl set 5%-")
	bind("XF86MonBrightnessUp", "brightnessctl set +5%")
	bind("shift+XF86MonBrightnessDown", "brightnessctl set 25%-")
	bind("shift+XF86MonBrightnessUp", "brightnessctl set +25%")
	bind("XF86AudioLowerVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-")
	bind("XF86AudioRaiseVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%+")
	bind("shift+XF86AudioLowerVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 25%-")
	bind("shift+XF86AudioRaiseVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 25%+")
	bind("XF86AudioMute", "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle")
	bind("XF86AudioMicMute", "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle")
	-- playerctl isn't installed on this machine as of writing; the binds are
	-- harmless (sh -c playerctl ... just fails) but won't do anything until
	-- it is.
	bind("super+p", "playerctl pause")
	bind("super+shift+p", "playerctl play")
end

local function scratchpad_binds()
	-- names match rules.lua's scratch_profiles table.
	bind("super+alt+Return", SHALEC .. " scratchpad toggle") -- default profile (term)
	bind("super+alt+t", SHALEC .. " scratchpad toggle term")
	bind("super+alt+n", SHALEC .. " scratchpad toggle notes")
	bind("super+alt+s", SHALEC .. " scratchpad toggle firefox")
	bind("super+alt+shift+s", SHALEC .. " scratchpad toggle spotify")
	bind("super+alt+space", SHALEC .. " scratchpad toggle last")
	bind("super+alt+BackSpace", SHALEC .. " scratchpad hide")
	bind("super+alt+Tab", SHALEC .. " scratchpad cycle")
end

function M.setup()
	bind("super+Return", "ghostty")

	-- rofi-wayland is native enough for shale now. Keep the old sxhkdrc
	-- launcher family back on the familiar keys; window mode can use Shale's
	-- foreign-toplevel exposure, while script-mode switchers can use
	-- `shalec query --windows` if rofi needs Shale-native metadata.
	bind("super+d", "rofi -show drun")
	bind("super+shift+d", "rofi -show window")
	bind("super+alt+d", "rofi -show run")
	bind("super+shift+c", "rofi -show calc")

	-- Still dropped from sxhkdrc: the i3lock lock bind (super+alt+x,
	-- $HOME/.config/i3/lock.sh). It is not a real ext-session-lock-v1 lock,
	-- just an X11 keyboard/pointer grab, so it would not block native
	-- Wayland clients.

	-- reload: sxhkdrc had two separate reload binds (super+alt+Escape for
	-- sxhkd's own config, super+alt+r for bspwm's) because those were two
	-- different daemons. Under shale both collapse into one action --
	-- reloading init.lua -- and super+alt+Escape is reserved for emergency
	-- quit (see below), so only super+alt+r survives, now doing the reload.
	bind("super+alt+r", "pkill -USR1 -x shale")

	bind("super+q", SHALEC .. " node -c")
	bind("super+shift+q", SHALEC .. " node -k")

	bind("super+m", SHALEC .. " desktop -l next")
	bind("alt+Tab", SHALEC .. " node -f next.local.leaf.!hidden.!scratch")

	-- One-shot desktop swap: leader, then s.
	leader_bind("s", SHALEC .. " desktop ^2/2 -s ^1/3")

	-- Persistent navigation table: leader, then h/j/k/l; Escape exits.
	for key, dir in pairs(DIRECTIONS) do
		mode_bind(key, SHALEC .. " node -f " .. dir)
		mode_bind("shift+" .. key,
			  SHALEC .. " node -s " .. dir .. ".tiled")
	end

	bind("super+t", SHALEC .. " node -t tiled")
	bind("super+shift+t", SHALEC .. " node -t pseudo_tiled")
	bind("super+s", SHALEC .. " node -t floating")
	bind("super+space", SHALEC .. " node -t fullscreen")

	bind("super+ctrl+m", SHALEC .. " node -g marked")
	bind("super+ctrl+x", SHALEC .. " node -g locked")
	bind("super+ctrl+y", SHALEC .. " node -g sticky")
	bind("super+ctrl+z", SHALEC .. " node -g private")

	directional_binds()
	workspace_binds()
	easymotion_binds()

	for i = 1, 9 do
		bind("super+ctrl+" .. i, SHALEC .. " node -o 0." .. i)
	end

	bind("super+c", SHALEC .. " node -p east")
	bind("super+v", SHALEC .. " node -p south")

	resize_and_move_binds()
	scratchpad_binds()
	media_binds()

	-- screenshot: grim+slurp (both already installed) instead of
	-- sxhkdrc's flameshot, which needs a real Wayland-native build to work
	-- under shale at all and wasn't confirmed to be one.
	--
	-- The physical PrtSc key on this laptop is hardware-wired (confirmed
	-- via wev, both with and without Fn) to emit the Super_L+Shift_L
	-- chord -- the Windows Snip&Sketch shortcut -- not a real Print
	-- keysym, so it's indistinguishable from super+shift+s at the XKB
	-- level and a separate `bind("Print", ...)` can never fire. This key
	-- does the automatic full-screen shot instead (what PrtSc actually
	-- triggers); the interactive drag-select one moved to super+ctrl+s.
	bind("super+shift+s", "grim \"$HOME/Pictures/screenshot-$(date +%Y%m%d-%H%M%S).png\"")
	bind("super+ctrl+s", "grim -g \"$(slurp)\" \"$HOME/Pictures/screenshot-$(date +%Y%m%d-%H%M%S).png\"")

	-- Dropped from sxhkdrc: `super + {alt, control} + t` toggling
	-- `xinput ... 12` (a hardcoded X11 device id). Under shale the
	-- touchpad is a libinput device owned directly by the compositor, not
	-- an X11 device Xwayland clients see -- `xinput` can't reach it, so
	-- this bind would silently no-op. There's no shale IPC surface for
	-- per-device input toggling yet; `super+alt+t` is reused above for
	-- the "term" scratchpad profile instead.

	-- Emergency quit -- kept permanently, not just for the TTY soak
	-- script's session (test/phase4_tty_daily_drive.sh's own quit binds
	-- are redundant with these once this file is in place, but harmless).
	bind("ctrl+alt+BackSpace", SHALEC .. " wm -q")
	bind("ctrl+alt+Escape", SHALEC .. " wm -q")
	bind("super+alt+Escape", SHALEC .. " wm -q")
end

return M
