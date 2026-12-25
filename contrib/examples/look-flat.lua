-- SPDX-License-Identifier: BSD-2-Clause
-- The flat look: no gaps, square corners, a thin border and no animations.
-- It is the cheapest of the three looks to draw. Load only one look-*.lua file.

config({
    outer_gap = 0,
    inner_gap = 0,
    border_width = 1,
    focused_border_color = "#5CC4C4",
    unfocused_border_color = "#1E2A36",
    ["corner.radius"] = 0,
    ["shadow.enabled"] = false,
    ["blur.enabled"] = false,
    ["animation.profile"] = "none",
    ["overview.animation"] = "none",
})
