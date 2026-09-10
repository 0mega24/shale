-- rules.lua: window rules, ported from ~/.config/bspwm/bspwmrc's `bspc
-- rule -a` lines and the per-app-id `rules:` blocks in
-- ~/.config/picom/picom.conf (shale owns effects/animation directly now,
-- so those picom rules become shale rule() effect options instead of
-- picom config -- see docs/ipc.md §9/§12 in the shale tree).

local M = {}

-- name -> {spawn command, rule pattern, rule options}. Each scratchpad
-- profile is one logical unit: the command that creates the window and the
-- rule that recognizes it and pulls it out of the tiling tree belong
-- together, unlike bspwmrc which declared the spawn commands in one place
-- and their identifying rules in another.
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
	-- picom.conf: blur-background = true (global, opt-out via exclude list,
	-- not opt-in per app). config.lua's blur.enabled is just the master
	-- switch; shale's blur is per-window opt-in via rule(){blur=true}, so
	-- without this catch-all rule that switch has nothing to apply to and
	-- no window ever actually gets blurred. blur.exclude (config.lua) is
	-- where the picom-era per-app exclusions would go if any are needed.
	rule("*", {blur = true})

	for name, profile in pairs(scratch_profiles) do
		config("scratchpad.profile_" .. name, profile.cmd)
		-- No `locked=on` here (bspwmrc set it to stop the window from being
		-- accidentally tiled): unlike the bspwm scratchpad fork, shale's
		-- scratchpad windows are never inserted into the BSP tree at all
		-- (docs/ipc.md §10), so there's nothing for a lock flag to guard
		-- against in the first place.
		rule(profile.pattern, {state = "scratch"})
	end

	-- No polybar or skippy-xd rules here -- both were Xwayland-only
	-- (bspwmrc's `polybar:Polybar` dock rule, picom.conf's skippy-xd
	-- animation rule) and neither is autostarted anymore (see
	-- autostart.lua: quickshell replaces polybar; skippy-xd is dropped
	-- rather than run through Xwayland). shale's compiled-in "skippy"
	-- animation profile (src/animation_profile.c, derived from picom.conf's
	-- skippy-xd rule) still exists and is available to `profile()`/rules
	-- for whatever ends up being shale's native overview, once one exists.

	-- quickshell (autostart.lua: replaces polybar) is a layer-shell bar, so
	-- it's already covered by the rule("*", {blur=true}) catch-all above --
	-- this is just an explicit opt-in in case the catch-all is ever
	-- narrowed or quickshell needs a different blur treatment later.
	-- Pattern matches quickshell's wlr_layer_surface_v1 namespace the same
	-- way rule("Dunst", ...) below matches Dunst's; adjust if quickshell is
	-- configured with a different namespace.
	rule("quickshell", {blur = true})

	-- picom.conf's Dunst rule: slide-in/out from the right, 0.07s.
	rule("Dunst", {animation = "slide-right"})
	-- Covers a Dunst build with native wlr-layer-shell support too (no
	-- app-id/class on a layer surface, only a namespace -- docs/ipc.md §12).
	config("animation.layer.dunst", "slide-right")

	-- Rofi is a short-lived launcher overlay. Scaling its layer-shell box makes
	-- it sweep across the output, so use opacity-only entrance/exit fades.
	-- Keep both forms because builds can expose Rofi as either an ordinary
	-- toplevel identity or a layer-shell namespace.
	rule("*rofi*", {animation = "appear"})
	config("animation.layer.*rofi*", "appear")
end

return M
