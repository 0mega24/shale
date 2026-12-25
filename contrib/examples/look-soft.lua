-- SPDX-License-Identifier: BSD-2-Clause
-- The soft look: room between the windows, round corners, a shadow, and short animations.
-- Take one look-*.lua, not several.

animation("soft", {
    open = {duration_ms = 140, scale_from = 0.96, curve = "ease-out"},
    close = {duration_ms = 100, tracks = {"opacity"}},
    geometry = {duration_ms = 160, curve = "ease-out"},
})
config({
    outer_gap = 12,
    inner_gap = 12,
    border_width = 2,
    focused_border_color = "#5CC4C4",
    unfocused_border_color = "#2F4256",
    ["corner.radius"] = 10,
    ["shadow.enabled"] = true,
    ["shadow.blur_sigma"] = 16,
    ["shadow.offset_y"] = 4,
    ["shadow.color"] = "#00000066",
    ["blur.enabled"] = false,
    ["animation.profile"] = "soft",
    ["animation.workspace_change"] = "slide",
})
