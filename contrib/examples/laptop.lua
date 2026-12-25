-- SPDX-License-Identifier: BSD-2-Clause
-- A laptop: the touchpad, gestures, the lid, the battery, and a keyboard layout for each keyboard.
-- It needs swaylock, or another screen locker in its place.

local lock = "pidof swaylock || swaylock -f" -- one locker is enough when the lid closes on a locked session

-- `shalec query --devices` lists the names, to configure one device only.
input("type:touchpad", {
    natural_scroll = true, -- the content follows the fingers
    disable_while_typing = true,
    click_method = "clickfinger", -- a two-finger click is a right click
    -- disable_with_mouse = true,
})
bind("XF86TouchpadToggle", function()
    local off = shale.run("config", "-i", "type:touchpad", "input.enabled") == "false"
    shale.run("config", "-i", "type:touchpad", "input.enabled", tostring(off))
end, {label = "Toggle the touchpad"})

-- A three-finger swipe to the side brings in the next workspace; a four-finger swipe up opens the Overview.
config("gestures.follow_fingers", true)
gesture("swipe:4:up", "shalec overview open", {label = "Open the Overview"})
gesture("swipe:4:down", "shalec overview close", {label = "Close the Overview"})

-- Closing the lid locks the session. Suspend is logind's job, and logind skips it while an external monitor is connected.
bind("lid_close", lock, {label = "Lock the session"})
bind("super+Escape", lock, {label = "Lock the session"})

-- On battery every stage comes sooner, and only on battery does the laptop suspend. idle() sets one list: the last call in
-- the config wins.
idle({
    {timeout_ms = 120000, action = "dim", power = "battery"},
    {timeout_ms = 180000, action = lock, power = "battery"},
    {timeout_ms = 240000, action = "off", power = "battery"},
    {timeout_ms = 900000, action = "systemctl suspend", power = "battery"}, -- with elogind: loginctl suspend
    {timeout_ms = 300000, action = "dim", power = "plugged_in"},
    {timeout_ms = 600000, action = lock, power = "plugged_in"},
    {timeout_ms = 660000, action = "off", power = "plugged_in"},
})

-- The built-in keyboard uses `keyboard.layout`, and this external keyboard its own layout. Put your keyboard's name here.
input("Keychron Keychron Q1", {layout = "us", options = "caps:escape"})
