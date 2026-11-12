# Building shale

## Install dependencies

Without Nix, run `scripts/install-deps.sh` (`--dry-run` prints the commands).
It supports pacman and apt. You also need `clang-format` (package `clang`)
for `./dev check`.

With Nix, run `nix develop`. The dev shell has every tool and library.

## The `./dev` command

| Command | Effect |
| --- | --- |
| `./dev setup` | Configure `build/` and `build-release/`. Set `core.hooksPath` to `.githooks`. |
| `./dev build` | Compile `build/`. |
| `./dev run [--release] [--pixman]` | Build, then start shale. |
| `./dev test [unit\|contract\|all]` | Run a test suite. Default: `unit`. |
| `./dev check [--full]` | Run every CI stage. `--full` adds the contract suite. |
| `./dev sanitize` | Build `build-asan/` with ASan and UBSan. Run the unit suite. |
| `./dev clean` | Remove all build directories (host and Nix sets). |

Build directories depend on the environment, so host and Nix builds never share one.
On the host `./dev` uses `build/`, `build-release/` and `build-asan/`. Inside
`nix develop` (`IN_NIX_SHELL` set) it uses `build-nix/`, `build-nix-release/` and
`build-nix-asan/`.

`./dev check` runs: clang-format, compile, unit suite, IPC verb gate,
user-surface gate, docs check and `bash -n` on tracked shell scripts.
`--full` runs the contract suite with `WLR_RENDERER_FORCE_SOFTWARE=1`.

A missing tool stops the command with the package name. `nix develop`
provides all tools.

## Run nested or on a TTY

- Inside a running Wayland or X11 session, `./dev run` starts shale as a
  nested window. wlroots chooses the backend.
- On a TTY (no `WAYLAND_DISPLAY` or `DISPLAY`), `./dev run` uses the DRM and
  libinput backends under `dbus-run-session`. Logs go to
  `$XDG_RUNTIME_DIR/shale.log` (shale) and
  `$XDG_RUNTIME_DIR/shale-session.log` (autostarted programs).
  Set `SHALE_LOG_FILE` or `SHALE_SESSION_LOG` to change them.
- `--release` uses `build-release/`. `--pixman` selects the pixman renderer.

## Nix

```sh
nix build                 # result/bin/shale
nix run . -- --version
nix flake check           # package build, unit suite, format check
```

The flake builds SceneFX at the revision in `subprojects/scenefx.wrap`.
Change both pins together.

## Pre-push hook

`./dev setup` sets `core.hooksPath` to `.githooks`. The `pre-push` hook runs
`./dev check` and blocks the push when it fails. To skip it for one push, set
`SHALE_SKIP_PREPUSH=1`.
