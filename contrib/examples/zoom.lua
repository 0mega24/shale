-- SPDX-License-Identifier: BSD-2-Clause
-- Zoom: a part of the monitor larger, around the pointer.

config({
    ["zoom.max"] = 8,
    ["zoom.duration_ms"] = 150, -- to a new level; 0: at once
    ["zoom.smoothing"] = 0, -- with 300 the picture glides after the pointer
    ["zoom.follow"] = "edge", -- or "center": the pointer stays in the middle
})

bind("super+scroll_up", "shalec monitor --zoom +", {label = "Zoom in"})
bind("super+scroll_down", "shalec monitor --zoom -", {label = "Zoom out"})
-- A held key goes on. Write "plus" in place of "equal" where + has a key of its own.
bind("super+equal", "shalec monitor --zoom +", {label = "Zoom in", repeat_delay_ms = 300, repeat_interval_ms = 100})
bind("super+minus", "shalec monitor --zoom -", {label = "Zoom out", repeat_delay_ms = 300, repeat_interval_ms = 100})
bind("super+z", "shalec monitor --zoom off", {label = "No zoom"})
