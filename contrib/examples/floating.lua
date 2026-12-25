-- SPDX-License-Identifier: BSD-2-Clause
-- Places for a floating window: Super+W, then a direction for that half of the monitor.
-- Super+Space makes a window float first. A scratchpad window accepts these keys too, and keeps its new place.

-- X,Y,WIDTHxHEIGHT, each in pixels or % of the space below the bar. A negative X or Y counts from the right or bottom edge.
for key, place in pairs({
    h = {"0,0,50%x100%", "left half"}, j = {"0,100%,100%x50%", "bottom half"},
    k = {"0,0,100%x50%", "top half"}, l = {"100%,0,50%x100%", "right half"},
    Left = {"0,0,50%x100%", "left half"}, Down = {"0,100%,100%x50%", "bottom half"},
    Up = {"0,0,100%x50%", "top half"}, Right = {"100%,0,50%x100%", "right half"},
    space = {"50%,50%,60%x70%", "center"},
    v = {"-20,-20,480x270", "small, in a corner, for video"},
}) do
    bind("super+w;" .. key, "shalec node --place " .. place[1], {label = "Place: " .. place[2]})
end
