-- SPDX-License-Identifier: BSD-2-Clause
-- More than one monitor: names, places, which workspace is where, and keys to go from one to the other.
-- Put your monitors in place of these two. This shows what yours are called:
--   shalec watch --once | python3 -m json.tool | grep '"identity"'
-- A monitor that is not plugged in is no mistake, so one file can have those of the office and of your home.

monitor("DEL:U2720Q:ABC123", {name = "desk", position = {0, 0}, scale = 1.5})
monitor("BOE:0x0BCA:eDP-1", {name = "laptop", position = {2560, 0}})
config("monitor.primary", {"desk", "laptop"}) -- the first one that is there

-- 1 to 5 are on the desk, 6 to 9 and 0 on the laptop. When a monitor is gone its workspaces go to another one,
-- and they come home when it is back.
for i = 1, 5 do
    workspace(tostring(i), {"desk", "any"})
end
for _, i in ipairs({6, 7, 8, 9, 0}) do
    workspace(tostring(i), {"laptop", "any"})
end

-- The keys of init.lua for a direction, with Ctrl too: H J K L or the arrows.
local side = {west = "on the left", south = "below", north = "above", east = "on the right"}
for key, direction in pairs({
    h = "west", j = "south", k = "north", l = "east",
    Left = "west", Down = "south", Up = "north", Right = "east",
}) do
    local where = side[direction]
    bind("super+ctrl+" .. key, "shalec monitor -f " .. direction, {label = "Focus the monitor " .. where})
    bind("super+ctrl+shift+" .. key, "shalec node -m " .. direction .. " -f", {label = "Take the window to the monitor " .. where})
end

-- config("navigation.cross_monitor", true)      -- Super+H at the left edge goes on to the next monitor
-- config("mirror.HDMI-A-1", "primary")          -- a projector shows what the primary monitor shows
-- workspace("code", {"laptop"}, {"desk", "any"}) -- one workspace on both of them at once
