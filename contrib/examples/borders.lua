-- SPDX-License-Identifier: BSD-2-Clause
-- The border shows what is special about a window: recorded, private, protected, on all workspaces and more.
-- Each state adds its color at the end of the border, and one without a color shows nothing. docs/windows.md has all states.

config({
    border_width = 3, -- so that two colors are easy to see
    ["border.fade_ms"] = 120,

    recording_border_color = "#E5533D", -- a program records it, or its monitor
    private_border_color = "#C678DD", -- it is in no picture
    keyboard_grabbed_border_color = "#E5C07B", -- it gets your keys too, as a virtual machine does
    protected_border_color = "#61AFEF", -- Super+Q does not close it
    sticky_border_color = "#98C379", -- it is on all workspaces
    maximized_border_color = "#D19A66",
    keeps_awake_border_color = "#ABB2BF", -- no dimming and no sleep while it is there

    -- These two take the place of the color of the focus.
    unresponsive_border_color = "#7F848E", -- its program does not answer
    monitor_focused_border_color = "#3E6B73", -- it gets the focus when you go to its monitor
})

-- Two of the states have no other key.
bind("super+a", "shalec node -g sticky=toggle", {label = "Show the window on all workspaces, or on one"})
bind("super+p", "shalec node -g protected=toggle", {label = "Protect the window from closing, or not"})
