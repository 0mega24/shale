# shale

a bspwm-shaped compositor for wayland

Shale is a tiling Wayland compositor that collapses the design DNA of
**bspwm**, **sxhkd**, and **picom** into one process. A BSP tree window
layout, socket-driven IPC, a tiny CLI client, sxhkd-compatible hotkeys, and
scenefx-backed blur/shadow/corner effects live in one readable C codebase.
Built on [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) and
[scenefx](https://github.com/wlrfx/scenefx).

The compositor owns the tree, input grabs, effect state, and IPC socket.
External programs configure it through `shalec`, following the
`bspc`-shaped command surface in `docs/ipc.md`.

## Status

The repo is intentionally between v2 phases. The v1 compositor reached a
substantial wlroots/wlr_scene implementation; v2 keeps the BSP, IPC,
hotkey, scratchpad, and monitor behavior but rebuilds the render path around
scenefx. See `docs/roadmap.md`, `SCOPE.md`, `docs/architecture.md`, and
`docs/audit.md`.

Current source is not link-complete until Phase 1 wires the scenefx scene
path. `src/render.c` was dropped per the v2 audit, while the remaining
`wlr_scene` call sites are being rewritten to `fx_scene`.

## Components

| Binary | Role |
|---|---|
| `shale` | the compositor, session leader, BSP tree, render pipeline, IPC server |
| `shalec` | CLI client, mirrors `bspc` (`shalec node -f west`, `shalec query -T`, ...) |
| `shale-hkd` | hotkey shim, parses an existing `sxhkdrc` and replays bindings via IPC |
| `shalerc` | startup script, `~/.config/shale/shalerc`, a sequence of `shalec` calls |

## Building

The build system is meson/ninja, matching wlroots and sway:

```sh
meson setup build
ninja -C build
meson test -C build
```

During the Phase 0/1 transition, configure or compile failures may indicate
the expected scenefx/wlroots migration work rather than a regression in the
tree or IPC logic. Check `docs/phase-audit.md` before treating a failure as
unexpected.

## Design constraint

If a subsystem can't be understood in a weekend of reading, it doesn't
belong.

## License

BSD-2-Clause. See `LICENSE`. picom is cited as design inspiration only; no
MPL-2.0 source is included anywhere in this repository.
