-- SPDX-License-Identifier: BSD-2-Clause
-- The layout `centred_master`: the first window in the middle, and the others in turn at its right and its left, one above
-- the other. Two windows are side by side. `ratio` (0.5) is the width of the first one, as a part of the monitor.
return function(options)
    local ratio = options.ratio or 0.5
    assert(type(ratio) == "number" and ratio > 0 and ratio < 1, "ratio is a number between 0 and 1")

    layout("centred_master", function(area, windows)
        if #windows == 1 then
            return { area }
        end
        local boxes = {}
        -- Every second window from `first` on, one above the other.
        local function fill(first, x, width)
            local total, y = 0, 0
            for i = first, #windows, 2 do
                total = total + windows[i].share_y
            end
            for i = first, #windows, 2 do
                local height = area.height * windows[i].share_y / total
                boxes[i] = { x = x, y = y, width = width, height = height }
                y = y + height
            end
        end
        -- A resize changes share_x of a whole side, so its first window stands for it.
        local side = (1 - ratio) / (windows[3] and 2 or 1)
        local master, right = ratio * windows[1].share_x, side * windows[2].share_x
        local left = windows[3] and side * windows[3].share_x or 0
        local unit = area.width / (left + master + right)
        fill(3, 0, left * unit)
        boxes[1] = { x = left * unit, y = 0, width = master * unit, height = area.height }
        fill(2, (left + master) * unit, right * unit)
        return boxes
    end)
end
