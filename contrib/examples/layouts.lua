-- SPDX-License-Identifier: BSD-2-Clause
-- Columns side by side that are wider than the monitor, and a canvas: a plane without an end.
-- docs/windows.md has all about both.

config({
    ["layout.default"] = "columns",
    ["columns.width"] = 0.5, -- of a new column, as a part of the monitor
    ["columns.widths"] = "1/3 1/2 2/3 1", -- the steps of the two keys below
    ["canvas.width"] = 0.5,
    ["canvas.height"] = 0.7,
})
config_for("0", "layout.default", "canvas") -- only the workspace 0

-- Another layout for the workspace in front of you. It stays until the config sets another one.
bind("super+c", "shalec subspace -l columns", {label = "Columns"})
bind("super+shift+c", "shalec subspace -l canvas", {label = "Canvas"})
bind("super+shift+t", "shalec subspace -l tree", {label = "Tiles"})

bind("super+comma", "shalec node -r prev", {label = "Narrower column or window of the canvas"})
bind("super+period", "shalec node -r next", {label = "Wider column or window of the canvas"})

-- Another part of the canvas, by half of what the monitor shows.
for key, pan in pairs({
    h = {"-0.5 0", "left"}, j = {"0 0.5", "down"}, k = {"0 -0.5", "up"}, l = {"0.5 0", "right"},
    Left = {"-0.5 0", "left"}, Down = {"0 0.5", "down"}, Up = {"0 -0.5", "up"}, Right = {"0.5 0", "right"},
}) do
    bind("super+alt+" .. key, "shalec subspace -v " .. pan[1], {label = "Canvas: look further " .. pan[2]})
end
