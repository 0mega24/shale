# contrib

Files here are installed or tested by the Meson build.

- `shale-session`: the launcher that a display manager starts.
- `shale-doctor`: names each missing part of a running session.
- `wayland-sessions/`: display-manager session entry (`shale.desktop.in`).
- `xdg-desktop-portal/`: portal selection file for Shale.
- `systemd/`: the user target that Shale starts with a session.
- `plugins/`: example plugins for `plugin()`. A test runs them; they are not installed.
- `reference-config.lua`: reference Lua configuration. Meson generates it from
  the source; `meson test reference_drift` fails when it is out of date.

For a full desktop (shell, user configuration, capture helpers), use a
separate shell config.
