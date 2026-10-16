-- Shale's color theme: config.lua reads every color and radius from here.
-- Started from the Quickshell shell's palette (2026-10-15), then aligned: every
-- color shares hue 225, neutrals share one saturation with even lightness
-- steps, and red/green/yellow share saturation and lightness. The two themes
-- are independent; nothing regenerates this file. Edit freely.
local theme = {
    name       = "quickshell-dynamic-2026-10-15",
    light      = false,

    -- Palette (#RRGGBB)
    background = "#111318",
    surface    = "#1a1c23",
    raised     = "#22262f",
    foreground = "#e7e9ee",
    muted      = "#a2a8b9",
    focused    = "#7085c2", -- focused window border (darker accent)
    accent     = "#aebae0",
    on_accent  = "#151d32",
    container  = "#353e5a",
    border     = "#2f3441",
    red        = "#e79da9",
    green      = "#b6e79d",
    yellow     = "#e7d09d",
    -- Dimming overlays must be black: a tinted overlay lifts dark pixels
    -- toward grey (washed out) instead of darkening them.
    dim        = "#000000",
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
