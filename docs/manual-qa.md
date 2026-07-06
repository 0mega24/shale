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
- TTY DRM launch helper: use `test/tty_smoke.sh` from a real TTY. It sets
  `WLR_BACKENDS=drm`, defaults to `WLR_RENDERER=gles2`, forces the startup
  client to Wayland (`env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty`),
  installs emergency quit bindings (`Ctrl+Alt+BackSpace` and
  `Ctrl+Alt+Escape`), auto-exits after 120 seconds by default, and prints
  companion `shalec` commands for another TTY or SSH session. Use
  `test/tty_smoke.sh --pixman` if GLES renderer startup fails, or
  `test/tty_smoke.sh --timeout 300` for a longer run after input is known
  good.
- Nested inside X11 via Xephyr: **pass**. `xorg-server-xephyr` was installed
  and a disposable X server was started with:
  `env DISPLAY=:0 Xephyr :100 -screen 1280x800 -resizeable -noreset -ac`.
  Shale was then run inside that nested display with:
  `timeout 12s env DISPLAY=:100 WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 ./build/src/shale -s 'env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty'`.
  Evidence from the compositor log: X11 backend started, Shale announced
  `WAYLAND_DISPLAY=wayland-0`, and `alacritty` created a new xdg toplevel
  and server-side decoration. The final broken pipe was caused by the
  timeout intentionally killing the compositor.
- Nested under sway/gnome via the Wayland backend: **not run** in this
  session because there is no parent Wayland compositor (`WAYLAND_DISPLAY`
  unset). Run from a Wayland session with
  `WLR_BACKENDS=wayland ./build/src/shale -s alacritty`.
- Bare DRM Mesa: **not run**. Requires TTY access on Intel/AMD Mesa hardware.
- Bare DRM NVIDIA proprietary: **not run**. Requires TTY access on the NVIDIA
  proprietary driver stack.

Phase 2 manual smoke:
- Multi-window tiled layout with real clients: **not run**. The nested X11
  single-client smoke passed; next run should launch multiple `alacritty`
  clients inside the same nested Shale session and drive `shalec query -T`
  from the matching `XDG_RUNTIME_DIR`.
- Border rendering with real clients: **not run**. Same prerequisite as the
  multi-window smoke.
- Longer stability session: **not run**. Start with a 30-minute tiled session
  once nested smoke passes, then replace with the multi-hour Phase 2 exit
  evidence before marking Phase 2 complete.

Phase 4 nested binding smoke:
- `test/phase4_xephyr_smoke.sh`: **pass**. It starts Xephyr on `:101`,
  starts Shale inside that disposable X server, registers a `Return` binding
  through `shalec wm --bind`, injects the key through the nested X display
  with `xdotool`, and asserts that the bound command creates a marker file.
  The script targets the nested display (`DISPLAY=:101`) for key injection;
  this avoids sending synthetic key events to the live root X session.
