-- SPDX-License-Identifier: BSD-2-Clause
-- The sunset look: the palette of the site (docs/colors.md) on borders, tabs, the preselection, the drop preview and the Overview.
-- Load only one look-*.lua file.

config({
    outer_gap = 12,
    inner_gap = 10,
    border_width = 2,
    focused_border_color = "#74B9D3,#F89F7D,45deg",
    unfocused_border_color = "#2A394C",
    urgent_border_color = "#FACC15",
    ["corner.radius"] = 10,
    ["shadow.enabled"] = true,
    ["shadow.blur_sigma"] = 14,
    ["shadow.offset_y"] = 4,
    ["shadow.color"] = "#0A101899",
    ["tabs.focused_color"] = "#F89F7D",
    ["tabs.shown_color"] = "#74B9D3",
    ["tabs.hidden_color"] = "#2A394C",
    ["tabs.urgent_color"] = "#FACC15",
    ["preselect.color"] = "#74B9D3",
    ["drop_preview.color"] = "#F89F7D",
    ["overview.selection_color"] = "#F89F7D",
    ["overview.dim_color"] = "#0A1018B3",
})
