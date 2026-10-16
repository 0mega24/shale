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
    rule("*quickshell*", {blur = false})
    config("animation.layer.quickshell*", "none")

    rule("Dunst", {animation = "slide-right"})
    config("animation.layer.dunst", "slide-right")
    rule("*rofi*", {animation = "appear"})
    config("animation.layer.*rofi*", "appear")
    -- Catch-all effects stay last so app overrides win.
    rule("*", {blur = true})
end

return M
