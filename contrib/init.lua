-- The first config of shale. Without a config of your own, shale runs this one.
-- To change it, copy it to ~/.config/shale/init.lua. Super+Shift+R reads that file again, and
-- `shale --check-config` finds mistakes in it. A mistake costs only its own line,
-- and a config without a bind has the binds of this one.
-- All settings are in reference-config.lua beside this file, and in docs/configuration.md.

-- Runs the first of these programs that is installed. For only one: local terminal = "kitty"
local function first(programs)
    return "for p in " .. programs .. "; do command -v $p >/dev/null && exec $p; done; echo no " .. programs
end
local terminal = first("foot ghostty kitty alacritty konsole xterm")
local launcher = first("fuzzel wmenu-run bemenu-run")

config({
    window_gap = 8, -- pixels to the edge of the monitor
    window_gap_inner = 8, -- and between two windows
    border_width = 2,
    -- focus_follows_pointer = true,
    -- ["keyboard.layout"] = "de",
    -- ["corner.radius"] = 8,
})

-- Programs and windows
bind("super+Return", terminal)
bind("super+d", launcher)
bind("super+q", "shalec node -c") -- close
bind("super+shift+q", "shalec node -k") -- kill a program that hangs
bind("super+f", "shalec node -t fullscreen") -- again: back
bind("super+m", "shalec node -t maximized") -- all of the space below the bar; again: back
bind("super+space", "shalec node -t floating")
bind("super+t", "shalec node -t tiled") -- from floating back to its tile
bind("super+o", "shalec overview toggle") -- all windows and workspaces

-- Focus with Super and a direction, move the window with Shift too: H J K L or the arrows.
-- With the mouse: Super and the left button moves a window, the right one resizes it.
for key, direction in pairs({
    h = "west", j = "south", k = "north", l = "east",
    Left = "west", Down = "south", Up = "north", Right = "east",
}) do
    bind("super+" .. key, "shalec node -f " .. direction)
    bind("super+shift+" .. key, "shalec node -v " .. direction)
end

-- The workspaces 1 to 9 and 0. With Shift the window goes there.
for i = 0, 9 do
    bind("super+" .. i, "shalec subspace -f " .. i)
    bind("super+shift+" .. i, "shalec node -w " .. i)
end

-- The session
bind("super+shift+r", "kill -USR1 $PPID") -- reload; shale is the parent of this shell
bind("super+shift+e", "shalec wm -q") -- quit

-- What runs from the start. Take the dashes away for what you have installed.
-- autostart({"waybar", "swaybg -i ~/wallpaper.png"})
-- idle({{timeout_ms = 300000, action = "swaylock -f"}, {timeout_ms = 600000, action = "off"}})
