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
| `make size` | wc, git | Line counts per area into `docs/size.md`. |
| `make complexity` | lizard | Functions over 100 lines or cyclomatic complexity 20. |
| `make dupes` | lizard | Duplicated code blocks in `src/`, `shalec/` and `test/`. |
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

## SceneFX dependency

Shale uses unmodified upstream SceneFX. Meson prefers an installed
`scenefx-0.5` with `wlr_scene_blur_set_ignore_alpha_threshold`; older snapshots
also report 0.5.0, so the public API is checked before selecting the library.
When no compatible installed library is available, Meson downloads the exact
upstream commit in `subprojects/scenefx.wrap` (b96cb6c923b8bf721ad11fa2136fe070d9adc2dd,
latest main verified 2026-10-18). The fallback applies no local patches.
The dependency uses wlroots 0.20. To install SceneFX independently, build that
commit with Meson and install it into a prefix on `PKG_CONFIG_PATH`; Shale
then uses the external pkg-config dependency rather than its fallback source.
A system package meeting this API floor may be newer than the fallback.

After migrating an existing checkout, preserve the old patched
`subprojects/scenefx` outside that path before building, so Meson can fetch the
new fallback. `make run-release` builds and
launches Shale; no special rotation launcher or LD_LIBRARY_PATH override is
needed. Screen rotation's blur correction is part of upstream SceneFX. Touch
coordinates are mapped by Shale to the associated display's current transform,
position and logical size.

## Logging

Normal startup logs information, warnings and errors, each line as
`[LEVEL] YYYY-MM-DD HH:MM:SS.mmm message`. Run `shale -d` to enable verbose
Shale/wlroots logging and periodic frame-commit diagnostics; `query --perf`
remains available without debug logging. `shale -l FILE` also writes the log to
FILE, rotated to `FILE.old` at 5 MiB. `shale --help` and `--version` (also on
`shalec`) print usage and the version; unknown options exit with status 2.
