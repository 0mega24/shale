# Session and portal integration

Install Shale with Meson, then select **Shale** in the display manager. The package installs `shale`, `shalec`, `shale-session`, a Wayland session desktop entry, `shale-portals.conf`, and a Shale-specific xdg-desktop-portal-wlr configuration. A custom prefix is added to the launcher's XDG config/data search paths.

The launcher sets `XDG_CURRENT_DESKTOP=shale`, `XDG_SESSION_DESKTOP=shale` and `XDG_SESSION_TYPE=wayland`, sets `_JAVA_AWT_WM_NONREPARENTING=1` if it has no value yet (else the windows of Java Swing programs stay blank), clears the previous display names, and starts a private D-Bus session if none exists. After Shale creates its Wayland socket and assigns Xwayland's display, it imports the display/session variables into D-Bus and the systemd user manager before launching startup clients. Non-systemd sessions retry the D-Bus import without `--systemd`. The import is gated by `SHALE_SESSION=1`; directly launching a nested/headless compositor leaves the enclosing desktop's activation environment alone. Without `-l` or `SHALE_LOG_FILE`, the launcher logs to `$XDG_STATE_HOME/shale/shale.log` (default `~/.local/state/shale/shale.log`) and leaves the core dump limit unchanged.

Install these runtime services separately through the distribution's package manager:

- `dbus` (including `dbus-update-activation-environment` and `dbus-run-session`).
- `xdg-desktop-portal`, `xdg-desktop-portal-wlr`, `xdg-desktop-portal-gtk`.
- PipeWire and a working session manager, typically WirePlumber.
- A supported chooser for xdg-desktop-portal-wlr's default screencast picker.

The portal configuration selects **wlr** for Screenshot and ScreenCast and **gtk** for other interfaces, including file selection. User configuration can override this. Shale supplies capture and foreign-parent protocols; the portal services supply consent UI, PipeWire streams and desktop-bus APIs. Installing compositor files alone does not install or certify those services.

`meson test -C build session_packaging` stages the package into a temporary directory, verifies installed files and launch environment, and runs the import helper against an isolated stub. It tests systemd and non-systemd paths without contacting the user's real session bus. Full acceptance still requires a fresh packaged login, file-picker parenting and OBS/browser ScreenCast with the real services. No live desktop was replaced during implementation.

The selected backend/configuration rules follow the [portal integration guide](https://flatpak.github.io/xdg-desktop-portal/docs/system-integration.html) and [xdg-desktop-portal-wlr documentation](https://github.com/emersion/xdg-desktop-portal-wlr).
