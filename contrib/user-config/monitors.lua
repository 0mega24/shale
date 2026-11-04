-- Monitor identities: shalec query -M --json. Scale must be a whole number.
local M = {}

M.WORKSPACES = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"}

local LAPTOP = "AU Optronics:0xA195:eDP-1"
local PRIMARY = "Dell Inc.:DELL S2725QC:FKN8S84"   -- DP-1, 3840x2160, dock
local CRT = "Sanyo Electric Co.,Ltd.:SANYO HDTV:0x00010000" -- HDMI-A-1
local SECONDARY = "Dell Inc.:DELL P2725DE:FV1LTC4" -- DP-3, 2560x1440, dock

function M.setup()
    -- Keep the CRT left of the laptop without negative Xwayland coordinates.
    monitor(LAPTOP, {
        pos = {1280, 0}, mode = "1920x1200", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "laptop",
    })
    monitor(PRIMARY, {
        pos = {3200, 0}, mode = "3840x2160", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "primary",
    })
    monitor(SECONDARY, {
        pos = {7040, 0}, mode = "2560x1440", scale = 1,
        transform = "normal", enabled = true,
        desktop = M.WORKSPACES, name = "secondary",
    })

    monitor(CRT, {
        pos = {0, 480}, mode = "1280x720@60", scale = 1,
        transform = "normal", enabled = true,
        desktop = {"11"}, name = "crt",
    })
    -- CRT overscan compensation, in logical pixels. Set each edge by eye.
    for _, edge in ipairs({"top", "right", "bottom", "left"}) do
        config_for(CRT, "underscan." .. edge, 40)
    end

    -- Dock desktops collapse onto laptop and restore on reconnect.
    role("crt", {identity = CRT, policy = "park"})
    role("laptop", {identity = LAPTOP, policy = "park"})
    role("primary", {identity = PRIMARY, policy = "collapse", fallback = "laptop"})
    role("secondary", {identity = SECONDARY, policy = "collapse", fallback = "laptop"})

    group("11", {crt = "11"})
    for _, name in ipairs(M.WORKSPACES) do
        group(name, {laptop = name, primary = name, secondary = name})
    end
end

return M
