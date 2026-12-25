# shale

Shale is a tiling Wayland compositor on wlroots 0.20, with its own renderer for blur, corners and shadows. You configure it in Lua
and control it with `shalec`, whose commands follow bspwm.

![Programs open as tiles, two of them become tabs, a build runs in a drop-down terminal, and in the Overview a film is dragged from workspace 1 to workspace 2](https://github.com/0mega24/shale/blob/media/readme-work-1080p.webp?raw=true)

- Tiles in a tree that you shape yourself, columns side by side that are wider than the monitor, a plane without an end, or a layout that you write in Lua.
- An Overview of all windows, live, to drag them from one workspace to another.
- Blur, shadows, rounded corners, borders with a gradient, and animations, each as you like it or off.
- Xwayland, session lock, screen sharing, HDR, VRR, zoom, touch, tablets and input methods.

The same three windows as columns, on a canvas, as tiles, and one of them floating:

![Three windows stand in columns, then on a canvas, then as tiles; one is dragged below another, floats, and snaps to a half of the screen](https://github.com/0mega24/shale/blob/media/readme-tiling-1080p.webp?raw=true)

Several monitors: each keeps its settings on any connector, a workspace can be on several, and windows come home after a replug.

`init.lua` has the keys, rules, hooks, plugins, programs at the start, and what happens when you are away. A reload changes only what
changed. A private window stays out of what you share. One socket has the full state, each change, and the commands, for a bar or a script.

Here the editor tells shale to load the config at each save:

![A config in Lua is edited, and at each save the gaps, the corners, the borders and the layout of the screen change](https://github.com/0mega24/shale/blob/media/readme-config-1080p.webp?raw=true)

The bar, the clock and the notifications in the clips are Lattice, a shell of its own; shale works with
others too. [Credits](#credits) names the pictures and the film.

## State

The newest release, 0.1.0-rc.2, is one to try. Expect breaking changes before 1.0; the [changelog](CHANGELOG.md) has them, and the
known bugs. Since 25 December 2026 its maintainer works in it on two machines: a laptop with Intel Iris Xe graphics, and a desktop with a
card of NVIDIA and its driver. That is a first day, not a proof. It has never run on AMD graphics. Also not checked: a pen, a touch
panel, and a monitor that shows HDR.

## Install

Take a [release](https://github.com/0mega24/shale/releases), a tag `vX.Y.Z`. The branch `main` is the development version: it can be broken
at any time.

On NixOS add the flake `github:0mega24/shale/v0.1.0-rc.2` to your inputs, and to the configuration:

```nix
{
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
}
```

[NixOS](docs/building.md#nixos) has the rest: where `inputs` comes from, a terminal, and the config in Nix.

On Arch and Debian testing:

```sh
git clone --branch v0.1.0-rc.2 https://github.com/0mega24/shale
cd shale
scripts/install-deps.sh
meson setup build --buildtype=release --force-fallback-for=wlroots-0.20
meson compile -C build
sudo meson install -C build --skip-subprojects
```

[Build and install](docs/building.md) has the other ways, also one that you can roll back.

## Start

Install a terminal such as `foot` and a launcher such as `fuzzel`. Then choose **Shale** in the login manager, or run `shale-session`
on a text console. Without a config of your own you have these keys. The [key map](docs/keys.md) has all of them, and those of the
examples in [contrib/examples](contrib/examples), one short file for each feature that you can add:

| Key | |
|---|---|
| Super+Enter | a terminal |
| Super+D | the launcher |
| Super+Q | close the window |
| Super+H, J, K, L or an arrow | focus the window on that side; with Shift, move the window there |
| Super+1 to 9, and 0 | go to a workspace; with Shift, move the window there |
| Super+O | the Overview |
| Super+Shift+E, twice | quit |

To try it first, `make run` in the clone opens shale as a window inside your present session. It needs a GPU, and the packages of
`scripts/install-deps.sh`. On NixOS `nix run` in the clone does it.

## Configure

The config is `~/.config/shale/init.lua`. Copy the first one and change it:

```sh
mkdir -p ~/.config/shale
cp /usr/local/share/shale/init.lua ~/.config/shale/
shale --check-config       # finds mistakes; Super+Shift+R loads the file
```

With Nix the first config is in [another place](docs/first-steps.md#your-own-config).

[Configuration](docs/configuration.md) is the reference: every setting, rule and hook. `shalec` does the same from a terminal or a script:

```sh
shalec node -f west          # focus the window to the west
shalec config border_width 4
shalec watch                 # the full state, then each change
```

## Out of scope

Bars, widgets and labels over windows belong in a shell, on top of `shalec` and the standard protocols. Shale has no
native plugins and no Wayland protocols of its own.

## More

All pages are in the [index](docs/README.md). To help, read [CONTRIBUTING.md](CONTRIBUTING.md). Report a security problem
as [SECURITY.md](SECURITY.md) says. The [code of conduct](CODE_OF_CONDUCT.md) holds for everyone.

BSD-2-Clause, see [LICENSE](LICENSE). picom inspired the design; shale has no code of it.

## Credits

The wallpapers and the film in the clips are from NASA and are not part of shale. NASA does not endorse shale.

- Wallpapers: the Cosmic Cliffs (NASA, ESA, CSA, STScI, 2022); Saturn (NASA/JPL/Space Science Institute, 2008); the Blue Marble
  (Suomi NPP, 2012).
- Film: [GOLD Resources: ISS Airglow](https://images.nasa.gov/details/GSFC_20180124_m12825_ISS_Airglow) (NASA's Goddard Space Flight
  Center, 2018), a time lapse from the International Space Station, slowed down and smoothed here.
