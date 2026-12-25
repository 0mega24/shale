# shale

A tiling Wayland compositor on wlroots 0.20 (C, Meson, Lua config). `shale` owns windows, input, scene
and IPC. `shalec` is its client. The shell (bar, launcher, lock) is another repo.

## Map

| Path | What |
|---|---|
| `src/` | compositor: `main.c`, and `shale.h` with the server; each folder has a header for the others |
| `src/input/` | seat, keyboard, binds, gestures, touch, pen, drags, input methods |
| `src/output/` | monitors, frames, mirrors, what a recording gets |
| `src/window/` | Wayland and X11 windows, the split tree, rules, scratchpad |
| `src/shell/` | layer surfaces, lock, Overview, idle, protocols for bars |
| `src/render/` | blur, borders, corners, animations |
| `src/config/`, `src/ipc/`, `src/events/` | `init.lua`; the commands of `shalec`; the event stream and its socket |
| `src/core/` | the window model; includes only itself, `base/log.h` and libc |
| `src/base/` | log, geometry, child processes |
| `shalec/` | command line client |
| `protocol/` | protocol XML |
| `test/` | `unit/`; `contract/` runs a real shale headless; `clients/` and `support/` for both; `tools/` checks scripts |
| `nix/` | package, NixOS and home modules, login test |
| `contrib/` | session files, Lua plugins, `examples/` of configs, and `init.lua`: the config that is built in and installed |
| `subprojects/` | pinned dependencies, wraps only |

| Topic | Page |
|---|---|
| Structure of the code | `docs/architecture.md` |
| Commands, event stream | `docs/ipc.md`, `docs/stream.md` |
| Config | `docs/configuration.md`, which names the pages for settings, windows, monitors and Lua |
| Build and test | `docs/building.md`, `docs/testing.md`, `make help` |
| Plan and decisions | `docs/roadmap.md` |
| What was removed, and what replaces it | `docs/removed.md` |
| Known limits | `docs/known-issues.md` |

## Commands

```sh
make build        # debug build
make test-unit    # unit suite only
make test         # unit and headless contracts
make check        # the merge gate: also the contracts that the change touches (test/touches); the pre-push hook runs it
make check-full   # all contracts, release build, analyzer and sanitizers
```

## Good to know

- Make enters `nix develop` by itself.
- A bare `meson test` writes your environment, secrets included, into `meson-logs/`. Use the make targets.
- `no DRM FD available`: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- The maintainer works in a live shale session. Run and test headless or nested, never `make run-release` on a TTY.
- wlroots is upstream at a pinned tag. The one patch is
  `nix/wlroots-viewport-buffer-scale.patch`; `make check-deps` says when it can go.
- Optional features are off by default. Each setting exists in Lua and in the Nix options.
