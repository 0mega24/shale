-- SPDX-License-Identifier: BSD-2-Clause
-- The flat look: no gaps, no corners, a thin border, and nothing moves.
-- It costs the least. Take one look-*.lua, not several.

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
