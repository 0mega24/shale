-- config.lua: runtime settings, ported from ~/.config/bspwm/bspwmrc and the
-- effect-relevant bits of ~/.config/picom/picom.conf (shale replaces picom
-- entirely -- see .wiki/reference/ipc.md §9/§12 in the shale tree -- so picom itself
-- should NOT be started from autostart.lua once this is in place).
--
-- Deliberately NOT set here: animation.window_open/_close/_move/_resize
-- (the legacy flat-duration keys). animation.profile defaults to "default",
-- and shale's compiled-in "default" profile numbers (400ms open fade+scale
-- 0.6->1.0, 200ms hide, 200ms close fade+scale, 200ms linear geometry,
-- cubic-bezier(0.75,1.5,0.25,1.0) open / (0.5,1.25,0.75,0.9) close) were
-- themselves derived from this exact picom.conf's top-level `animations =`
-- block -- setting the legacy keys here would be redundant, and per
-- .wiki/reference/ipc.md §12 they can only ever *extend* a duration the profile
-- already drives, never add a track it omits.

local M = {}

function M.setup()
	config{
		-- bspwmrc: border_width/gap/colors (picom.conf has no border opinion --
		-- borders are shale's own, always were bspwm's).
		border_width = 2,
		window_gap = 4,
		window_gap_inner = 4,
		focused_border_color = "#808080",
		normal_border_color = "#505050",
		presel_feedback_color = "#FF00FF",
		presel_feedback_fill_alpha = 0.5,
		pointer_move_preview_color = "#FF00FF",
		pointer_move_preview_fill_alpha = 0.5,
		pointer_move_preview_empty_fill_alpha = 0.14,
		pointer_move_preview_empty_scale = 0.72,
		pointer_move_preview_fade_duration_ms = 100,
		pointer_move_preview_duration_ms = 140,
		-- Time allowed between a leader chord and its first table key.
		["bindings.chain_timeout_ms"] = 1000,
		-- Commands are one-shot. Positive values opt every press binding into
		-- compositor-side repeat, which is undesirable for launch/close actions.
		["bindings.repeat_delay_ms"] = 0,
		-- Directional h/j/k/l navigation stays on the current monitor.
		-- Set true to allow an unqualified direction to cross outputs;
		-- selector suffix `.local` remains desktop-only either way.
		["navigation.cross_monitor"] = false,
		split_ratio = 0.5,
		borderless_monocle = true,
		gapless_monocle = true,

		-- picom.conf: corner-radius = 12 (global), blur-method dual_kawase /
		-- blur-strength 4 / blur-background true. frame-opacity 0.8 was
		-- picom's *inactive-window* dim, which shale has no direct equivalent
		-- for yet (opacity.default here is the always-on default instead) --
		-- left at 1.0 rather than guessing; revisit if shale grows a focus-
		-- aware opacity split.
		["corner.radius"] = 12,
		["corner.sdf.enabled"] = true,
		["blur.enabled"] = true,
		["blur.strength"] = 4,

		-- scratchpad: bspwmrc's scratch_width_ratio/height_ratio and the
		-- default (unnamed) spawn command. Named profiles (term/notes/
		-- spotify) are declared alongside their rules in rules.lua, since
		-- each profile's spawn command and its `state=scratch` rule are the
		-- same logical unit.
		["scratch.width_ratio"] = 0.75,
		["scratch.height_ratio"] = 0.75,
		["scratchpad.spawn_command"] = "setsid alacritty --class shale-scratch",
		["scratchpad.default"] = "term",

		-- Native Expose view: all desktops on the focused monitor, using
		-- retained previews so clients and the BSP tree are not resized.
		["overview.filter"] = "all-desktops",
		["overview.action"] = "node -f {}",
		["overview.outer_gap"] = 32,
		["overview.inner_gap"] = 20,
		["overview.section_gap"] = 32,
		["overview.min_preview_short_edge"] = 48,
		["overview.max_preview_scale"] = 1.0,
		["overview.dim_color"] = "#000000A0",
		["overview.selection_color"] = "#FF00FFFF",
		["overview.selection_width"] = 4,

		-- idle.dim_color: kept at the shale default (#00000090); override
		-- here if the picom-era dim/lock look needs matching more closely.
	}
end

return M
