# Manual QA evidence

Manual phase exit criteria live here. Automated tests can prove the headless
IPC and pure logic paths, but Phase 1 and later still require real compositor
sessions on the hardware matrix from `docs/testing.md`.

## Canonical smoke client

Use `alacritty` as the default real-client smoke test for Phase 1/2 manual
checks. In the current development environment, `alacritty` is available at
`/usr/sbin/alacritty`; `foot` is not installed. The headless test client in
`test/headless_client.c` remains the automated Layer 2 client, not a
replacement for a real terminal in manual QA.

## 2026-07-06 audit run

Automated evidence:
- `meson compile -C build`: pass.
- `meson test -C build --suite shale-hkd`: pass.
- `meson test -C build shale:parser shale:selector shale:tree shale:bindings`:
  pass.
- `meson test -C build shale:contract`: pass when run outside the sandbox;
  the managed sandbox blocks wlroots' runtime socket bind.

Environment check:
- `XDG_SESSION_TYPE=x11`.
- `WAYLAND_DISPLAY` is unset.
- `DISPLAY=:0`.

Phase 1 manual smoke:
- Nested under sway/gnome: **blocked** in this session because there is no
  parent Wayland compositor (`WAYLAND_DISPLAY` unset). Run from a Wayland
  session with `WLR_BACKENDS=wayland ./build/src/shale -s alacritty`, then
  verify the terminal maps, renders, receives focus, and closes cleanly.
- Bare DRM Mesa: **not run**. Requires TTY access on Intel/AMD Mesa hardware.
- Bare DRM NVIDIA proprietary: **not run**. Requires TTY access on the NVIDIA
  proprietary driver stack.

Phase 2 manual smoke:
- Multi-window tiled layout with real clients: **not run**. Requires a nested
  or bare DRM compositor session capable of launching multiple `alacritty`
  clients.
- Border rendering with real clients: **not run**. Same prerequisite as the
  multi-window smoke.
- Longer stability session: **not run**. Start with a 30-minute tiled session
  once nested smoke passes, then replace with the multi-hour Phase 2 exit
  evidence before marking Phase 2 complete.
