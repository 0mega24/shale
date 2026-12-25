-- SPDX-License-Identifier: BSD-2-Clause
-- The glass look: the wallpaper shows blurred through the windows, and the border has a two-color gradient.
-- Blur is the most expensive effect, so on a laptop on battery choose another look. Load only one look-*.lua file.

config({
    outer_gap = 10,
    inner_gap = 10,
    border_width = 2,
    focused_border_color = "#5CC4C4,#C678DD,45deg",
    unfocused_border_color = "#2F425680",
    ["corner.radius"] = 14,
    ["shadow.enabled"] = true,
    ["opacity.default"] = 0.88,
    ["blur.enabled"] = true,
    ["blur.passes"] = 3,
    ["blur.radius"] = 5,
    ["animation.profile"] = "default",
    ["animation.workspace_change"] = "fade",
})

-- The first matching rule wins, so the rule for videos and images comes before the rule for all windows.
rule("mpv", {opacity = 1, blur = false})
rule("*", {blur = true})

-- For the focused window only: `shalec node --override opacity=1`, until `shalec node --clear-override`.
-- Bars, menus and launchers match a rule by their namespace; `shalec query --layer-surfaces` lists the namespace of each:
-- rule("waybar", {blur_strength = 3})
