-- SPDX-License-Identifier: BSD-2-Clause
-- No gap around a window that is alone on its subspace, and `gap` (8) pixels when there are more.
return function(options)
    local gap = options.gap or 8
    local now = {} -- the gap of each subspace

    local function update()
        local tiles = {}
        for _, window in pairs(shale.get("window")) do
            if window.subspace and window.state == "tiled" then
                tiles[window.subspace] = (tiles[window.subspace] or 0) + 1
            end
        end
        for id, subspace in pairs(shale.get("subspace")) do
            local want = (tiles[id] or 0) > 1 and gap or 0
            if now[id] ~= want then
                now[id] = want
                shale.run("config", "-w", subspace.name, "outer_gap", want)
            end
        end
    end

    on("window", function(new, old)
        if not new or not old or new.subspace ~= old.subspace or new.state ~= old.state then
            update()
        end
    end)
end
