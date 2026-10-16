-- Runs once at startup; each command has its own shell environment.
local M = {}

function M.setup()
    -- Touchpad gestures
    autostart("pgrep -f '[l]ibinput-gestures' >/dev/null || libinput-gestures")

    -- SSH agent variables are local to this command.
    autostart('eval "$(ssh-agent -s)" >/dev/null; ssh-add "$HOME/.ssh/id_ed25519" </dev/null')

    -- Status bar
    autostart('"${XDG_CONFIG_HOME:-$HOME/.config}/quickshell/scripts/shellctl" start')

    -- Screen capture portals
    autostart("dbus-update-activation-environment XDG_CURRENT_DESKTOP=wlroots:shale XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland WAYLAND_DISPLAY")
    autostart("pgrep -f /usr/lib/xdg-desktop-portal$ >/dev/null || XDG_CURRENT_DESKTOP=wlroots:shale XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland /usr/lib/xdg-desktop-portal")
    autostart("pgrep -f /usr/lib/xdg-desktop-portal-wlr >/dev/null || XDG_CURRENT_DESKTOP=wlroots:shale XDG_SESSION_DESKTOP=shale XDG_SESSION_TYPE=wayland /usr/lib/xdg-desktop-portal-wlr")

end

return M
