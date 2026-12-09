# shale

Shale is a BSP tiling Wayland compositor. It uses wlroots 0.20 and SceneFX 0.5
(blur, shadows, rounded corners). Its IPC follows the bspwm model: `shalec`
sends commands and queries and subscribes to events. Configuration is LuaJIT.

## Status

Shale is before its 0.1 release. Expect breaking changes.

- The automated tests run headless. Shale is not yet validated on real hardware.
- NVIDIA GPUs are not validated.

See the [feature list](docs/features.md) for the status of each feature and
the [roadmap](docs/roadmap.md) for the plans.

## Features

- Binary space partitioning (BSP) tiling, with floating, fullscreen and scratchpad windows.
- Desktops and multiple monitors, with monitor profiles and workspace groups.
- SceneFX effects: blur, shadows, rounded corners, opacity and animations.
- Lua configuration: bindings, window rules, autostart and idle policy.
- IPC with `shalec`: commands, queries and an event stream.
- Xwayland, session lock, screen capture and xdg-desktop-portal configuration.

The full list is in [docs/features.md](docs/features.md).

## Build

With Nix:

```sh
nix develop          # dev shell with every tool
nix build            # result/bin/shale
nix run              # start shale
```

Without Nix, install the dependencies with `scripts/install-deps.sh` (pacman
or apt; `--dry-run` prints the commands), or install them yourself: a C
compiler, Meson 1.3+, Ninja, wlroots 0.20, Wayland, wayland-protocols, LuaJIT,
xkbcommon, Pixman, GLES2, Cairo, Pango, Fontconfig and FreeType. Then:

```sh
meson setup build
meson compile -C build
```

If no compatible SceneFX 0.5 is installed, Meson downloads the pinned upstream
SceneFX source. The first build then needs network access. `make help` lists
the developer targets. [docs/building.md](docs/building.md) gives the details.

## Run

- From a display manager: install with `meson install -C build`, then select
  the **Shale** session. The `shale-session` launcher sets the session
  environment. See [session integration](docs/session-integration.md).
- From a TTY: run `shale-session`.
- Nested: run `shale` (or `make run`) inside a Wayland or X11 session. Shale
  opens as a window.

`shale -d -l shale.log` writes a verbose log to `shale.log`.

## Configure

Shale reads `$XDG_CONFIG_HOME/shale/init.lua` (or `~/.config/shale/init.lua`),
then `/etc/xdg/shale/init.lua`, then its built-in defaults. Start from
[contrib/reference-config.lua](contrib/reference-config.lua). All keys are in
the [configuration reference](docs/configuration-and-features.md).

## IPC

```sh
shalec query -T              # print the window tree as JSON
shalec node -f west          # focus the window to the west
shalec config border_width 2
```

The verbs, JSON shapes and events are in the [IPC specification](docs/ipc.md).

## Non-goals

Shale does not include status bars or widgets, a plugin runtime or
third-party extensions. Use a separate shell (for example Quickshell or
Waybar) with `shalec` and the standard Wayland protocols. Shale uses
unmodified upstream wlroots and SceneFX, with no custom protocols or shaders.

## Documentation

- [docs/README.md](docs/README.md): index of the reference docs.
- [docs/architecture.md](docs/architecture.md) and [docs/design-notes.md](docs/design-notes.md): design.
- [CONTRIBUTING.md](CONTRIBUTING.md): how to contribute.
- [SECURITY.md](SECURITY.md): how to report a vulnerability.
- [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md): community rules.

## License

BSD-2-Clause. See [LICENSE](LICENSE). picom is a design inspiration; Shale
includes no MPL-2.0 source.
