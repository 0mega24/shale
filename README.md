# shale

Shale is a tiling Wayland compositor on wlroots 0.20, with its own renderer for blur, corners and shadows. You configure it in Lua and control it with
`shalec`, whose commands follow bspwm.

- Binary space partitioning, with floating, fullscreen, monocle and scratchpad windows.
- Several monitors: profiles by EDID identity, workspaces over several monitors, mirroring, and windows that come home after a replug.
- Blur, shadows, rounded corners, opacity and animations.
- `init.lua`: binds, rules, hooks, plugins, autostart and idle policy. A reload changes only what changed in the file.
- One socket with the full state, each change, and the commands.
- Xwayland, session lock, screen sharing, touch, tablets and input methods.

Shale is before its 0.1 release, so expect breaking changes. It is in daily use, but the checks on real hardware are
not finished, and nobody has checked NVIDIA.

## Build

```sh
nix build            # result/bin/shale
```

Without Nix, on Arch or Debian testing:

```sh
scripts/install-deps.sh
meson setup build
meson compile -C build
```

[Build and install](docs/building.md) has the distributions, the NixOS and home-manager modules, and an install that you
can roll back.

## Run

- In a login manager, choose **Shale**. On a TTY, run `shale-session`. See [the session](docs/session-integration.md).
- `make run` inside a Wayland or X11 session opens shale in a window.
- `shale -d -l shale.log` writes a verbose log.

## Configure

Copy what you want to change from [contrib/reference-config.lua](contrib/reference-config.lua) to
`~/.config/shale/init.lua`. `shale --check-config` finds mistakes without a session. Every key, rule and hook is in the
[configuration reference](docs/configuration-and-features.md).

```sh
shalec query -T              # the window tree as JSON
shalec node -f west          # focus the window to the west
shalec config border_width 2
shalec watch                 # the full state, then each change
```

## Out of scope

Bars, widgets and labels over windows belong in a shell, on top of `shalec` and the standard protocols. Shale has no
native plugins and no Wayland protocols of its own.

## More

All pages are in the [index](docs/README.md). To help, read [CONTRIBUTING.md](CONTRIBUTING.md). Report a security problem
as [SECURITY.md](SECURITY.md) says. The [code of conduct](CODE_OF_CONDUCT.md) holds for everyone.

BSD-2-Clause, see [LICENSE](LICENSE). picom inspired the design; shale has no code of it.
