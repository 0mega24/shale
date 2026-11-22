# Building shale

## Install dependencies

With Nix, run `nix develop`. The dev shell has every tool and library, and
`make` enters it by itself when you are not in it.

Without Nix, run `scripts/install-deps.sh` (`--dry-run` prints the commands).
It supports pacman and apt. Then run make with `DEV=` so it uses the host
tools: `make check DEV=`. You also need `clang-format` and `clang-tidy`
(package `clang`).

## Make targets

`make` or `make help` lists every target. The main ones:

| Target | Effect |
| --- | --- |
| `make build` | Debug build. |
| `make run` / `make run-release` | Build, then start shale (`ARGS="--timeout 60"`, `ARGS=--pixman`). |
| `make test` | Unit and headless contract suites. `test-unit` and `test-contract` run one. |
| `make test-contract-container` | Contracts in a container that can open `/dev/udmabuf`, for hosts where your user cannot (`ARGS=` takes `meson test` arguments). Needs docker. |
| `make quick` | No-compile checks: format, comment blocks, docs gates, shell syntax, spelling. |
| `make lint` | clang-tidy without the analyzer, plus the Nix and workflow linters. |
| `make check` | The merge gate: `quick`, then `lint` and the unit suite in parallel. |
| `make check-full` | `check`, plus the contracts, `analyze` (Clang static analyzer) and `sanitize`. |
| `make fix` | Format and apply automatic lint fixes. |
| `make hooks` | Set `core.hooksPath` to `.githooks`. |
| `make clean` | Remove all build directories (host and Nix sets). |

Host and Nix builds never share a build directory. With the Nix toolchain make
uses `build-nix/`, `build-nix-release/` and `build-nix-asan/`. With `DEV=` on the
host it uses `build/`, `build-release/` and `build-asan/`.

Contracts always use the software renderer (`WLR_RENDERER_FORCE_SOFTWARE=1`), so
the result does not depend on the GPU.

Analysis targets write reports. They are not gates and always exit 0 on findings:

| Target | Tool | Report |
| --- | --- | --- |
| `make complexity` | lizard | Functions over 100 lines or cyclomatic complexity 20. |
| `make dupes` | lizard | Duplicated code blocks. |
| `make cppcheck` | cppcheck | Warnings and unused functions. |
| `make coverage` | gcovr | Line coverage of the unit and contract suites, HTML in `build-nix-cov/coverage/`. |
| `make iwyu` | include-what-you-use | Includes to add or remove (`FILES="src/tree.c"` for some files). |

## Run nested or on a TTY

`make run` uses the host toolchain and `build/`, because a real session needs the
host GPU drivers. Inside `nix develop` it uses `build-nix/`.

- Inside a running Wayland or X11 session, `make run` starts shale as a
  nested window. wlroots chooses the backend.
- On a TTY (no `WAYLAND_DISPLAY` or `DISPLAY`), it uses the DRM and libinput
  backends under `dbus-run-session`. Logs go to `$XDG_RUNTIME_DIR/shale.log`
  (shale) and `$XDG_RUNTIME_DIR/shale-session.log` (autostarted programs).
  Set `SHALE_LOG_FILE` or `SHALE_SESSION_LOG` to change them.
- `make run-release` uses the release build. `ARGS=--pixman` selects the pixman
  renderer.

## Nix

```sh
make nix-build            # result/bin/shale
nix run . -- --version
make nix-check            # package build and unit suite in the sandbox
make nix-update           # update flake.lock
```

The flake builds SceneFX at the revision in `subprojects/scenefx.wrap`.
Change both pins together.

## Pre-push hook

`make hooks` sets `core.hooksPath` to `.githooks`. The `pre-push` hook runs
`make check` and blocks the push when it fails. To skip it for one push, set
`SHALE_SKIP_PREPUSH=1`.
