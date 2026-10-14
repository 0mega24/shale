-- monitors.lua: EDID-identity-keyed output profiles, workspace-group
-- roles, and paired cross-monitor workspaces for the laptop-plus-dock
-- setup (`shalec query -M --json` identities below captured 2026-09-11
-- with all three outputs live: built-in panel plus two Dell externals on
-- the dock). Supersedes autostart.lua's old
-- `shalec monitor focused -d 1 2 3 4 5 6 7 8 9 0`, which only ever
-- reached whichever monitor happened to be focused at startup and left
-- the two external panels with no ring of their own -- just the single
-- default "Desktop". See .wiki/reference/ipc.md §13 for the role/group model used
-- here, and .wiki/reference/configuration-and-features.md's "Structured Lua values"
-- table for the monitor() field reference.

local M = {}

-- Same 1-9,0 numbering as the old bspwmrc ring, applied to all three
-- outputs so desktop names line up across monitors for the paired groups
-- below (group members are `role:desktop` pairs, and pairing on matching
-- names keeps things easy to reason about).
M.WORKSPACES = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"}

local LAPTOP = "AU Optronics:0x3CAD:eDP-1"
local PRIMARY = "Dell Inc.:DELL S2725QC:FKN8S84"   -- DP-1, 3840x2160, dock
local SECONDARY = "Dell Inc.:DELL P2725DE:FV1LTC4" -- DP-3, 2560x1440, dock

function M.setup()
	-- Output profiles: identity-keyed so these survive replug/dock-port
	-- changes and hotplug re-enumeration rather than depending on
	-- enumeration order or which output happens to be focused at startup.
	-- Position/mode/left-to-right order match the live layout queried via
	-- `shalec query -M --json`.
	monitor(LAPTOP, {
		pos = {0, 0}, mode = "1920x1200", scale = 1,
		desktop = M.WORKSPACES, name = "laptop",
	})
	monitor(PRIMARY, {
		pos = {1920, 0}, mode = "3840x2160", scale = 1,
		desktop = M.WORKSPACES, name = "primary",
	})
	monitor(SECONDARY, {
		pos = {5760, 0}, mode = "2560x1440", scale = 1,
		desktop = M.WORKSPACES, name = "secondary",
	})

	-- Roles: the built-in panel never really goes away, so it just parks
	-- (default policy) if it's ever briefly lost. Both dock monitors
	-- collapse their desktop ring onto the laptop role the instant the
	-- dock disconnects, and auto-restore onto their own identity the
	-- instant it reconnects (.wiki/reference/ipc.md §13 `collapse` policy) --
	-- undocking stays a one-cable event instead of leaving desktops
	-- stranded on a dead output.
	role("laptop", {identity = LAPTOP, policy = "park"})
	role("primary", {identity = PRIMARY, policy = "collapse", fallback = "laptop"})
	role("secondary", {identity = SECONDARY, policy = "collapse", fallback = "laptop"})

	-- Paired workspaces: activating group N focuses desktop N on every
	-- currently-live monitor at once, so "workspace 3" means the same
	-- thing everywhere instead of only ever existing on whichever output
	-- happens to be focused. Members whose role has no live monitor are
	-- silently skipped (.wiki/reference/ipc.md §13), so this degrades cleanly to a
	-- single laptop-only ring when undocked.
	for _, name in ipairs(M.WORKSPACES) do
		group(name, {laptop = name, primary = name, secondary = name})
	end
end

return M
