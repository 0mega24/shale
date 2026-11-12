# contrib

Files here are installed or tested by the Meson build.

- `shale-session.in`: template for the `shale-session` launcher.
- `wayland-sessions/`: display-manager session entry (`shale.desktop.in`).
- `xdg-desktop-portal/`: portal selection file for Shale.
- `xdg-desktop-portal-wlr/`: capture settings for the wlr portal.
- `reference-config.lua`: reference Lua configuration. Meson generates it from
  the source; `meson test reference_drift` fails when it is out of date.

For a full desktop (shell, user configuration, capture helpers), use the
separate shale-desktop repository.
