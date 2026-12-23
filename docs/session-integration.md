# Session and portal integration

Install Shale with Meson, then select **Shale** in the display manager. The package installs `shale`, `shalec`, `shale-session`, `shale-doctor`, a Wayland session desktop entry, `shale-portals.conf` and the systemd user target `shale-session.target`. With a prefix outside `/usr` and `/usr/local`, link the last three to where their readers look:

| File | Link it into |
|---|---|
| `share/wayland-sessions/shale.desktop` | `/usr/share/wayland-sessions/` |
| `share/xdg-desktop-portal/shale-portals.conf` | `~/.local/share/xdg-desktop-portal/` |
| `lib/systemd/user/shale-session.target` (systemd only) | `~/.config/systemd/user/` |

The launcher puts its own folder first on `PATH`, with links resolved, so a session keeps one version of `shale` and `shalec`. It sets `XDG_CURRENT_DESKTOP=shale`, `XDG_SESSION_DESKTOP=shale` and `XDG_SESSION_TYPE=wayland`, sets `_JAVA_AWT_WM_NONREPARENTING=1` if it has no value yet (else the windows of Java Swing programs stay blank), clears the previous display names, and starts a private D-Bus session if none exists. After Shale creates its Wayland socket and assigns Xwayland's display, it imports the display/session variables into D-Bus and the systemd user manager before launching startup clients. With systemd it then stops `graphical-session.target` (units of an earlier session, for at most 5 s) and starts `shale-session.target`, so the portals and each unit of `graphical-session.target` run; do not repeat this in `autostart()`. Non-systemd sessions retry the D-Bus import without `--systemd` and start no target. All this needs `SHALE_SESSION` to hold the pid of Shale itself, which the launcher sets; a nested or headless Shale leaves the enclosing session alone, also when it inherits the variable. Without `-l` or `SHALE_LOG_FILE`, the launcher logs to `$XDG_STATE_HOME/shale/shale.log` (default `~/.local/state/shale/shale.log`) and leaves the core dump limit unchanged.

The session needs D-Bus (with `dbus-update-activation-environment` and `dbus-run-session`), `xdg-desktop-portal` with its `wlr` and `gtk` backends, PipeWire with WirePlumber, Xwayland and polkit. `scripts/install-deps.sh` installs them on Arch, Artix and Debian, and the [NixOS module](building.md#nixos) switches them on. On Arch, install `slurp` or another chooser that xdg-desktop-portal-wlr knows, or a screen share cannot ask for a monitor.

The portal configuration selects **wlr** for Screenshot and ScreenCast, **gnome-keyring** for Secret, no backend for Inhibit (browsers then use the idle-inhibit protocol) and **gtk** for other interfaces, including file selection. Secret needs the `gnome-keyring` package. User configuration can override this. Shale supplies capture and foreign-parent protocols; the portal services supply consent UI, PipeWire streams and desktop-bus APIs. Installing compositor files alone does not install or certify those services.

After the login, run `shale-doctor` in a terminal of the session. It names each part that is missing or wrong:

```sh
shale-doctor
```

`missing:` is a part that a normal day needs, and the exit status is then 1: the launcher, one version of `shale` and `shalec`, Xwayland, PipeWire, the systemd target, the portal with screens and windows, and notifications. `warning:` is a locked or missing keyring, no tray, or a portal backend of another desktop. It asks only D-Bus (through `busctl`, from systemd or elogind) and never reads a keyring item. It cannot check the polkit agent, because polkit does not list agents.

`meson test -C build session_packaging` stages the package into a temporary directory, verifies installed files and launch environment, and runs the import helper against an isolated stub. It tests a start through a link, and the systemd and non-systemd paths, without contacting the user's real session bus. Full acceptance still requires a fresh packaged login, file-picker parenting and OBS/browser ScreenCast with the real services. No live desktop was replaced during implementation.

The selected backend/configuration rules follow the [portal integration guide](https://flatpak.github.io/xdg-desktop-portal/docs/system-integration.html) and [xdg-desktop-portal-wlr documentation](https://github.com/emersion/xdg-desktop-portal-wlr).
