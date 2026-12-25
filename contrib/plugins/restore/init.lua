-- SPDX-License-Identifier: BSD-2-Clause
-- After a login the programs of the last session start again, and each window goes to its old place. The file
-- $XDG_STATE_HOME/shale/restore/a or b has a line for each window, and no title.
local SAVE_MS = 2000 -- after a change
local SETTLE = 5 -- seconds after a window of a program, in which it can open more of them, or close it and open its real one
local SAFE_MS = 60000 -- shale lives so long after the restore: then no program of it brings shale down

-- The words of an Exec line, as the desktop entry specification has them, without the codes for files and names.
local function words_of(exec)
    local words, word, quoted, i = {}, nil, false, 1
    while i <= #exec do
        local c = exec:sub(i, i)
        if c == '"' then
            quoted = not quoted
            word = word or ""
        elseif c == "\\" and quoted then
            i = i + 1
            word = word .. exec:sub(i, i)
        elseif c == "%" and not quoted then
            i = i + 1
            if exec:sub(i, i) == "%" then
                word = (word or "") .. "%"
            end
        elseif c:find("%s") and not quoted then
            words[#words + 1] = word
            word = nil
        else
            word = (word or "") .. c
        end
        i = i + 1
    end
    words[#words + 1] = word
    return not quoted and words or {}
end

local function quote(word)
    return "'" .. word:gsub("'", "'\\''") .. "'"
end

-- The command of a desktop file, or nil. shale.spawn has a shell, which gets each word in quotes.
local function command_in(path)
    local file = io.open(path)
    if not file then
        return nil
    end
    local group, exec, terminal
    for line in file:lines() do
        group = line:match("^%[(.*)%]") or group
        if group == "Desktop Entry" then
            exec = exec or line:match("^Exec%s*=%s*(.*)")
            terminal = terminal or line:match("^Terminal%s*=%s*true")
        end
    end
    file:close()
    local words = words_of((exec or ""):gsub("\\(.)", { s = " ", t = "\t", ["\\"] = "\\" }))
    if terminal or #words == 0 then
        return nil
    end
    for i, word in ipairs(words) do
        words[i] = quote(word)
    end
    return "exec " .. table.concat(words, " ")
end

-- A program chooses its app id itself, so it must not lead to a file elsewhere.
local function find_command(app)
    if app:find("/", 1, true) or app:sub(1, 1) == "." then
        return nil
    end
    local function folders(name, default)
        local value = os.getenv(name)
        return value and value ~= "" and value or default
    end
    local data = folders("XDG_DATA_HOME", (os.getenv("HOME") or "") .. "/.local/share")
        .. ":"
        .. folders("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
    for folder in data:gmatch("[^:]+") do
        for _, name in ipairs({ app, app:lower() }) do
            local command = command_in(folder .. "/applications/" .. name .. ".desktop")
            if command then
                return command
            end
        end
    end
end

return function(options)
    local programs, wait, give_up = options.programs or {}, options.wait or 3, options.give_up or 60
    local skip = {}
    for _, app in ipairs(options.skip or {}) do
        skip[app] = true
    end
    local state = os.getenv("XDG_STATE_HOME")
    state = state and state ~= "" and state or os.getenv("HOME") .. "/.local/state"
    local folder = state .. "/shale/restore/"
    -- Lua sets no mode, so the files are there before they are written. `mark` has a text during a restore,
    -- and "started" from its first program on.
    os.execute("umask 077; mkdir -p " .. quote(folder) .. " && cd " .. quote(folder) .. " && touch a b mark && chmod 600 a b mark")

    local number, saved = 0, "" -- of the newest file
    local waiting -- the places by app id during the restore, else nil
    local order = {} -- its app ids
    local follows, due = false, false -- changes are saved; a save comes
    local owns = false -- the files are of this session

    local function write(name, text)
        local file = io.open(folder .. name, "r+") -- a new file would have another mode
        if file then
            file:close()
            file = io.open(folder .. name, "w")
        end
        if file then
            file:write(text)
            file:close()
        end
    end

    local function read(name)
        local file = io.open(folder .. name)
        local text = ""
        if file then
            for line in file:lines() do
                text = text .. line .. "\n"
            end
            file:close()
        end
        return text
    end

    -- The number of its row of tabs, and its place in it. The stream has only the rows that a monitor shows.
    local function read_rows()
        local rows, count = {}, 0
        for id, window in pairs(shale.get("window")) do
            local row = not rows[id] and window.state ~= "floating" and shale.run("query", "-T", "-n", id):match('"tabs":%[(.-)%]')
            if row then
                count = count + 1
                local place = 0
                for tab in row:gmatch("0x%x+") do
                    rows[tonumber(tab)] = { count, place }
                    place = place + 1
                end
            end
        end
        return rows
    end

    -- Two files in turn: a crash in the middle leaves the other one whole.
    local function save()
        due = false
        local subspaces, monitors, list = shale.get("subspace"), shale.get("monitor"), {}
        local rows = read_rows()
        for id, window in pairs(shale.get("window")) do
            local subspace = subspaces[window.subspace]
            if subspace and not window.parent and window.app_id ~= "" and not (window.app_id .. subspace.name):find("%c") then
                local monitor, box = monitors[window.monitor], window.box
                local place = "0 0 0 0"
                if window.state == "floating" and monitor and not window.fullscreen then
                    place = ("%d %d %d %d"):format(box.x - monitor.box.x, box.y - monitor.box.y, box.width, box.height)
                end
                local flags = { window.fullscreen and "fullscreen" or nil }
                for _, flag in ipairs(window.flags) do
                    if flag == "sticky" or flag == "minimized" then
                        flags[#flags + 1] = flag
                    end
                end
                local line = { window.app_id, subspace.name, monitor and monitor.name or "", window.state, table.concat(flags, " "), place }
                line = table.concat(line, "\t")
                local row = rows[id]
                list[#list + 1] = { workspace = subspace.name, x = box.x, y = box.y, row = row and row[1] or 0, place = row and row[2] or 0, id = id, line = line }
            end
        end
        -- The order in the tree, when each new window halved the one before it.
        table.sort(list, function(a, b)
            for _, key in ipairs({ "workspace", "x", "y", "row", "place" }) do
                if a[key] ~= b[key] then
                    return a[key] < b[key]
                end
            end
            return a.id < b.id
        end)
        local text, count, row = "", 0, 0
        for _, window in ipairs(list) do
            text = text .. window.line
            if window.row > 0 then -- counted anew: the same windows are the same text
                count, row = window.row == row and count or count + 1, window.row
                text = text .. ("\t%d %d"):format(count, window.place)
            end
            text = text .. "\n"
        end
        if text ~= saved then
            number, saved = number + 1, text
            write(number % 2 == 0 and "a" or "b", number .. "\n" .. text .. "end\n")
        end
    end

    local function save_soon()
        if follows and not due then
            due = true
            shale.after(SAVE_MS, save)
        end
    end

    local function load()
        for _, name in ipairs({ "a", "b" }) do
            local count, text = read(name):match("^(%d+)\n(.*)end\n$")
            if count and tonumber(count) > number then
                number, saved = tonumber(count), text
            end
        end
    end

    -- The box comes after the state, when the window floats.
    local function set_box(id, place)
        local window = shale.get("window")[id]
        local monitor = window and shale.get("monitor")[window.monitor]
        if monitor then
            shale.run("node", id, "-z", "right", place.width - window.box.width, 0)
            shale.run("node", id, "-z", "bottom", 0, place.height - window.box.height)
            shale.run("node", id, "-v", monitor.box.x + place.x - window.box.x, monitor.box.y + place.y - window.box.y)
        end
    end

    local taken = {} -- app and place by window

    -- Each tab goes to those of its row that are there. A window without a row leaves the one that it opened in.
    local function join_row(id, place)
        local before, after
        for other, was in pairs(taken) do
            if other ~= id and place.row and was.place.row == place.row then
                if was.place.order > place.order then
                    after = other
                elseif not before or was.place.order > taken[before].place.order then
                    before = other
                end
            end
        end
        if not (before or after) then
            pcall(shale.run, "node", id, "--untab")
        elseif pcall(shale.run, "node", id, "--tab", before or after) and not before then
            shale.run("node", id, "--tab-order", 0)
        end
    end

    local function put(window, place)
        local monitors, target = shale.get("monitor"), nil
        for id, subspace in pairs(shale.get("subspace")) do
            if subspace.name == place.workspace then
                local monitor = monitors[subspace.monitor]
                target = (not target or monitor and monitor.name == place.monitor) and id or target
            end
        end
        if target and target ~= window.subspace then
            shale.run("node", window.id, "-w", ("0x%x"):format(target))
        end
        if place.state ~= window.state then
            shale.run("node", window.id, "-t", place.state)
        end
        join_row(window.id, place)
        for flag in place.flags:gmatch("%a+") do
            flag = flag == "hidden" and "minimized" or flag -- in a file of before 2026-12-24
            if flag == "fullscreen" then
                shale.run("node", window.id, "-t", flag)
            else
                shale.run("node", window.id, "-g", flag .. "=on")
            end
        end
        if place.width > 0 then
            shale.after(10, function()
                set_box(window.id, place)
            end)
        end
    end

    local now, settled = 0, 0 -- seconds of the restore, and when its last window is no longer new

    -- The place on the workspace of that name, else the first one.
    local function take(window, workspace)
        local app = waiting[window.app_id]
        if window.parent or not app or #app.places == 0 then
            return nil
        end
        local index = 1
        for i = #app.places, 1, -1 do
            index = app.places[i].workspace == workspace and i or index
        end
        local place = table.remove(app.places, index)
        taken[window.id] = { app = app, place = place }
        app.start_at, settled = now + SETTLE, now + SETTLE
        return place
    end

    -- It was the first window of a program that opens another one, so its place starts no new copy.
    local function give_back(id)
        local was = taken[id]
        if was then
            was.place.used = true
            table.insert(was.app.places, 1, was.place)
            taken[id] = nil
        end
    end

    local function finish()
        waiting, follows = nil, true
        save_soon()
        shale.after(SAFE_MS, function()
            write("mark", "")
        end)
    end

    -- One copy of each program, and the next one only when a window came and a place is still free: a browser opens all
    -- of its windows itself, a terminal one.
    local marked = false
    local function tick()
        now = now + 1
        local free = false
        for _, app in pairs(waiting) do
            free = free or #app.places > 0
        end
        if now >= give_up or not free and now >= settled then
            finish()
            return
        end
        shale.after(1000, tick)
        for _, name in ipairs(order) do
            local app = waiting[name]
            local place = app.places[#app.places] -- the used ones are in front
            if app.command and place and not place.used and now >= app.start_at then
                app.start_at = math.huge
                if not marked then
                    marked = true
                    write("mark", "started\n")
                end
                shale.spawn("sync " .. quote(folder .. "mark") .. "; " .. app.command) -- a frozen machine keeps it
            end
        end
    end

    local function begin()
        for _, monitor in pairs(shale.get("monitor")) do
            if monitor.connector:find("^WL%-") or monitor.connector:find("^X11%-") then
                return -- in a window of another session, which has the same file
            end
        end
        owns = true
        load()
        local reload, mark = shale.get("session").config.loads > 1, read("mark")
        if saved == "" or reload and mark == "" then
            finish()
            return
        end
        local crashed = mark == "started\n"
        local starts = not crashed and (not reload or mark == "waits\n") -- no program started before this reload
        if mark == "" then
            write("mark", "waits\n")
        end
        if crashed and not reload then
            io.stderr:write("restore: the last session ended while its programs started, so none starts now\n")
        end
        waiting = {}
        local line = "([^\t\n]+)\t([^\t\n]+)\t([^\t\n]*)\t([%a_]+)\t([%a ]*)\t(%-?%d+) (%-?%d+) (%d+) (%d+)\t?(%d*) ?(%d*)\n"
        for name, workspace, monitor, state, flags, x, y, width, height, row, order_in_row in saved:gmatch(line) do
            if not waiting[name] then
                local command = starts and not skip[name] and (programs[name] or find_command(name)) or nil
                waiting[name] = { places = {}, start_at = wait, command = command }
                order[#order + 1] = name
            end
            local places = waiting[name].places
            places[#places + 1] = {
                workspace = workspace, monitor = monitor, state = state, flags = flags,
                x = tonumber(x), y = tonumber(y), width = tonumber(width), height = tonumber(height),
                row = tonumber(row), order = tonumber(order_in_row),
            }
        end
        for _, window in pairs(shale.get("window")) do
            local subspace = shale.get("subspace")[window.subspace]
            local place = take(window, subspace and subspace.name)
            if place and not reload then -- in the middle of a restore it is in its place
                local done, message = pcall(put, window, place) -- the rest comes back without it
                if not done then
                    io.stderr:write("restore: ", tostring(message), "\n")
                end
            end
        end
        shale.after(1000, tick)
    end

    on("window", function(new, old)
        if waiting and not old then
            local place = take(new)
            if place then
                put(new, place)
            end
        elseif waiting and not new then
            give_back(old.id)
        end
        save_soon()
    end)
    -- No crash. It saves nothing: a logout can close windows before it ends shale.
    on("exit", function()
        if owns then
            write("mark", "")
        end
    end)
    shale.after(10, begin)
end
