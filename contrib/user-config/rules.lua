-- Patterns: APP[:INSTANCE[:TITLE]] globs. Specific rules go before catch-alls.
local M = {}

local scratch_profiles = {
    term = {
        cmd = "setsid alacritty --class shale-scratch-term --title scratch-term",
        pattern = "shale-scratch-term",
    },
    notes = {
        cmd = "setsid alacritty --class shale-scratch-notes --title scratch-notes",
        pattern = "shale-scratch-notes",
    },
    firefox = {
        cmd = "setsid env MOZ_APP_REMOTINGNAME=scratchpad firefox --no-remote -P scratchpad",
        pattern = "scratchpad:Navigator", -- Firefox's WM_CLASS under MOZ_APP_REMOTINGNAME=scratchpad
    },
    spotify = {
        cmd = "setsid spotify",
        pattern = "Spotify:spotify",
    },
}

function M.setup()
    for name, profile in pairs(scratch_profiles) do
        config("scratchpad.profile_" .. name, profile.cmd)
        rule(profile.pattern, {state = "scratch"})
    end

    rule("flameshot", {focus = true, animation = "none", blur = false})
    -- slurp's selection overlay (layer namespace "selection"): it must map
    -- instantly and stay sharp, otherwise the catch-all blur below smears the
    -- desktop being selected (see shale/test/screenshot_workflow.py).
    profile("selection", {open = {duration_ms = 0}, close = {duration_ms = 0}})
    config("animation.layer.selection", "selection")
    rule("selection", {blur = false})
    -- Shell surfaces are full-screen layers with translucent panels: blur
    -- only behind their visible pixels (the bar, drawers, toasts), never the
    -- transparent rest. Wallpaper, spacers and the screenshot freeze opt out.
    rule("quickshell-wallpaper", {blur = false})
    rule("quickshell-spacer", {blur = false})
    rule("quickshell-shadow", {blur = false})
    rule("quickshell-screenshot", {blur = false})
    rule("quickshell-dashboard-content", {blur = false})
    rule("quickshell-input-catcher", {blur = false})
    rule("*quickshell*", {blur = true, blur_ignore_transparent = true})
    config("animation.layer.quickshell*", "none")

    rule("Dunst", {animation = "slide-right"})
    config("animation.layer.dunst", "slide-right")
    rule("*rofi*", {animation = "appear"})
    config("animation.layer.*rofi*", "appear")
    -- Catch-all effects stay last so app overrides win.
    rule("*", {blur = true})
end

return M
