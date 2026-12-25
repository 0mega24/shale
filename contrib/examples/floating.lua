-- SPDX-License-Identifier: BSD-2-Clause
-- Places for a floating window: Super+W, and then a direction for that half of the monitor.
-- Super+Space lets a window float first. A window of a scratchpad takes these keys too, and keeps its place there.

-- X,Y,WIDTHxHEIGHT, each in pixels or % of the space below the bar. A negative X or Y counts from the right or the bottom.
for key, place in pairs({
    h = {"0,0,50%x100%", "left half"}, j = {"0,100%,100%x50%", "lower half"},
    k = {"0,0,100%x50%", "upper half"}, l = {"100%,0,50%x100%", "right half"},
    Left = {"0,0,50%x100%", "left half"}, Down = {"0,100%,100%x50%", "lower half"},
    Up = {"0,0,100%x50%", "upper half"}, Right = {"100%,0,50%x100%", "right half"},
    space = {"50%,50%,60%x70%", "middle"},
    v = {"-20,-20,480x270", "corner, small, as for a video"},
}) do
    bind("super+w;" .. key, "shalec node --place " .. place[1], {label = "Floating window: " .. place[2]})
end
