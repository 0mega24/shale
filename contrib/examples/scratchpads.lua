-- SPDX-License-Identifier: BSD-2-Clause
-- Scratchpads: a key shows a window above all others, and the same key hides it.
-- The first time it starts the program.

config({
    ["scratchpad.command.terminal"] = "foot",
    ["scratchpad.command.sound"] = "pavucontrol",
    ["scratchpad.width_ratio"] = 0.6, -- as a part of the monitor
    ["scratchpad.height_ratio"] = 0.6,
})

bind("super+s", "shalec scratchpad toggle terminal", {label = "Terminal in a scratchpad"})
bind("super+v", "shalec scratchpad toggle sound", {label = "Sound settings in a scratchpad"})
-- Any other window can wait there too. The key is the way out as well, for the one that shows.
bind("super+shift+s", "shalec scratchpad move", {label = "Put the window into the scratchpad, or take it out"})
bind("super+ctrl+s", "shalec scratchpad cycle", {label = "Next window of the scratchpad"})
