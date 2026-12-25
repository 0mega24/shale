-- SPDX-License-Identifier: BSD-2-Clause
-- Quiet time: `shalec lua quiet 25` gives 25 minutes. The windows without the focus are dimmed, and a new one waits on the
-- workspace `later`, which the config declares: `workspace("later", {"any"})`. At the end, or with a second call, all of
-- them come back.
return function(options)
    local later = options.workspace or "later"
    local dim = "dim_unfocused.strength"
    local stop -- ends the timer; nil while there is no quiet time

    local function find_later()
        for id, subspace in pairs(shale.get("subspace")) do
            if subspace.name == later then
                return id
            end
        end
    end

    local function bring_back()
        stop = nil
        local waiting = find_later()
        if not waiting then
            return
        end
        local before = shale.run("config", "-w", later, dim)
        if before ~= "" and before ~= shale.run("config", dim) then -- else no quiet time ran
            shale.run("config", dim, before)
            shale.run("config", "-w", later, dim, "")
        end
        if shale.get("focus").subspace == waiting then
            shale.run("subspace", "-f", "prev")
        end
        for id, window in pairs(shale.get("window")) do
            if window.subspace == waiting then
                shale.run("node", id, "-w", "focused")
            end
        end
    end

    local function finish()
        stop()
        bring_back()
        shale.spawn(options.done or "notify-send 'The quiet time is over'")
    end

    command("quiet", function(args)
        if stop then
            finish()
            return "the quiet time is over"
        end
        assert(find_later(), 'quiet needs the line workspace("' .. later .. '", {"any"})')
        local minutes = assert(tonumber(args[1] or options.minutes or 25), "quiet takes a number of minutes")
        stop = shale.after(minutes * 60000, finish)
        -- The workspace keeps the old value, also through a reload.
        shale.run("config", "-w", later, dim, shale.run("config", dim))
        shale.run("config", dim, options.dim or 0.5)
        return "quiet for " .. minutes .. " minutes"
    end)

    on("window", function(new, old)
        -- A dialog floats and stays.
        if stop and new and not old and new.visible and new.state == "tiled" and new.subspace ~= find_later() then
            shale.run("node", new.id, "-w", later)
        end
    end)

    -- A reload ended the timer of the old config, and its windows still wait.
    shale.after(10, function()
        if not stop then
            bring_back()
        end
    end)
end
