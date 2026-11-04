-- bind("modifiers+key", "shell command"): ; = one-shot chain, : = persistent table, @ = release.
local M = {}

local SHALEC = "shalec"
local TERMINAL = '"${XDG_CONFIG_HOME:-$HOME/.config}/shale/terminal.sh"'
local SHELLCTL = '"${XDG_CONFIG_HOME:-$HOME/.config}/quickshell/scripts/shellctl"'

local LEADER = "super+w" -- Release Super before the next key; Escape exits tables.

local function leader_bind(key, command)
    bind(LEADER .. ";" .. key, command)
end

local function mode_bind(key, command)
    bind(LEADER .. ":" .. key, command)
end

local DIRECTIONS = {h = "west", j = "south", k = "north", l = "east"}

local function directional_binds()
    for key, dir in pairs(DIRECTIONS) do
        bind("super+" .. key, SHALEC .. " node -f " .. dir)
        -- Moves like a pointer drag: onto the neighbour's facing edge,
        -- swapping when that order already holds, then across monitors.
        bind("super+shift+" .. key, SHALEC .. " node -v " .. dir)
    end
end

local WORKSPACES = require("monitors").WORKSPACES

local function workspace_binds()
    for _, name in ipairs(WORKSPACES) do
        bind("super+" .. name, SHALEC .. " group -a " .. name)
        bind("super+shift+" .. name, SHALEC .. " node -d " .. name)
    end
end

-- move: tiled windows drop like a drag, floating ones step by move_step.
local EDGES = {
    Left = {expand = "left -20 0", contract = "right -20 0", move = "west"},
    Down = {expand = "bottom 0 20", contract = "top 0 20", move = "south"},
    Up = {expand = "top 0 -20", contract = "bottom 0 -20", move = "north"},
    Right = {expand = "right 20 0", contract = "left 20 0", move = "east"},
}

local function resize_and_move_binds()
    for key, spec in pairs(EDGES) do
        bind("super+shift+" .. key, SHALEC .. " node -z " .. spec.expand)
        bind("super+ctrl+" .. key, SHALEC .. " node -z " .. spec.contract)
        bind("super+" .. key, SHALEC .. " node -v " .. spec.move)
    end
end

local function easymotion_binds()
    bind("super+Tab", SHALEC .. " overview toggle")
    bind("@super+e", SHALEC .. " easymotion")
    bind("super+shift+Tab", SHALEC .. " easymotion node {} -c")
    bind("super+ctrl+Tab", SHALEC .. " easymotion node {} -t floating")

    leader_bind("e", SHALEC .. " easymotion")
    leader_bind("q", SHALEC .. " easymotion node {} -c")
    leader_bind("f", SHALEC .. " easymotion node {} -t fullscreen")
    leader_bind("space", SHALEC .. " easymotion node {} -t floating")
    leader_bind("m", SHALEC .. " easymotion node {} -g marked=toggle")

    for _, name in ipairs(WORKSPACES) do
        leader_bind(name, SHALEC .. " easymotion node {} -d " .. name)
    end
end

local function media_binds()
    bind("XF86MonBrightnessDown", "brightnessctl set 5%-")
    bind("XF86MonBrightnessUp", "brightnessctl set +5%")
    bind("shift+XF86MonBrightnessDown", "brightnessctl set 25%-")
    bind("shift+XF86MonBrightnessUp", "brightnessctl set +25%")
    bind("XF86AudioLowerVolume", "pactl set-sink-volume @DEFAULT_SINK@ -5%")
    bind("XF86AudioRaiseVolume", "pactl set-sink-volume @DEFAULT_SINK@ +5%")
    bind("shift+XF86AudioLowerVolume", "pactl set-sink-volume @DEFAULT_SINK@ -25%")
    bind("shift+XF86AudioRaiseVolume", "pactl set-sink-volume @DEFAULT_SINK@ +25%")
    bind("XF86AudioMute", "pactl set-sink-mute @DEFAULT_SINK@ toggle")
    bind("XF86AudioMicMute", "pactl set-source-mute @DEFAULT_SOURCE@ toggle")
    bind("super+p", "playerctl pause")
    bind("super+shift+p", "playerctl play")
end

local function scratchpad_binds()
    bind("super+alt+Return", SHALEC .. " scratchpad toggle") -- default profile (term)
    bind("super+alt+t", SHALEC .. " scratchpad toggle term")
    bind("super+alt+n", SHALEC .. " scratchpad toggle notes")
    bind("super+alt+s", SHALEC .. " scratchpad toggle firefox")
    bind("super+alt+shift+s", SHALEC .. " scratchpad toggle spotify")
    bind("super+alt+space", SHALEC .. " scratchpad toggle last")
    bind("super+alt+BackSpace", SHALEC .. " scratchpad hide")
    bind("super+alt+Tab", SHALEC .. " scratchpad cycle")
    -- Pull the focused scratchpad into the BSP tree, or push a tiled window
    -- back to the scratchpad under its original profile.
    bind("super+alt+m", SHALEC .. " scratchpad move")
end

function M.setup()
    -- Applications
    bind("super+Return", TERMINAL)

    bind("super+d", SHELLCTL .. " launcher")
    bind("super+shift+d", SHELLCTL .. " windows")
    bind("super+alt+d", SHELLCTL .. " run")
    bind("super+alt+l", SHELLCTL .. " windows")

    -- Quickshell controls
    bind("super+alt+x", SHELLCTL .. " lock")
    bind("super+comma", SHELLCTL .. " power")
    bind("super+ctrl+alt+n", SHELLCTL .. " network")
    bind("super+alt+a", SHELLCTL .. " audio")
    bind("super+alt+b", SHELLCTL .. " bluetooth")
    bind("super+alt+v", SHELLCTL .. " appearance")
    -- Dashboard (Tab / arrows / 1-4 switch tabs), notifications, quick settings.
    bind("super+a", SHELLCTL .. " dashboard")
    bind("super+n", SHELLCTL .. " notifications")
    bind("super+period", SHELLCTL .. " controls")

    -- Calculator (Quickshell has no calculator mode)
    bind("super+shift+c", "rofi -show calc")

    -- Reload configuration
    bind("super+alt+r", "pkill -USR1 -x shale")

    -- Close windows and switch focus/layout
    -- Close only the focused window; -k kills its process and sibling windows.
    bind("super+q", SHALEC .. " node focused -c")
    bind("super+shift+q", SHALEC .. " node focused -c")

    bind("super+m", SHALEC .. " desktop -l next")
    bind("alt+Tab", SHALEC .. " node -f next.local.leaf.!hidden.!scratch")

    -- Leader actions and persistent navigation
    leader_bind("s", SHALEC .. " desktop ^2/2 -s ^1/3")

    for key, dir in pairs(DIRECTIONS) do
        mode_bind(key, SHALEC .. " node -f " .. dir)
        mode_bind("shift+" .. key, SHALEC .. " node -v " .. dir)
    end

    -- Window states
    bind("super+t", SHALEC .. " node -t tiled")
    bind("super+shift+t", SHALEC .. " node -t pseudo_tiled")
    bind("super+s", SHALEC .. " node -t floating")
    bind("super+space", SHALEC .. " node -t fullscreen")

    -- Window flags
    bind("super+ctrl+m", SHALEC .. " node -g marked")
    bind("super+ctrl+x", SHALEC .. " node -g locked")
    bind("super+ctrl+y", SHALEC .. " node -g sticky")
    bind("super+ctrl+z", SHALEC .. " node -g private")

    directional_binds()
    workspace_binds()
    easymotion_binds()

    -- Preselection: choose split ratio or insertion direction
    for i = 1, 9 do
        bind("super+ctrl+" .. i, SHALEC .. " node -o 0." .. i)
    end

    bind("super+c", SHALEC .. " node -p east")
    bind("super+v", SHALEC .. " node -p south")

    resize_and_move_binds()
    scratchpad_binds()
    media_binds()

    -- Shell screenshot picker (was Flameshot).
    bind("super+alt+g", SHELLCTL .. " screenshot region")

    -- Shell screenshot picker: frozen frame, drag a region or click a window,
    -- Enter saves & copies. This keyboard emits Super+Shift+s for PrtSc.
    bind("super+shift+s", SHELLCTL .. " screenshot region")
    bind("Print", SHELLCTL .. " screenshot region")
    -- Instant full-screen capture (saved and copied).
    bind("super+ctrl+s", SHELLCTL .. " screenshot full")
    -- Screen recording: pick a region/window/screen; press again to stop.
    bind("super+shift+r", SHELLCTL .. " record")

    -- Quit Shale
    bind("ctrl+alt+BackSpace", SHALEC .. " wm -q")
    bind("ctrl+alt+Escape", SHALEC .. " wm -q")
    bind("super+alt+Escape", SHALEC .. " wm -q")
end

return M
