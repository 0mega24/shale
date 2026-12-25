-- SPDX-License-Identifier: BSD-2-Clause
-- The layout `columns`: the windows side by side, each as high as the monitor. A resize moves the edge between two.
return function()
    layout("columns", function(area, windows)
        local total = 0
        for _, window in ipairs(windows) do
            total = total + window.share_x
        end
        local boxes, x = {}, 0
        for i, window in ipairs(windows) do
            local width = area.width * window.share_x / total
            boxes[i] = { x = x, y = 0, width = width, height = area.height }
            x = x + width
        end
        return boxes
    end)
end
