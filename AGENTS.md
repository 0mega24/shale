# shale

A tiling Wayland compositor on wlroots 0.20 and SceneFX 0.5 (C, Meson, Lua config). `shale` owns windows, input, scene
and IPC. `shalec` is its client. The shell (bar, launcher, lock) is another repo.

## Map

| Path | What |
|---|---|
| `src/` | compositor; `src/core/` is the window model and includes only itself, `log.h` and libc |
| `shalec/` | command line client |
| `protocol/` | protocol XML |
| `test/` | unit tests; `contract/` runs a real shale headless |
| `nix/` | package, NixOS and home modules, login test |
| `contrib/` | session files and Lua plugins |
| `subprojects/` | pinned dependencies, wraps only |

| Topic | Page |
|---|---|
| Structure of the code | `docs/architecture.md` |
| Commands, event stream, config | `docs/ipc.md`, `docs/stream.md`, `docs/configuration-and-features.md` |
| Build and test | `docs/building.md`, `docs/testing.md`, `make help` |
| Plan and decisions | `docs/roadmap.md` |
| What was removed, and what replaces it | `docs/removed.md` |
| Known limits | `docs/known-issues.md` |

## Commands

```sh
make build        # debug build
make test-unit    # unit suite only
make test         # unit and headless contracts
make check        # the pre-push hook runs it too
make check-full   # plus contracts, release build, analyzer and sanitizers
```

## Good to know

- Make enters `nix develop` by itself.
- A bare `meson test` writes your environment, secrets included, into `meson-logs/`. Use the make targets.
- `no DRM FD available`: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- The maintainer works in a live shale session. Run and test headless or nested, never `make run-release` on a TTY.
- wlroots and SceneFX are upstream at a pinned tag or commit. The one patch is
  `nix/wlroots-viewport-buffer-scale.patch`; `make check-deps` says when it can go.
- Optional features are off by default. Each setting exists in Lua and in the Nix options.
