-- SPDX-License-Identifier: BSD-2-Clause
-- Several monitors: names, positions, which workspace goes where, and keys to move between monitors.
-- Replace these two monitors with yours. This command shows their identities:
--   shalec watch --once | python3 -m json.tool | grep '"identity"'
-- A monitor that is not connected is not an error, so one file can list your monitors at work and at home.

monitor("DEL:U2720Q:ABC123", {name = "desk", position = {0, 0}, scale = 1.5})
monitor("BOE:0x0BCA:eDP-1", {name = "laptop", position = {2560, 0}})
config("monitor.primary", {"desk", "laptop"}) -- the first connected one is primary

-- Workspaces 1 to 5 are on the desk monitor, 6 to 9 and 0 on the laptop. When a monitor is disconnected, its workspaces move
-- to another one, and they return when it is reconnected.
for i = 1, 5 do
    workspace(tostring(i), {"desk", "any"})
end
for _, i in ipairs({6, 7, 8, 9, 0}) do
    workspace(tostring(i), {"laptop", "any"})
end

-- The direction keys of init.lua, with Ctrl added: H J K L or the arrow keys.
local side = {west = "on the left", south = "below", north = "above", east = "on the right"}
for key, direction in pairs({
    h = "west", j = "south", k = "north", l = "east",
    Left = "west", Down = "south", Up = "north", Right = "east",
}) do
    local where = side[direction]
    bind("super+ctrl+" .. key, "shalec monitor -f " .. direction, {label = "Focus the monitor " .. where})
    bind("super+ctrl+shift+" .. key, "shalec node -m " .. direction .. " -f", {label = "Move the window to the monitor " .. where})
end

-- config("navigation.cross_monitor", true)      -- Super+H at the left edge continues to the next monitor
-- config("mirror.HDMI-A-1", "primary")          -- a projector mirrors the primary monitor
-- workspace("code", {"laptop"}, {"desk", "any"}) -- one workspace on both monitors at once
