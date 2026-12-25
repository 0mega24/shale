-- The first config of shale. Without a config of your own, shale runs this one.
-- To change it, copy it to ~/.config/shale/init.lua. Super+Shift+R reads that file again, and
-- `shale --check-config` finds mistakes in it. A mistake costs only its own line,
-- and a config without a bind has the binds of this one.
-- All settings are in reference-config.lua beside this file, and in docs/configuration.md. More keys and features are in the
-- files of examples/, also beside it: docs/keys.md has the keys of each.

-- Runs the first of these programs that is installed. For only one: local terminal = "kitty"
local terminals = "foot ghostty kitty alacritty konsole xterm"
local function first(programs, arguments)
    return "for p in " .. programs .. "; do command -v $p >/dev/null && exec $p " .. (arguments or "") ..
        "; done; exit 127" -- the log then has the line
end
local terminal = first(terminals)
local launcher = first("fuzzel wmenu-run bemenu-run")

config({
    outer_gap = 8, -- pixels to the edge of the monitor
    inner_gap = 8, -- and between two windows
    border_width = 2,
    -- focus_follows_pointer = true,
    -- ["keyboard.layout"] = "de",
    -- ["corner.radius"] = 8,
})

-- Programs and windows. A label says what a key does, for the key map and for a panel with the keys.
bind("super+Return", terminal, {label = "Terminal"})
bind("super+d", launcher, {label = "Launcher"})
bind("super+q", "shalec node -c", {label = "Close the window"})
bind("super+ctrl+q", "shalec node -k", {label = "Kill a program that hangs"}) -- what it did not save is lost
bind("super+f", "shalec node -t fullscreen", {label = "Fullscreen, and back"})
bind("super+m", "shalec node -t maximized", {label = "Maximize to the space below the bar, and back"})
bind("super+space", "shalec node -t floating", {label = "Let the window float"})
bind("super+t", "shalec node -t tiled", {label = "Put a floating window back into its tile"})
bind("super+o", "shalec overview toggle", {label = "Overview: all windows and workspaces"})

-- Focus with Super and a direction, move the window with Shift too: H J K L or the arrows.
-- With the mouse: Super and the left button moves a window, the right one resizes it.
local side = {west = "left", south = "down", north = "up", east = "right"}
for key, direction in pairs({
    h = "west", j = "south", k = "north", l = "east",
    Left = "west", Down = "south", Up = "north", Right = "east",
}) do
    bind("super+" .. key, "shalec node -f " .. direction, {label = "Focus " .. side[direction]})
    bind("super+shift+" .. key, "shalec node -v " .. direction, {label = "Move the window " .. side[direction]})
end

-- The workspaces 1 to 9 and 0. With Shift the window goes there.
for i = 0, 9 do
    bind("super+" .. i, "shalec workspace -f " .. i, {label = "Go to workspace " .. i})
    bind("super+shift+" .. i, "shalec node -w " .. i, {label = "Move the window to workspace " .. i})
end

-- The session. Shale is the parent of the shell that runs kill. Quit takes the same keys twice within a second, because
-- it closes all windows and the key is beside the one for the reload.
bind("super+shift+r", "kill -USR1 $PPID", {label = "Load the config again"})
bind("super+shift+e;super+shift+e", "shalec wm -q", {label = "Quit"})

-- What runs from the start. Take the dashes away for what you have installed.
-- autostart({"waybar", "swaybg -i ~/wallpaper.png"})
-- Without a config of your own, a terminal with the first keys opens. In a copy of this file these lines do nothing.
if ... == "no config" then
    autostart({first(terminals, "-e sh -c 'shale-keys; exec ${SHELL:-sh}'")})
end
-- idle({{timeout_ms = 300000, action = "swaylock -f"}, {timeout_ms = 600000, action = "off"}})
