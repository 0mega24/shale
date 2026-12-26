# shale

Shale is a tiling Wayland compositor for Linux: it draws your windows and arranges them in tiles, so you can
move, resize and switch between them mostly from the keyboard. Shale is built on wlroots 0.20, draws its own effects
(blur, rounded corners and shadows), and reads its config from a Lua file.

**Documentation and demos: [docs.omega24.dev/shale](https://docs.omega24.dev/shale/)**

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-work-1080p.avif?raw=true">
  <img alt="A work session in shale. Applications open as tiles side by side, and two of them are grouped as tabs. A build runs in a scratchpad terminal that one key shows above the other windows. In the Overview, a video window is dragged from workspace 1 to workspace 2." src="https://github.com/0mega24/shale/blob/media/readme-work-1080p.webp?raw=true">
</picture>

## Layouts

Each workspace has its own layout, on each monitor it covers, and you can switch it while windows are open:

- **Tree layout** (the default). Each new window splits a tile in two, by default the focused tile along its longer side. You
  can choose the side and resize the tiles by hand.
- **Columns layout** (scrolling columns). Each window gets a column in a strip that can extend past the edges of the monitor.
  A new column does not shrink the others, and the strip scrolls to bring the focused column into view.
- **Canvas.** Windows sit on a surface larger than the monitor. The monitor shows one part of it, the view, which you pan in
  any direction.
- **Monocle** shows one window at a time, and a **Lua layout** is a function you write that places the windows.

In every layout, several windows can share one tile as tabs, and a floating window can snap to the left, right, top or bottom
half of the monitor. Both are settings that you turn on.

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-tiling-1080p.avif?raw=true">
  <img alt="The same three windows shown as scrolling columns, then on a canvas, then in the tree layout. One window is dragged below another, made floating, and snapped to half of the monitor." src="https://github.com/0mega24/shale/blob/media/readme-tiling-1080p.webp?raw=true">
</picture>

## Coming from another compositor

| If you use | What is different in shale |
|---|---|
| sway | As in sway, you can choose the direction of each split. By default, a new window splits the focused tile along its longer side. Each workspace can also switch to columns, a canvas or a Lua layout. The config is a Lua file. |
| Hyprland | Blur, rounded corners, shadows and animations are built in, as in Hyprland. Extensions are Lua plugins and programs on the event stream; there is no interface for compiled plugins. |
| niri | The columns layout scrolls as in niri. It is one layout among several, chosen per workspace and monitor, and a workspace can span several monitors. |
| bspwm | The `shalec` commands and selectors are modeled on `bspc`. Shale runs on Wayland and draws its own effects, so there is no separate program for them such as picom. |

## Features

- **Monitors.** Shale recognizes each monitor by its make, model and serial number, so a monitor with a serial number keeps its
  settings on any port. A spanning workspace covers several monitors. When you unplug a monitor, its windows move to the next
  monitor in the workspace's list, or wait until you reconnect it.
- **Overview.** Live previews of your workspaces and windows. Search for a window, switch to it, or drag it to another workspace.
- **Private windows.** You see them as usual. Supported screenshots, recordings and screen sharing leave them out or show black
  in their place; see the [limits](docs/windows.md#limits-of-private-windows).
- **Effects.** Blur, shadows, rounded corners, gradient borders and animations. Each can be tuned or turned off.
- **Lua config.** A reload applies only the settings that changed. Hooks react to changes in the session, and Lua plugins add
  features.
- **Event stream.** One socket sends the full state, then every change, and accepts every command, for bars and scripts.

Shale also supports Xwayland, session lock, screen sharing, HDR, VRR, zoom, touchscreens, drawing tablets and input methods.

The bar, clock and notifications in these clips come from Lattice, the desktop shell that the maintainer uses with shale.
Shale works with other shells and bars too. Image and video sources are listed under [Credits](#credits).

## Status

The current release is 0.1.0-rc.3, a release candidate. Expect breaking changes before 1.0. The [changelog](CHANGELOG.md)
lists them, along with known bugs.

Testing on real hardware has only begun. Since 25 December 2026 the maintainer has used shale on two machines: a laptop with
Intel Iris Xe graphics, and a desktop with an NVIDIA GPU on the NVIDIA driver. Shale has never run on AMD graphics, and it has
not been tested with a pen, a touchscreen or an HDR monitor. [Known issues](docs/known-issues.md) lists the details.

## Install

Install a [release](https://github.com/0mega24/shale/releases) (tags `vX.Y.Z`). The `main` branch is under development and can
break at any time.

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

The [NixOS section](docs/install.md#nixos) explains where `inputs` comes from, how to add a terminal, and how to write the
config in Nix.

**From source** on Arch and Debian testing:

```sh
git clone --branch v0.1.0-rc.3 https://github.com/0mega24/shale
cd shale
scripts/install-deps.sh
meson setup build --buildtype=release --force-fallback-for=wlroots-0.20
meson compile -C build
sudo meson install -C build --skip-subprojects
```

[Install](docs/install.md) covers the other options, including a per-user install that you can roll back.

## First run

Install a terminal such as `foot` and a launcher such as `fuzzel`. Then choose **Shale** in your login manager, or run
`shale-session` from a text console (TTY).

Without a config of your own, shale opens a terminal that lists these default key bindings:

| Key | Action |
|---|---|
| Super+Enter | Open a terminal |
| Super+D | Open the launcher |
| Super+Q | Close the window |
| Super+H, J, K, L or an arrow key | Focus the window in that direction; add Shift to move the window there |
| Super+1 to Super+9, Super+0 | Go to that workspace; add Shift to move the window there |
| Super+O | Open the Overview |
| Super+Shift+E twice within one second | Quit shale; this closes all windows |

The [key reference](docs/keys.md) lists every default binding. It also covers the [examples](contrib/examples): short files
that each add one feature and its keys.

To try shale without logging out, run `make run` in the clone. Shale then opens as a window inside your current session. This
needs a GPU and the packages that `scripts/install-deps.sh` installs. On NixOS, run `nix run` in the clone instead.

## Configure

The config is `~/.config/shale/init.lua`. Start from a copy of the default config:

```sh
mkdir -p ~/.config/shale
cp /usr/local/share/shale/init.lua ~/.config/shale/
shale --check-config       # reports mistakes; Super+Shift+R reloads the file
```

If you installed with Nix, the default config is elsewhere: see [First steps](docs/first-steps.md#your-own-config).

In this clip, an editor saves `init.lua` and shale reloads the config each time:

<picture>
  <source type="image/avif" srcset="https://github.com/0mega24/shale/blob/media/readme-config-1080p.avif?raw=true">
  <img alt="An editor changes init.lua. On each save, the gaps, rounded corners, borders and layout change in the running session." src="https://github.com/0mega24/shale/blob/media/readme-config-1080p.webp?raw=true">
</picture>

[Configuration](docs/configuration.md) documents every setting, rule and hook. It also explains what a mistake does: most
mistakes skip only the item they are in, and a syntax error on reload keeps the running config.

`shalec` changes settings and controls windows from a terminal or a script:

```sh
shalec node -f west          # focus the window to the west
shalec config border_width 4
shalec watch                 # the full state, then each change
```

## Out of scope

Shale manages and draws windows. Bars, widgets and labels over windows belong in a desktop shell, which can build on `shalec`,
the event stream and the standard Wayland protocols. Shale has no interface for compiled plugins and defines no Wayland
protocols of its own.

## Documentation and contributing

All pages are listed in the [documentation index](docs/README.md). To contribute, read [CONTRIBUTING.md](CONTRIBUTING.md).
Report security problems as described in [SECURITY.md](SECURITY.md). The [code of conduct](CODE_OF_CONDUCT.md) applies to
everyone.

## License

BSD-2-Clause; see [LICENSE](LICENSE). The design was inspired by picom; shale contains none of its code.

## Credits

The wallpapers and the video in the clips are from NASA and are not part of shale. NASA does not endorse shale.

- Wallpapers: the Cosmic Cliffs (NASA, ESA, CSA, STScI, 2022); Saturn (NASA/JPL/Space Science Institute, 2008); the Blue Marble
  (Suomi NPP, 2012).
- Video: [GOLD Resources: ISS Airglow](https://images.nasa.gov/details/GSFC_20180124_m12825_ISS_Airglow) (NASA's Goddard Space
  Flight Center, 2018), a time-lapse from the International Space Station, slowed down and smoothed for these clips.
