-- The default config of shale. Shale runs it when you have no config of your own.
-- To change it, copy it to ~/.config/shale/init.lua. Super+Shift+R reloads that file, and `shale --check-config` reports its
-- mistakes. Shale skips a setting or binding with a mistake and applies the rest; after a syntax error, a reload keeps the
-- running config. A config without any bind() gets the key bindings of this file, but none of its settings.
-- reference-config.lua, beside this file, and docs/settings.md list every setting. The files in examples/, also beside it, add
-- more keys and features; docs/keys.md lists the keys of each.

-- Runs the first of these programs that is installed. To use one only: local terminal = "kitty"
local terminals = "foot ghostty kitty alacritty konsole xterm"
local function first(programs, arguments)
    return "for p in " .. programs .. "; do command -v $p >/dev/null && exec $p " .. (arguments or "") ..
        "; done; exit 127" -- so the log shows that none was found
end
local terminal = first(terminals)
local launcher = first("fuzzel wmenu-run bemenu-run")

config({
    outer_gap = 8, -- pixels between the windows and the monitor edge
    inner_gap = 8, -- pixels between two windows
    border_width = 2,
    -- focus_follows_pointer = true,
    -- ["keyboard.layout"] = "de",
    -- ["corner.radius"] = 8,
})

-- Applications and windows. A label names the action, for docs/keys.md and for a shell that lists the key bindings.
bind("super+Return", terminal, {label = "Terminal"})
bind("super+d", launcher, {label = "Launcher"})
bind("super+q", "shalec node -c", {label = "Close the window"})
bind("super+ctrl+q", "shalec node -k", {label = "Kill the application"}) -- unsaved work is lost
bind("super+f", "shalec node -t fullscreen", {label = "Toggle fullscreen"})
bind("super+m", "shalec node -t maximized", {label = "Toggle maximize"})
bind("super+space", "shalec node -t floating", {label = "Make the window float"})
bind("super+t", "shalec node -t tiled", {label = "Tile the window"})
bind("super+o", "shalec overview toggle", {label = "Toggle the Overview"})

-- Super and a direction moves the focus, and with Shift it moves the window: H J K L or the arrow keys.
-- With the mouse, Super and the left button move a window, and Super and the right button resize it.
local side = {west = "left", south = "down", north = "up", east = "right"}
for key, direction in pairs({
    h = "west", j = "south", k = "north", l = "east",
    Left = "west", Down = "south", Up = "north", Right = "east",
}) do
    bind("super+" .. key, "shalec node -f " .. direction, {label = "Focus " .. side[direction]})
    bind("super+shift+" .. key, "shalec node -v " .. direction, {label = "Move the window " .. side[direction]})
end

-- Workspaces 1 to 9 and 0. With Shift, the window moves there.
for i = 0, 9 do
    bind("super+" .. i, "shalec workspace -f " .. i, {label = "Go to workspace " .. i})
    bind("super+shift+" .. i, "shalec node -w " .. i, {label = "Move the window to workspace " .. i})
end

-- The session. Shale is the parent of the shell that runs kill. Quit needs the same keys twice within a second, because it
-- closes all windows and its key is next to the reload key.
bind("super+shift+r", "kill -USR1 $PPID", {label = "Reload the config"})
bind("super+shift+e;super+shift+e", "shalec wm -q", {label = "Quit"})

-- Programs to start with the session. Uncomment the line and list what you have installed.
-- autostart({"waybar", "swaybg -i ~/wallpaper.png"})
-- Without a config of your own, a terminal opens that lists the first keys. In a copy of this file these lines do nothing.
if ... == "no config" then
    autostart({first(terminals, "-e sh -c 'shale-keys; exec ${SHELL:-sh}'")})
end
-- idle({{timeout_ms = 300000, action = "swaylock -f"}, {timeout_ms = 600000, action = "off"}})
