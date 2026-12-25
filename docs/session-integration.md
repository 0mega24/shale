# Session setup

This page covers what a shale session needs besides shale itself: D-Bus, portals, PipeWire and the login, and how to check
them with `shale-doctor`.

Install shale ([build and install](building.md)), then choose **Shale** in your login manager, or run `shale-session` on a
text console (TTY). A [terminal](first-steps.md#default-keys) opens by itself, or with Super+Enter once you have a config. Run
this in it:

```sh
shale-doctor
```

`shale-doctor` reports each missing or misconfigured component. It only queries D-Bus, through `busctl`.

- `missing:` marks a component that everyday use needs; the exit status is then 1.
- `warning:` marks a locked or missing keyring, no tray, or a portal from another desktop.

In a new session, `missing: notifications` is expected. It disappears once a notification daemon such as `mako` runs
([first steps](first-steps.md#bar-wallpaper-and-notifications)). `shale-doctor` cannot check the polkit agent, because polkit
does not list its agents.

## Requirements

A session needs:

- D-Bus, with `dbus-update-activation-environment` and `dbus-run-session`;
- `xdg-desktop-portal` with its `wlr` and `gtk` backends;
- PipeWire with WirePlumber;
- Xwayland and polkit.

`scripts/install-deps.sh` installs these on Arch, Artix and Debian, and the [NixOS module](building.md#nixos) enables them.

Two more packages are optional. `gnome-keyring` stores passwords for applications such as browsers, mail and git. `slurp`, or
another chooser for xdg-desktop-portal-wlr, lets you choose the monitor to share. `scripts/install-deps.sh` lists both at the
end but does not install them.

Without systemd, as on Artix, a session also needs elogind, or seatd together with something that sets `XDG_RUNTIME_DIR`.
Nothing starts PipeWire there, so start it in `init.lua`: `autostart({"pipewire", "wireplumber"})`. Add `"pipewire-pulse"` for
most applications with sound.

Some login managers look only in `/usr/share/wayland-sessions`, not in `/usr/local`. For those, and for any prefix other than
these two, link these files to where the programs that read them look:

| File | Link it into |
|---|---|
| `share/wayland-sessions/shale.desktop` | `/usr/share/wayland-sessions/` |
| `share/xdg-desktop-portal/shale-portals.conf` | `~/.local/share/xdg-desktop-portal/` |
| `lib/systemd/user/shale-session.target` (systemd only) | `~/.local/share/systemd/user/` |

## What happens at login

1. `shale-session` puts its own folder first on `PATH`, sets the desktop name `shale`, and starts a D-Bus session if there is
   none. It logs to `~/.local/state/shale/shale.log`, unless `-l` or `SHALE_LOG_FILE` names another file.
2. Shale creates its socket, then passes the display variables to D-Bus and to the systemd user manager. Do not repeat this
   in `autostart()`.
3. With systemd, shale stops the units of an earlier session and starts `shale-session.target`, which starts
   `graphical-session.target`.

A nested or headless shale skips these steps. They run only when `SHALE_SESSION` holds shale's own PID, which only
`shale-session` sets.

## Portals and screen sharing

`shale-portals.conf` routes these portal interfaces:

| Interface | Backend |
|---|---|
| Screenshot, ScreenCast | **wlr** |
| Secret | **gnome-keyring** |
| Everything else, such as the file dialog | **gtk** |
| Inhibit | None; browsers then use the idle-inhibit protocol |

Your own `~/.config/xdg-desktop-portal/shale-portals.conf` takes precedence. The chooser is a setting of the portal:
`chooser_type` and `chooser_cmd` in `~/.config/xdg-desktop-portal-wlr/config`.

OBS, browsers and video calls request a capture through the portal and receive a PipeWire stream of a monitor or of one
window. A window that is being recorded keeps drawing while it is hidden. If the chooser does not appear or the capture stays
black, look for a portal process left over from an earlier session, end it, and log in again.

### Capture permissions

Shale hides the capture protocols from sandboxed applications that connect through `security-context-v1`, so they must go
through the portal and its chooser. Other applications that run as the same user can capture the screen without asking, as on
other wlroots compositors.
