# shale

a bspwm-shaped compositor for wayland

Shale is a tiling Wayland compositor that collapses the design DNA of
**bspwm**, **sxhkd**, and **picom** into a single process. A BSP tree window
layout, a socket-driven IPC, a tiny CLI client, and hand-written GLSL effects,
nothing you can't read in an afternoon. Built on
[wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) in C.

The compositor owns the render pipeline and the keyboard, so the BSP tree,
the hotkey bindings, and the blur/shadow/corner/animation pipeline all live
inside one binary, all controllable from a `bspc`-shaped CLI.

## Status

Early scaffolding. See `docs/roadmap.md` for where the project currently
stands and what's next.

## Components (planned)

| Binary | Role |
|---|---|
| `shale` | the compositor, session leader, BSP tree, render pipeline, IPC server |
| `shalec` | CLI client, mirrors `bspc` (`shalec node -f west`, `shalec query -T`, ...) |
| `shale-hkd` | hotkey shim, parses an existing `sxhkdrc` and replays bindings via IPC |
| `shalerc` | startup script, `~/.config/shale/shalerc`, a sequence of `shalec` calls |

## Building

Not yet buildable end to end, see `docs/roadmap.md` Phase 1. The build
system is meson/ninja, matching wlroots and sway:

```sh
meson setup build
ninja -C build
```

## Design constraint

If a subsystem can't be understood in a weekend of reading, it doesn't
belong.

## License

BSD-2-Clause. See `LICENSE`. Shale's shaders and code are written from
scratch; picom is cited as design inspiration only, no MPL-2.0 source is
included anywhere in this repository.
