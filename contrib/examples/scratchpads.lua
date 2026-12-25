-- SPDX-License-Identifier: BSD-2-Clause
-- Scratchpads: one key shows a window above all others, and the same key hides it again.
-- The first press starts the application.

config({
    ["scratchpad.command.terminal"] = "foot",
    ["scratchpad.command.sound"] = "pavucontrol",
    ["scratchpad.width_ratio"] = 0.6, -- as a share of the monitor
    ["scratchpad.height_ratio"] = 0.6,
})

bind("super+s", "shalec scratchpad toggle terminal", {label = "Toggle the terminal scratchpad"})
bind("super+v", "shalec scratchpad toggle sound", {label = "Toggle the sound settings scratchpad"})
-- Any other window can be put in the scratchpad too. For the scratchpad window on screen, the same key takes it out again.
bind("super+shift+s", "shalec scratchpad move", {label = "Move the window into or out of the scratchpad"})
bind("super+ctrl+s", "shalec scratchpad cycle", {label = "Show the next scratchpad window"})

-- The window keys also work on the scratchpad window on screen: Super+Q closes it, and Super+Shift+3 moves it out to
-- workspace 3. floating.lua has keys to give it another place, which it keeps.
