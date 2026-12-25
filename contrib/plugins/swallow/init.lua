-- SPDX-License-Identifier: BSD-2-Clause
-- A program that is started from a terminal takes the place of the terminal, which is minimized and comes back when the program
-- closes. Only one that the terminal waits for: with `&` the terminal stays.
local TERMINALS = {
    "foot", "footclient", "kitty", "Alacritty", "com.mitchellh.ghostty", "org.wezfurlong.wezterm", "org.gnome.Ptyxis",
    "org.gnome.Console", "org.gnome.Terminal", "org.kde.konsole", "XTerm", "URxvt", "st-256color",
}

local function set_of(list)
    local set = {}
    for _, name in ipairs(list) do
        set[name] = true
    end
    return set
end

-- The parent of a process, and whether its terminal waits for it. The name in the line can have spaces and brackets.
local function read_process(pid)
    local file = io.open("/proc/" .. pid .. "/stat")
    local line = file and file:read("*a") or ""
    if file then
        file:close()
    end
    local parent, group, front = line:match("^.*%) %a (%d+) (%d+) %-?%d+ %-?%d+ (%-?%d+)")
    return tonumber(parent) or 0, group ~= nil and group == front
end

return function(options)
    local terminals, skip = set_of(options.terminals or TERMINALS), set_of(options.skip or {})
    local hosts = {} -- the minimized terminal of each window that took a place
    local minimized = {} -- by terminal: what it was then
    local maximized = {} -- by window, also in the turn in which a new tile ends it
    local focused -- before the change that a hook tells of

    local function node(id, ...)
        shale.run("node", id, ...)
    end
    -- For what shale can refuse, as without room.
    local function try(id, ...)
        return (pcall(shale.run, "node", id, ...))
    end

    -- The one that waits for the program. One process can have many windows, as `foot --server`: then it is the one that had
    -- the focus.
    local function find_terminal(program, fits)
        local pid, waits = read_process(program.pid)
        local by_pid = {}
        for id, window in pairs(shale.get("window")) do
            if terminals[window.app_id] and window.pid ~= 0 and id ~= program.id and fits(window) then
                by_pid[window.pid] = (id == focused or id == hosts[focused or 0]) and window or by_pid[window.pid] or window
            end
        end
        while waits and pid > 1 do
            if by_pid[pid] then
                return by_pid[pid]
            end
            pid = read_process(pid)
        end
    end

    -- As it is now: shale.get does not have what this function did so far.
    local function read_box(id)
        local box = {}
        local text = shale.run("query", "-T", "-n", id):match('"box":%s*(%b{})')
        for key, value in text:gmatch('"(%a+)":%s*(-?%d+)') do
            box[key] = tonumber(value)
        end
        return box
    end
    local function set_box(id, box) -- of a floating one
        local now = read_box(id)
        try(id, "-z", "right", box.width - now.width, 0)
        try(id, "-z", "bottom", 0, box.height - now.height)
        try(id, "-v", box.x - now.x, box.y - now.y)
    end

    -- On a canvas it lies beside the hole that the terminal leaves, and moves to the near side of it. So that it pushes no
    -- other window away, it gets smaller before that, and larger after it.
    local function fill_spot(id, from, to)
        local dx, dy = to.width - from.width, to.height - from.height
        local beside = from.x >= to.x + to.width or to.x >= from.x + from.width
        local west, north = beside and from.x > to.x, not beside and from.y > to.y
        try(id, "-z", "right", math.min(dx, 0), 0)
        try(id, "-z", "bottom", 0, math.min(dy, 0))
        try(id, "-v", beside and (west and "west" or "east") or north and "north" or "south")
        try(id, "-z", west and "left" or "right", math.max(dx, 0) * (west and -1 or 1), 0)
        try(id, "-z", north and "top" or "bottom", 0, math.max(dy, 0) * (north and -1 or 1))
    end

    local function shares_column(terminal, box)
        for id, window in pairs(shale.get("window")) do
            if id ~= terminal.id and window.state ~= "floating" and window.subspace == terminal.subspace and read_box(id).x == box.x then
                return true
            end
        end
    end

    -- Both lie over the state, and can be there at once.
    local function is_filled(window)
        return window.fullscreen or window.maximized
    end
    local function fill(id, was)
        for _, over in ipairs({ "maximized", "fullscreen" }) do
            if was[over] then
                node(id, "-t", over)
            end
        end
    end

    local function take_cell(program, terminal, from, to) -- the last two are their boxes
        local in_row = shale.run("query", "-T", "-n", terminal.id):find('"tabs"', 1, true)
        if in_row and try(program.id, "--tab", terminal.id) then
            node(terminal.id, "-t", "floating")
            return true
        end
        local layout = shale.get("subspace")[terminal.subspace].layout
        local in_column = layout == "columns" and shares_column(terminal, to)
        if not (in_column and try(program.id, "-D", terminal.id, "south") or try(program.id, "-n", terminal.id)) then
            return false
        end
        node(terminal.id, "-t", "floating") -- it keeps its cell, without the space
        if layout == "canvas" then
            fill_spot(program.id, from, to)
        elseif layout == "columns" and not in_column then
            try(program.id, "-z", "right", to.width - from.width, 0)
        end
        return true
    end

    local function minimize(terminal, program)
        local focus = shale.get("focus").window
        if is_filled(terminal) then
            node(terminal.id, "-t", terminal.state) -- ends both
        end
        local from, to = read_box(program.id), read_box(terminal.id)
        if terminal.state == "floating" then
            node(program.id, "-t", "floating")
            set_box(program.id, to)
        elseif not take_cell(program, terminal, from, to) then
            fill(terminal.id, terminal)
            return
        end
        hosts[program.id] = terminal.id
        local was = { state = terminal.state, fullscreen = terminal.fullscreen, maximized = maximized[terminal.id] }
        minimized[terminal.id] = was
        node(terminal.id, "-g", "minimized=on")
        fill(program.id, was)
        if terminal.state ~= "floating" then
            set_box(terminal.id, read_box(program.id)) -- its text does not wrap anew, and it does not fly in when it comes back
        end
        focused = (not focus or focus == terminal.id) and program.id or focus
        node(focused, "-f")
    end

    local function show(id, was, program)
        minimized[id] = nil
        local terminal = shale.get("window")[id]
        if not terminal then
            return
        end
        if program and program.subspace and program.subspace ~= terminal.subspace then
            node(id, "-w", ("0x%x"):format(program.subspace))
        end
        if program and terminal.state == "floating" and not is_filled(program) then
            set_box(id, program.box)
        end
        node(id, "-g", "minimized=off")
        if was.state ~= "floating" then
            node(id, "-t", was.state)
        end
        fill(id, was)
        if program and focused == program.id then
            node(id, "-f")
            focused = id
        end
    end

    local function is_minimized(window)
        return table.concat(window.flags, " "):find("minimized", 1, true) ~= nil
    end

    -- It was minimized for a program when shale crashed, and the plugin `restore` has brought it back like that.
    local function show_restored(id)
        shale.after(10, function()
            local window = shale.get("window")[id]
            if window and window.state == "floating" and is_minimized(window) and not minimized[id] then
                show(id, { state = "tiled" })
            end
        end)
    end

    on("window", function(new, old)
        if new and new.maximized or not new then
            maximized[(new or old).id] = new and true
        elseif old and old.maximized then
            shale.after(10, function()
                maximized[new.id] = nil
            end)
        end
        if new and not old and terminals[new.app_id] then
            show_restored(new.id)
        end
        if new and not old and new.state == "tiled" and not new.parent and not skip[new.app_id] then
            local subspaces = shale.get("subspace")
            local function workspace_of(window)
                return window.subspace and subspaces[window.subspace].workspace
            end
            local terminal = find_terminal(new, function(window)
                return minimized[window.id] or workspace_of(window) == workspace_of(new) and not is_minimized(window)
            end)
            if terminal and minimized[terminal.id] then
                hosts[new.id] = terminal.id -- it comes back after the last one
            elseif terminal then
                minimize(terminal, new)
            end
        elseif not new then
            local id = hosts[old.id]
            hosts[old.id] = nil
            for program, host in pairs(hosts) do
                if host == old.id then
                    hosts[program] = nil
                end
                id = host ~= id and id or nil -- another program of it is still there
            end
            if id and minimized[id] then
                show(id, minimized[id], old)
            end
            minimized[old.id] = nil
        elseif minimized[new.id] and not is_minimized(new) then -- the user has shown it
            show(new.id, minimized[new.id])
        end
    end)
    on("focus", function(new)
        focused = new.window
    end)

    -- A reload forgets which terminal waits for which program. That one was fullscreen or maximized is lost.
    shale.after(10, function()
        focused = shale.get("focus").window
        for id, window in pairs(shale.get("window")) do
            maximized[id] = window.maximized or nil
            local terminal = find_terminal(window, function(other)
                return other.state == "floating" and is_minimized(other)
            end)
            if terminal then
                hosts[id] = terminal.id
                minimized[terminal.id] = { state = window.state == "floating" and "floating" or "tiled" }
                if not is_filled(window) then
                    set_box(terminal.id, window.box)
                end
            end
        end
    end)
end
