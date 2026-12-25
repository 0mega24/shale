-- SPDX-License-Identifier: BSD-2-Clause
-- The glass look: the wallpaper shows through the windows, blurred, and the border has two colors.
-- The blur costs the most of all effects, so for a laptop on battery take another one. Take one look-*.lua, not several.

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

-- For a rule the first match wins, so films and pictures stand above the line for all.
rule("mpv", {opacity = 1, blur = false})
rule("*", {blur = true})

-- For the window in front of you only: `shalec node --override opacity=1`, until `shalec node --clear-override`.
-- A bar, a menu and a launcher have a rule by their namespace, and `shalec query --layer-surfaces` has the namespace of each:
-- rule("waybar", {blur_strength = 3})
