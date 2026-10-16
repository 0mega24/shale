-- Monitor identities: shalec query -M --json. Scale must be a whole number.
local M = {}

M.WORKSPACES = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"}

local LAPTOP = "AU Optronics:0xA195:eDP-1"
local PRIMARY = "Dell Inc.:DELL S2725QC:FKN8S84"   -- DP-1, 3840x2160, dock
local SECONDARY = "Dell Inc.:DELL P2725DE:FV1LTC4" -- DP-3, 2560x1440, dock

function M.setup()
    monitor(LAPTOP, {
        pos = {0, 0}, mode = "1920x1200", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "laptop",
    })
    monitor(PRIMARY, {
        pos = {1920, 0}, mode = "3840x2160", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "primary",
    })
    monitor(SECONDARY, {
        pos = {5760, 0}, mode = "2560x1440", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "secondary",
    })

    -- Dock desktops collapse onto laptop and restore on reconnect.
    role("laptop", {identity = LAPTOP, policy = "park"})
    role("primary", {identity = PRIMARY, policy = "collapse", fallback = "laptop"})
    role("secondary", {identity = SECONDARY, policy = "collapse", fallback = "laptop"})

    for _, name in ipairs(M.WORKSPACES) do
        group(name, {laptop = name, primary = name, secondary = name})
    end
end

return M
