-- idle.lua: native replacement for startup.sh's `xss-lock -- ~/.config/
-- i3lock/lock.sh` (.wiki/reference/ipc.md's `idle_state` event / Stage 4c). xss-lock
-- had no explicit timeout of its own -- it locked whenever the X server's
-- own screensaver-idle signal fired, which was configured (if at all)
-- somewhere else (xset s, a DE setting) that isn't in this tree. The
-- timeouts below are therefore new numbers, not ported from anything;
-- adjust freely.
--
-- No lock stage here on purpose: the old i3lock-based lock.sh is an X11
-- client (only reachable via Xwayland, and not a real ext-session-lock-v1
-- lock even then -- just a fullscreen X11 keyboard/pointer grab). Install
-- swaylock and add a stage like
--   {timeout_ms = 5 * 60 * 1000, action = "swaylock"}
-- for an actual compositor-level lock that also covers native Wayland
-- clients; there's nothing to wire up on shale's side beyond that, since
-- any non-"dim" action string already just spawns as a shell command.

local M = {}

function M.setup()
	idle{
		{timeout_ms = .5 * 60 * 1000, action = "dim"},
		{timeout_ms = 15 * 60 * 1000, action = "systemctl suspend"},
	}
end

return M
