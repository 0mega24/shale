-- SPDX-License-Identifier: BSD-2-Clause
-- A laptop: the touchpad, gestures, the lid, the battery, and a layout for each keyboard.
-- It needs swaylock, or another locker in its place.

local lock = "pidof swaylock || swaylock -f" -- one is enough, when the lid closes on a locked session

-- `shalec query --devices` has the names, for one device alone.
input("type:touchpad", {
    natural_scroll = true, -- the page follows the fingers
    disable_while_typing = true,
    click_method = "clickfinger", -- two fingers: the right button
    -- disable_with_mouse = true,
})
bind("XF86TouchpadToggle", function()
    local off = shale.run("config", "-i", "type:touchpad", "input.enabled") == "false"
    shale.run("config", "-i", "type:touchpad", "input.enabled", tostring(off))
end, {label = "Touchpad off, and on"})

-- Three fingers to the side pull the next workspace in, four up open the Overview.
config("gestures.follow_fingers", true)
gesture("swipe:4:up", "shalec overview open", {label = "Overview"})
gesture("swipe:4:down", "shalec overview close", {label = "Close the Overview"})

-- The lid locks. The sleep is the job of logind, which leaves it out while another monitor is plugged in.
bind("lid_close", lock, {label = "Lock"})
bind("super+Escape", lock, {label = "Lock"})

-- On battery all comes sooner, and only there the laptop sleeps. idle() is one list: the last one in the config counts.
idle({
    {timeout_ms = 120000, action = "dim", power = "battery"},
    {timeout_ms = 180000, action = lock, power = "battery"},
    {timeout_ms = 240000, action = "off", power = "battery"},
    {timeout_ms = 900000, action = "systemctl suspend", power = "battery"}, -- with elogind: loginctl suspend
    {timeout_ms = 300000, action = "dim", power = "plugged_in"},
    {timeout_ms = 600000, action = lock, power = "plugged_in"},
    {timeout_ms = 660000, action = "off", power = "plugged_in"},
})

-- The keyboard of the laptop has the layout of `keyboard.layout`, and another one its own. Put your keyboard in this place.
input("Keychron Keychron Q1", {layout = "us", options = "caps:escape"})
