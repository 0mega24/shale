# shale

A BSP tiling Wayland compositor built on wlroots and SceneFX. Shale owns the
window tree, input, scene policy and IPC; `shalec` is its command-line client.
Lua configuration supplies native bindings, rules, monitor profiles, workspace
groups, autostart and idle policy.

Status and plans live in bd (the task tracker) and in `docs/roadmap.md`.
Project documentation lives in [`docs/`](docs/README.md). The private project
history is kept in the separate shale-wiki repository (local only). A full
desktop setup (Quickshell shell, user config) is in the separate shale-desktop repository.

## Build and check

Required development dependencies are declared in `meson.build`: a C toolchain,
Meson 1.3+/Ninja, compatible wlroots 0.20 and SceneFX 0.5, Wayland/protocols/scanner,
LuaJIT, xkbcommon, Pixman, GLES2, Cairo/Pango, Fontconfig and FreeType. Meson wraps
provide wlroots, SceneFX and wayland-protocols fallbacks; the SceneFX wrap pins
the artifact-fix revision.

With Nix: `nix develop` gives every tool, `nix build` builds the package and
`nix run` starts it. Without Nix: `scripts/install-deps.sh` installs the
dependencies with pacman (Arch) or apt (Debian/Ubuntu); `--dry-run` prints the
commands. Then use `./dev` for everything:

```sh
./dev setup          # configure build/ and build-release/, enable the pre-push hook
./dev run            # build and start shale (nested in a session, or on a TTY)
./dev test           # unit suite; `./dev test all` adds the headless contracts
./dev check          # every CI stage locally; the pre-push hook runs this
./dev sanitize       # ASan/UBSan build and unit suite
```

See [building](docs/building.md) for details.

Headless contracts require a working SceneFX GLES renderer environment, Python
and the test-client dependencies. See the [testing reference](docs/testing.md)
for what is registered and what requires manual hardware validation. Current test
results and open bugs are tracked in bd and in [`docs/roadmap.md`](docs/roadmap.md).

## Configure and use

Startup looks for `$XDG_CONFIG_HOME/shale/init.lua` (otherwise
`~/.config/shale/init.lua`), then `/etc/xdg/shale/init.lua`, then embedded defaults.
The repository ships a reference configuration in `contrib/reference-config.lua`
(see [the contrib notes](contrib/README.md)). A full desktop setup is in the
separate shale-desktop repository. The installed first-run/package path is
still tracked as debt in bd.

```sh
shalec query -T
shalec node -f west
shalec config border_width 2
```

See the [configuration reference](docs/configuration-and-features.md),
[IPC specification](docs/ipc.md) and [screen-capture setup](docs/screen-capture.md).
`shale-hkd` was removed; hotkeys are implemented by the built-in Lua/native binding core.

## Design and license

Keep subsystem ownership understandable and preserve SceneFX-owned damage and
rendering mechanisms. See [architecture](docs/architecture.md),
[design rationale](docs/design-notes.md) and [style](docs/STYLE_GUIDE.md).

BSD-2-Clause; see [LICENSE](LICENSE). picom is design inspiration; no MPL-2.0 source
is included in Shale.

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

Shale owns its opacity and content cropping in `src/scene_effects.c`, using
public wlroots/SceneFX APIs. Client alpha is multiplied by compositor opacity,
including after surface commits. Rectangular content boundaries are enforced
by cropping the source and destination rectangles, and input coordinates are
translated back before surface hit testing. Snapshots capture cropped buffers.
Upstream can round buffer corners but does not expose Shale's old shared
rounded boundary: a child surface covering only part of a window corner may
remain square there. Internal subsurface seams are not independently rounded.

The custom live-blur cache, shader edits, opacity multiplier field and shared
clip extension are removed. `query --perf` reports `blur_renderer` rather than
inventing counters for a cache that upstream does not provide. The blur render
fixture compares incremental damage with a full redraw through upstream.
The current scene uses upstream visibility and partial damage; Shale does not
force full redraws on outputs with blur. Live blur expands damage by its kernel
footprint. Xray blur can reuse the preblurred backdrop at full strength; a
configured strength below 10 (other than the default -1) recomputes the kernel.
Window opacity fades blur alpha independently of strength.
Static tiled windows blur only the cached, preblurred background by default
(`blur.tiled_backdrop = "wallpaper"`, as SwayFX does), so content changes never
re-blur them. `"exact"` also samples neighbouring tiles within the blur's reach,
which keeps those windows on the per-frame live path. Floating, scratchpad,
animating and output-spanning windows always use the live path unless xray is
set. A layer-surface rule `blur_xray = "auto"` uses xray while nothing from
another client lies under the surface's bounds and live blur once something
does, so a shell bar stays cached while its drawers blur the windows they
cover. `shalec query --blur` reports each blur node's path and why.

Normal startup logs information, warnings and errors, each line as
`[LEVEL] YYYY-MM-DD HH:MM:SS.mmm message`. Run `shale -d` to enable verbose
Shale/wlroots logging and periodic frame-commit diagnostics; `query --perf`
remains available without debug logging. `shale -l FILE` also writes the log to
FILE, rotated to `FILE.old` at 5 MiB. `shale --help` and `--version` (also on
`shalec`) print usage and the version; unknown options exit with status 2..

After migrating an existing checkout, preserve the old patched
`subprojects/scenefx` outside that path before building, so Meson can fetch the
new fallback. `./dev run --release` builds and
launches Shale; no special rotation launcher or LD_LIBRARY_PATH override is
needed. Screen rotation's blur correction is part of upstream SceneFX. Touch
coordinates are mapped by Shale to the associated display's current transform,
position and logical size.
