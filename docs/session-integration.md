# The session

Install shale ([build and install](building.md)), then choose **Shale** in the login manager, or run `shale-session`
on a TTY. A [terminal](first-steps.md#the-keys) opens by itself, or with Super+Enter when you have a config. Run this in it:

```sh
shale-doctor
```

It names each part that is missing or wrong and asks only D-Bus, through `busctl`. `missing:` is a part that a normal
day needs, and the exit status is then 1. `warning:` is a locked or missing keyring, no tray, or a portal of another
desktop. In a new session `missing: notifications` is normal: it goes when a program such as `mako` runs
([first steps](first-steps.md#a-bar-a-wallpaper-notifications)). It cannot check the polkit agent, because polkit does not list agents.

## What it needs

D-Bus with `dbus-update-activation-environment` and `dbus-run-session`, `xdg-desktop-portal` with its `wlr` and `gtk`
backends, PipeWire with WirePlumber, Xwayland and polkit. `gnome-keyring` stores secrets, and `slurp` or another chooser
of xdg-desktop-portal-wlr asks which monitor to share. `scripts/install-deps.sh` installs them on Arch, Artix and Debian,
and the [NixOS module](building.md#nixos) switches them on.

Without systemd, as on Artix, a session also needs elogind, or seatd with something that sets `XDG_RUNTIME_DIR`. Nothing starts
PipeWire there, so put it in `init.lua`: `autostart({"pipewire", "wireplumber"})`, with `"pipewire-pulse"` for most programs with sound.

Some login managers look only in `/usr/share/wayland-sessions`, not in `/usr/local`. For them, and with a prefix other than those two,
link these files to where their readers look:

| File | Link it into |
|---|---|
| `share/wayland-sessions/shale.desktop` | `/usr/share/wayland-sessions/` |
| `share/xdg-desktop-portal/shale-portals.conf` | `~/.local/share/xdg-desktop-portal/` |
| `lib/systemd/user/shale-session.target` (systemd only) | `~/.local/share/systemd/user/` |

## What happens at the login

1. `shale-session` puts its own folder first on `PATH`, sets the desktop name `shale`, starts a D-Bus session if there is
   none, and logs to `~/.local/state/shale/shale.log` unless `-l` or `SHALE_LOG_FILE` names another file.
2. Shale makes its socket, then gives the display variables to D-Bus and the systemd user manager. Do not repeat this in
   `autostart()`.
3. With systemd it stops the units of an earlier session and starts `shale-session.target`, which brings
   `graphical-session.target`.

A nested or headless shale does none of this: `SHALE_SESSION` must hold its own pid, which only the launcher sets.

## Portals and screen sharing

`shale-portals.conf` takes Screenshot and ScreenCast from **wlr**, Secret from **gnome-keyring** and the rest, such as the
file dialog, from **gtk**. Inhibit has no backend: browsers then use the idle-inhibit protocol. Your own
`~/.config/xdg-desktop-portal/shale-portals.conf` wins. The chooser is a setting of the portal, `chooser_type` and
`chooser_cmd` in `~/.config/xdg-desktop-portal-wlr/config`.

OBS, browsers and video calls ask the portal and get a PipeWire stream, of a monitor or of one window. A window that is
recorded keeps drawing while it is hidden. When the chooser does not appear or the picture stays black, look for a portal
process of an earlier session, end it and log in again.

Programs in a sandbox see no capture protocol, so they must go through the portal and its chooser. Any other program of
the same user can capture without a question, as is usual with wlroots.
