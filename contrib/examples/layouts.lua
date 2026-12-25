-- SPDX-License-Identifier: BSD-2-Clause
-- The columns and canvas layouts, keys to switch between them and the tree layout, and keys to resize and pan.
-- docs/windows.md explains both layouts.

config({
    ["layout.default"] = "columns",
    ["columns.width"] = 0.5, -- width of a new column, as a share of the monitor
    ["columns.widths"] = "1/3 1/2 2/3 1", -- the steps of Super+comma and Super+period
    ["canvas.width"] = 0.5,
    ["canvas.height"] = 0.7,
})
config_for("0", "layout.default", "canvas") -- workspace 0 only

-- Switch the layout of the workspace in front of you. It stays until the config sets another one.
bind("super+c", "shalec subspace -l columns", {label = "Use the columns layout"})
bind("super+shift+c", "shalec subspace -l canvas", {label = "Use the canvas layout"})
bind("super+shift+t", "shalec subspace -l tree", {label = "Use the tree layout"})

bind("super+comma", "shalec node -r prev", {label = "Narrow the column or canvas window"})
bind("super+period", "shalec node -r next", {label = "Widen the column or canvas window"})

-- Pan the canvas by half of the view.
for key, pan in pairs({
    h = {"-0.5 0", "left"}, j = {"0 0.5", "down"}, k = {"0 -0.5", "up"}, l = {"0.5 0", "right"},
    Left = {"-0.5 0", "left"}, Down = {"0 0.5", "down"}, Up = {"0 -0.5", "up"}, Right = {"0.5 0", "right"},
}) do
    bind("super+alt+" .. key, "shalec subspace -v " .. pan[1], {label = "Pan the canvas " .. pan[2]})
end
