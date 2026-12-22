# Building shale

## Install dependencies

With Nix, run `nix develop`. The dev shell has every tool and library, and
`make` enters it by itself when you are not in it.

### Without Nix

Run `scripts/install-deps.sh` (`--dry-run` prints the commands). It supports
pacman and apt, and the package lists are in the script. Then build and test
with plain Meson:

```sh
scripts/install-deps.sh
meson setup build
meson compile -C build
meson test -C build --suite shale:unit
```

Meson downloads the pinned SceneFX (`subprojects/scenefx.wrap`) when no
installed SceneFX has the required API, so the first `meson setup` needs
network access. To run the make targets on the host tools, use `DEV=`:
`make check DEV=`. They also need `clang-format` and `clang-tidy` (package
`clang`).

Verified on 2026-12-08 in clean `archlinux:latest` and `debian:testing`
containers (30 unit tests pass; `syncobj` skips without a DRM device):

| Distro | wlroots | SceneFX | Extra step |
| --- | --- | --- | --- |
| Arch | `wlroots0.20` 0.20.2 | wrap (no `scenefx0.5` package) | `pacman -Sy` first in a fresh container. |
| Debian testing | `libwlroots-0.20-dev` 0.20.2 | wrap (`libscenefx-0.5-dev` 0.5+ds-1 lacks the API) | Install wlr-protocols from source (below). |

Debian has no `wlr-protocols` package, and the unit tests need it. Install it
from source before `meson setup`:

```sh
git clone --depth 1 https://gitlab.freedesktop.org/wlroots/wlr-protocols.git
sudo make -C wlr-protocols install PREFIX=/usr
```

Ubuntu 24.04 packages only wlroots 0.17 (`libwlroots-dev`). The `wlroots.wrap`
fallback builds wlroots 0.20.3 from source. The wraps were verified on 2026-12-09 in a clean
`archlinux:latest` container with `meson setup build
--force-fallback-for=wlroots-0.20,wayland-protocols` (30 unit tests pass): wlroots
0.20.2 (d783533), wayland-protocols 1.50 (3eab2dc) and SceneFX (b96cb6c) all from
their wraps, system LuaJIT 2.1.1795877850.

LuaJIT is always the system library (pkg-config `luajit`); there is no wrap.

In a container, run the unit tests with an init process (`docker run --init`).
Without one, the shell is PID 1 and does not reap orphans, so `shale:child`
fails.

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
  nested window. wlroots chooses the backend. It loads your `init.lua`, but
  `autostart()` and `idle()` do nothing and it has its own D-Bus session, so it
  cannot change the desktop around it. Programs in it read your config, but
  a new config file or folder that they make is lost at the next run. `WLR_WL_OUTPUTS=2 make run` opens two
  windows, one for each monitor; close one to unplug that monitor.
- On a TTY (no `WAYLAND_DISPLAY` or `DISPLAY`), it uses the DRM and libinput
  backends under `dbus-run-session`. Logs go to `$XDG_RUNTIME_DIR/shale.log`
  (shale) and `$XDG_RUNTIME_DIR/shale-session.log` (autostarted programs).
  Set `SHALE_LOG_FILE` or `SHALE_SESSION_LOG` to change them.
- `make run-release` uses the release build. `ARGS=--pixman` selects the pixman
  renderer.

Test a change without ending your session, in this order:

1. `make test`: headless, no window.
2. `make run`: nested, for the look, focus, keys and monitor unplug.
3. `make run` on a second TTY (Ctrl+Alt+F3, log in): real outputs, touchpad,
   suspend and lock. The first session keeps running; Ctrl+Alt+F1 goes back.
4. Start your own session on the new build at the next login.

## Nix

```sh
make nix-build            # result/bin/shale
nix run . -- --version
make nix-check            # package build and unit suite in the sandbox
make nix-update           # update flake.lock
```

The flake builds SceneFX at the revision in `subprojects/scenefx.wrap`.
Change both pins together. LuaJIT, wlroots and the other libraries come from the
nixpkgs pin in `flake.lock`. `nix flake check` passed on 2026-12-09 with nixpkgs
0490633 (LuaJIT 2.1.1791890110, wlroots 0.20.2).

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
