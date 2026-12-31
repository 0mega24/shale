<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/brand/banner-dark.svg">
  <img alt="shale" src="docs/brand/banner-light.svg" width="100%">
</picture>

**A tiling Wayland compositor for Linux.** It arranges your windows in tiles, columns or on a canvas, draws its own effects, and
reads its config from a Lua file. For people who move between windows mostly from the keyboard. Built on wlroots 0.20.

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-work-1080p.avif?raw=true">
  <img alt="A work session in shale. Applications open as tiles side by side, and two of them are grouped as tabs. A build runs in a scratchpad terminal that one key shows above the other windows. In the Overview, a video window is dragged from workspace 1 to workspace 2." src="https://github.com/0mega24/shale/blob/media/readme-work-1080p.webp?raw=true">
</picture>

**Docs and demos: [docs.omega24.dev/shale](https://docs.omega24.dev/shale/)**

## What it does

### Layouts

Each workspace has its own layout, on each monitor it covers, and you can switch it while windows are open:

- **Tree** (the default). Each new window splits a tile in two, by default the focused tile along its longer side.
- **Columns.** Each window gets a column in a strip that can extend past the edges of the monitor and scrolls to the focused one.
- **Canvas.** Windows sit on a surface larger than the monitor, and you pan the view in any direction.
- **Monocle** shows one window at a time, and a **Lua layout** is a function you write that places the windows.

In every layout, several windows can share one tile as tabs, and a floating window can snap to half of the monitor. Both are
settings that you turn on.

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-tiling-1080p.avif?raw=true">
  <img alt="The same three windows shown as scrolling columns, then on a canvas, then in the tree layout. One window is dragged below another, made floating, and snapped to half of the monitor." src="https://github.com/0mega24/shale/blob/media/readme-tiling-1080p.webp?raw=true">
</picture>

### Features

- **Monitors.** A monitor with a serial number keeps its settings on any port. A workspace can span several monitors. When you
  unplug one, its windows move on, or wait until you reconnect it.
- **Overview.** Live previews of your workspaces and windows. Search for a window, switch to it, or drag it to another workspace.
- **Private windows.** You see them as usual. Supported screenshots, recordings and screen sharing leave them out or show black
  in their place; see the [limits](https://docs.omega24.dev/shale/windows/#limits-of-private-windows).
- **Effects.** Blur, shadows, rounded corners, gradient borders and animations. Each can be tuned or turned off.
- **Lua config.** A reload applies only the settings that changed. Hooks react to changes in the session, and plugins add features.
- **Event stream.** One socket sends the full state, then every change, and accepts every command, for bars and scripts.

Shale also supports Xwayland, session lock, screen sharing, HDR, VRR, zoom, touchscreens, drawing tablets and input methods. The
[comparison](https://docs.omega24.dev/shale/compare/) puts it next to sway, Hyprland and niri.

## Install

**Arch Linux:** run these commands in an empty folder:

```sh
curl -O https://raw.githubusercontent.com/0mega24/shale/main/contrib/arch/PKGBUILD
makepkg -si
```

**NixOS:** add the flake `github:0mega24/shale/v0.1.0-rc.3` to your inputs, then enable the module:

```nix
{
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
}
```

[Install](https://docs.omega24.dev/shale/install/) has the build from source for Arch and Debian testing, a per-user install that
you can roll back, and the config in Nix. Take a [release](https://github.com/0mega24/shale/releases): the `main` branch can break
at any time.

## First use

Install a terminal such as `foot` and a launcher such as `fuzzel`. Then choose **Shale** in your login manager, or run
`shale-session` from a text console (TTY). Without a config of your own, shale opens a terminal that lists the first keys:

| Key | Action |
|---|---|
| Super+Enter | Open a terminal |
| Super+D | Open the launcher |
| Super+Q | Close the window |
| Super+H, J, K, L or an arrow key | Focus the window in that direction; add Shift to move the window there |
| Super+1 to Super+9, Super+0 | Go to that workspace; add Shift to move the window there |
| Super+O | Open the Overview |
| Super+Shift+E twice within one second | Quit shale; this closes all windows |

Your config is `~/.config/shale/init.lua`. Start from a copy of the default one (with Nix it is
[elsewhere](https://docs.omega24.dev/shale/first-steps/#your-own-config)):

```sh
mkdir -p ~/.config/shale
cp /usr/share/shale/init.lua ~/.config/shale/    # built from source: /usr/local/share/shale
shale --check-config                             # reports mistakes; Super+Shift+R reloads the file
```

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-config-1080p.avif?raw=true">
  <img alt="An editor changes init.lua. On each save, the gaps, rounded corners, borders and layout change in the running session." src="https://github.com/0mega24/shale/blob/media/readme-config-1080p.webp?raw=true">
</picture>

`shalec` changes settings and controls windows from a terminal or a script:

```sh
shalec node -f west          # focus the window to the west
shalec config border_width 4
shalec watch                 # the full state, then each change
```

## Status

The current release is 0.1.0-rc.3, a release candidate. Expect breaking changes before 1.0; the [changelog](CHANGELOG.md) lists
them.

Testing on real hardware has only begun. Since 25 December 2026 the maintainer has used shale on two machines: a laptop with
Intel Iris Xe graphics, and a desktop with an NVIDIA GPU on the NVIDIA driver. Shale has never run on AMD graphics, and it has
not been tested with a pen, a touchscreen or an HDR monitor. See the
[known issues](https://docs.omega24.dev/shale/known-issues/).

### Out of scope

Shale manages and draws windows. Bars, widgets and labels over windows belong in a desktop shell, which can build on `shalec`,
the event stream and the standard Wayland protocols. The one in these clips is [Lattice](https://github.com/0mega24/lattice);
shale works with others too. Shale has no interface for compiled plugins and defines no Wayland protocols of its own.

## Docs

- [First steps](https://docs.omega24.dev/shale/first-steps/): your own config, a bar, a screen locker
- [Demos](https://docs.omega24.dev/shale/demos/): every feature in a clip, with the config that gives it
- [Keys](https://docs.omega24.dev/shale/keys/): every default key, and the [examples](contrib/examples) that add more
- [Configuration](https://docs.omega24.dev/shale/configuration/), [settings](https://docs.omega24.dev/shale/settings/),
  [windows](https://docs.omega24.dev/shale/windows/), [monitors](https://docs.omega24.dev/shale/monitors/) and
  [Lua](https://docs.omega24.dev/shale/lua/)
- [IPC](https://docs.omega24.dev/shale/ipc/) and the [event stream](https://docs.omega24.dev/shale/stream/): for scripts and bars

## Build and contribute

```sh
git clone https://github.com/0mega24/shale && cd shale
scripts/install-deps.sh    # Arch, Debian testing
make run                   # shale as a window inside your session; on NixOS: nix run
make check                 # the merge gate
```

Read [CONTRIBUTING.md](CONTRIBUTING.md) first; the [index](docs/README.md) also has the pages about the code. Report security
problems as [SECURITY.md](SECURITY.md) says. The [code of conduct](CODE_OF_CONDUCT.md) applies to everyone.

## Credits

The wallpapers and the video in the clips are from NASA and are not part of shale. NASA does not endorse shale.

- Wallpapers: the Cosmic Cliffs (NASA, ESA, CSA, STScI, 2022); Saturn (NASA/JPL/Space Science Institute, 2008); the Blue Marble
  (Suomi NPP, 2012).
- Video: [GOLD Resources: ISS Airglow](https://images.nasa.gov/details/GSFC_20180124_m12825_ISS_Airglow) (NASA's Goddard Space
  Flight Center, 2018), a time-lapse from the International Space Station, slowed down and smoothed for these clips.

## License

BSD-2-Clause, see [LICENSE](LICENSE). The design was inspired by picom; shale contains none of its code.
