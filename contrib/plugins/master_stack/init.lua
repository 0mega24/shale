-- SPDX-License-Identifier: BSD-2-Clause
-- The layout `master_stack`: the first window at the left, and all others one above the other beside it. `ratio` (0.5) is
-- the width of the first one, as a part of the monitor.
return function(options)
    local ratio = options.ratio or 0.5
    assert(type(ratio) == "number" and ratio > 0 and ratio < 1, "ratio is a number between 0 and 1")

    layout("master_stack", function(area, windows)
        if #windows == 1 then
            return { area }
        end
        -- A resize changes weight_x of the whole stack, so its first window stands for it.
        local master, stack = ratio * windows[1].weight_x, (1 - ratio) * windows[2].weight_x
        local width, total = area.width * master / (master + stack), 0
        for i = 2, #windows do
            total = total + windows[i].weight_y
        end
        local boxes, y = { { x = 0, y = 0, width = width, height = area.height } }, 0
        for i = 2, #windows do
            local height = area.height * windows[i].weight_y / total
            boxes[i] = { x = width, y = y, width = area.width - width, height = height }
            y = y + height
        end
        return boxes
    end)
end
