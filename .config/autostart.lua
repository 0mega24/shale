-- autostart.lua: ported from ~/.config/scripts/startup/startup.sh (run
-- once by autostart{} at session startup, never again on a SIGUSR1
-- reload -- docs/roadmap.md Stage 4b), with every X11-specific piece
-- dropped rather than carried over as an Xwayland client:
--   - picom: shale IS the compositor and owns effects/animation itself
--     now (config.lua/rules.lua); running picom alongside it would fight
--     shale for the same window decorations.
--   - the picom-monocle-props.sh helper: only existed to expose the
--     current layout to picom via an X property. shale's monocle mode is
--     native (desktop -l monocle, borderless_monocle/gapless_monocle in
--     config.lua), nothing external needs to observe it.
--   - xss-lock: idle.lua's idle{} is the native replacement (docs/ipc.md's
--     `idle_state` event / Stage 4c).
--   - polybar: replaced with quickshell below (a native Wayland shell, not
--     an Xwayland client) rather than left running as one.
--   - skippy-xd: dropped entirely rather than run through Xwayland; shale
--     has no built-in overview yet (see prd-overview-mission-control.md in
--     the shale tree for the planned native replacement), and rules.lua no
--     longer carries its animation-matching rule either.

local M = {}

function M.setup()
	-- desktop ring: bspwmrc's `bspc monitor eDP-1 -d 1 2 3 4 5 6 7 8 9 0`.
	-- This runs as a plain shell command against the focused (only, on a
	-- single laptop panel) monitor rather than a Lua monitor(identity, ...)
	-- declaration, because the panel's EDID identity isn't known ahead of
	-- time from this file. Once it's known (`shalec query -M --json` after
	-- first boot shows "identity":{"make":...,"model":...,"serial":...}),
	-- switching to `monitor("<MAKE>:<MODEL>:<SERIAL>", {desktop = {...}})`
	-- in config.lua would make it replug/dock-port stable -- not that it
	-- matters much for a panel that never moves ports.
	-- Initialize the next monitor too. With one monitor, `next` wraps back to
	-- `focused`, so the second reset is harmless.
	autostart("shalec monitor focused -d 1 2 3 4 5 6 7 8 9 0 && shalec monitor next -d 1 2 3 4 5 6 7 8 9 0")

	-- touchpad gestures. Reads libinput directly (not X11), but its default
	-- gesture ACTIONS (wmctrl/xdotool-based workspace/window switching)
	-- target X11 -- verify it still does something useful here before
	-- relying on it; its action config likely needs repointing at `shalec`
	-- equivalents.
	autostart("pgrep -f '[l]ibinput-gestures' >/dev/null || libinput-gestures")

	-- ssh-agent: this only sets SSH_AUTH_SOCK/SSH_AGENT_PID in THIS
	-- spawned command's own environment -- unlike startup.sh's single
	-- top-to-bottom shell script (where every later line inherited the
	-- `eval` from earlier), each autostart{} entry is an independent
	-- process, so nothing spawned afterward (terminals, quickshell, etc.)
	-- sees these variables. A systemd user unit with socket activation
	-- (`ssh-agent.socket`/`ssh-agent.service`, or gpg-agent's
	-- `enable-ssh-support`) is the correct session-wide fix; kept here
	-- only so an agent exists for anything launched directly from this
	-- one command's own children, if any.
	autostart('eval "$(ssh-agent -s)" >/dev/null; ssh-add "$HOME/.ssh/id_ed25519" </dev/null')

	-- status bar: quickshell, a native Wayland shell -- replaces polybar
	-- (which only ever ran via Xwayland here). No shell config exists yet
	-- at ~/.config/quickshell, so this just starts quickshell bare for now;
	-- give it a real config once one exists. No shale equivalent yet of
	-- bspwmrc's `bspc config top_padding 32` either way -- shale doesn't
	-- reserve top-of-screen space for a bar unless it's a real
	-- wlr-layer-shell surface with an exclusive zone (src/layer.c's
	-- usable_area accounting), which quickshell's Wayland-native panels
	-- should set themselves once configured.
	autostart("quickshell")

	-- Portals for OBS / PipeWire screen capture. Seed D-Bus activation with
	-- the Wayland session identity and ensure both the broker and wlroots
	-- backend are alive. Ubuntu installs portal executables in /usr/libexec.
	autostart("dbus-update-activation-environment XDG_CURRENT_DESKTOP=shale:wlroots XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland WAYLAND_DISPLAY")
	-- Prefer PATH, then the two common distro libexec locations. The full
	-- command-line guards avoid the 15-character comm-name collision between
	-- the broker and wlr backend.
	autostart([=[
		pgrep -f '[/]xdg-desktop-portal$' >/dev/null && exit 0
		portal="$(command -v xdg-desktop-portal 2>/dev/null || true)"
		for candidate in "$portal" /usr/libexec/xdg-desktop-portal /usr/lib/xdg-desktop-portal; do
			[ -x "$candidate" ] && exec env XDG_CURRENT_DESKTOP=shale:wlroots XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland "$candidate"
		done
	]=])
	-- the broker above only routes requests -- ScreenCast (what OBS's
	-- "Screen Capture (PipeWire)" source needs) is implemented by this
	-- backend, not by xdg-desktop-portal-gtk. Without it running,
	-- wlr-portals.conf's `default=wlr` has nothing to resolve to and OBS
	-- shows no screen/window capture option at all.
	autostart([=[
		pgrep -f '[/]xdg-desktop-portal-wlr$' >/dev/null && exit 0
		portal="$(command -v xdg-desktop-portal-wlr 2>/dev/null || true)"
		for candidate in "$portal" /usr/libexec/xdg-desktop-portal-wlr /usr/lib/xdg-desktop-portal-wlr; do
			[ -x "$candidate" ] && exec env XDG_CURRENT_DESKTOP=shale:wlroots XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland "$candidate"
		done
	]=])

	-- wallpaper
	autostart("swaybg -i $HOME/Pictures/Wallpapers/composite.webp -m fill")
end

return M
