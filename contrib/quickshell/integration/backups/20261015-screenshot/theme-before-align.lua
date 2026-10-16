-- Shale's color theme: config.lua reads every color and radius from here.
-- Snapshot of the Quickshell shell's "dynamic" palette taken 2026-10-15; the
-- two themes are independent, nothing regenerates this file. Edit freely.
local theme = {
    name       = "quickshell-dynamic-2026-10-15",
    light      = false,

    -- Palette (#RRGGBB)
    background = "#121419",
    surface    = "#1c1e24",
    raised     = "#262931",
    foreground = "#e8e9ed",
    muted      = "#acafb9",
    accent     = "#adbae0",
    on_accent  = "#000000",
    container  = "#323a53",
    border     = "#383a43",
    red        = "#ffa0b6",
    green      = "#b4c6a7",
    yellow     = "#ecd39a",
    shadow     = "#000000",
    shadow_alpha = 0.55,

    -- Shape (logical pixels)
    window_radius = 14,
    small_radius  = 10,
    radius        = 14,
    large_radius  = 20,
}

-- theme.alpha("#rrggbb", 0.5) -> "#rrggbb80"
function theme.alpha(color, a)
    return color .. string.format("%02x", math.floor(a * 255 + 0.5))
end

return theme
