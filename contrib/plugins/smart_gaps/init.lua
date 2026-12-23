-- No gap around a window that is alone on its subspace, and `gap` (8) pixels when there are more.
return function(options)
    local gap = options.gap or 8
    local now = {} -- the gap of each section

    local function update()
        local tiles = {}
        for _, window in pairs(shale.get("window")) do
            if window.section and window.mode == "tiled" then
                tiles[window.section] = (tiles[window.section] or 0) + 1
            end
        end
        for id, section in pairs(shale.get("section")) do
            local want = (tiles[id] or 0) > 1 and gap or 0
            if now[id] ~= want then
                now[id] = want
                shale.run("config", "-w", section.name, "window_gap", want)
            end
        end
    end

    on("window", function(new, old)
        if not new or not old or new.section ~= old.section or new.mode ~= old.mode then
            update()
        end
    end)
end
