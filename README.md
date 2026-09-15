# shale

a bspwm-shaped compositor for wayland

Shale is a tiling Wayland compositor that collapses the design DNA of
**bspwm** and **picom** into one process. A BSP tree window layout,
socket-driven IPC, a tiny CLI client, and scenefx-backed blur/corner
effects live in one readable C codebase. Built on
[wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) and
[scenefx](https://github.com/wlrfx/scenefx). Hotkeys are moving from a
bundled sxhkdrc-parsing shim (`shale-hkd`, removed in Phase 4a) to a
built-in Lua config core — see `docs/roadmap.md` Stage 4a.

The compositor owns the tree, input grabs, effect state, and IPC socket.
External programs configure it through `shalec`, following the
`bspc`-shaped command surface in `docs/ipc.md`.

For one consolidated inventory of the Lua API, runtime configuration
defaults, rules, IPC subjects and events, and implemented/planned feature
status, see `docs/configuration-and-features.md`.

OBS, Zoom, browser screen sharing, portal routing, and the capture validation
matrix are documented in `docs/screen-capture.md`.

## Status

The v2 scenefx rebuild builds, links, and passes its test suite
(`meson test -C build`). Phases 0-3 are implemented with contract-test
coverage; Phases 5-6 (multi-monitor/hotplug, scratchpad, Xwayland, rules,
session-lock, screencopy, xdg-decoration) are also substantially
implemented. See `docs/phase-audit.md` for the authoritative per-phase
gate status, `docs/roadmap.md` for phase definitions, and `SCOPE.md` for
what's in/later/never.

## Components

| Binary | Role |
|---|---|
| `shale` | the compositor, session leader, BSP tree, render pipeline, IPC server |
| `shalec` | CLI client, mirrors `bspc` (`shalec node -f west`, `shalec query -T`, ...) |
| `shale-hkd` | hotkey shim, parses an existing `sxhkdrc` and replays bindings via IPC — removed in Phase 4a, superseded by the Lua config core's `bind()` |
| `shalerc` | startup script, `~/.config/shale/shalerc`, a sequence of `shalec` calls — superseded by `~/.config/shale/init.lua` after Phase 4a, kept as a shell-scripting example |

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
