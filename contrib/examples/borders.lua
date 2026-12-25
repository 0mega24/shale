-- SPDX-License-Identifier: BSD-2-Clause
-- Border colors that show a window's state: recorded, private, protected, sticky and more.
-- Each state adds its color at the end of the border; a state without a color shows nothing. docs/windows.md lists all states.

config({
    border_width = 3, -- wide enough to tell two colors apart
    ["border.fade_ms"] = 120,

    recording_border_color = "#E5533D", -- an application records it, or its monitor
    private_border_color = "#C678DD", -- left out of captures
    keyboard_grabbed_border_color = "#E5C07B", -- it also receives your bound keys, as a virtual machine does
    protected_border_color = "#61AFEF", -- Super+Q does not close it
    sticky_border_color = "#98C379", -- shown on all workspaces
    maximized_border_color = "#D19A66",
    keeps_awake_border_color = "#ABB2BF", -- no dimming and no sleep while it is open

    -- These two replace the focus color.
    unresponsive_border_color = "#7F848E", -- its application does not answer
    monitor_focused_border_color = "#3E6B73", -- it receives focus when you switch to its monitor
})

-- Two of the states have no other key.
bind("super+a", "shalec node -g sticky=toggle", {label = "Toggle sticky: show on all workspaces"})
bind("super+p", "shalec node -g protected=toggle", {label = "Toggle protected from closing"})
