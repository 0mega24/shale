# shale

## Layouts

Each workspace has its own layout, on each monitor it covers, and you can switch it while windows are open.

### Tree

The default. Each new window splits a tile in two, by default the focused tile along its longer side. You choose the side
and resize the tiles by hand.

[New windows split the focused tile in two. When a window closes, its neighbor takes back the space](https://github.com/0mega24/shale/blob/media/tiles-web.mp4)

### Columns

Each window gets a column in a strip that can extend past the edges of the monitor. A new column does not shrink the others.

[Windows open as columns in a strip wider than the monitor. The strip scrolls to show the focused column](https://github.com/0mega24/shale/blob/media/columns-web.mp4)

### Canvas

Windows sit on a surface larger than the monitor. The monitor shows one part of it, the view, which you pan in any direction.

[Windows sit on a surface larger than the monitor, and the view pans across it in every direction](https://github.com/0mega24/shale/blob/media/canvas-web.mp4)

### Monocle and your own

Monocle shows one window at a time. A Lua layout is a function you write that places the windows.

[The windows of one workspace change between layouts from Lua plugins and a layout written in the config](https://github.com/0mega24/shale/blob/media/layouts-web.mp4)

In every layout, several windows can share one tile as tabs, and a floating window can snap to the left, right, top or bottom
half of the monitor. Both are settings that you turn on.

## Features

### Monitors

Each monitor is known by its make, model and serial number, so it keeps its settings on any port. A workspace can span
several monitors. Unplug one, and its windows move on, or wait until you reconnect it.

### Overview

Live previews of your workspaces and windows. Search for a window, switch to it, or drag it to another workspace.

### Private windows

You see them as usual. Supported screenshots, recordings and screen sharing leave them out or show black in their place;
see the [limits](windows.md#limits-of-private-windows).

### Effects

Blur, shadows, rounded corners, gradient borders and animations. Each can be tuned or turned off.

### Lua config

A reload applies only the settings that changed. Hooks react to changes in the session, and Lua plugins add features.

### Event stream

One socket sends the full state, then every change, and accepts every command, for bars and scripts.

Shale also supports Xwayland, session lock, screen sharing, HDR, VRR, zoom, touchscreens, drawing tablets and input methods.
The [demos](demos/index.md) show each feature in a short clip.

## Install

```sh tab="Arch Linux"
curl -O https://raw.githubusercontent.com/0mega24/shale/main/contrib/arch/PKGBUILD && makepkg -si
```

```sh tab="NixOS"
nix run github:0mega24/shale/v0.1.0-rc.3   # try it in a window first
```

[Install](install.md) has the NixOS module, the build from source and a per-user install that you can roll
back.

## Coming from another compositor

| If you use | What is different in shale |
| --- | --- |
| sway | As in sway, you can choose the direction of each split. By default, a new window splits the focused tile along its longer side. Each workspace can also switch to columns, a canvas or a Lua layout. The config is a Lua file. |
| Hyprland | Blur, rounded corners, shadows and animations are built in, as in Hyprland. Extensions are Lua plugins and programs on the event stream; there is no interface for compiled plugins. |
| niri | The columns layout scrolls as in niri. It is one layout among several, chosen per workspace and monitor, and a workspace can span several monitors. |
| bspwm | The `shalec` commands and selectors are modeled on `bspc`. Shale runs on Wayland and draws its own effects, so there is no separate program for them such as picom. |

The [comparison](compare.md) lists features side by side, with sources.

## Status

The current release is 0.1.0-rc.3, a release candidate. Expect breaking changes before 1.0. The
[changelog](../CHANGELOG.md) lists them, along with known bugs.

Testing on real hardware has only begun. Since 25 December 2026 the maintainer has used shale on two machines: a laptop with
Intel Iris Xe graphics, and a desktop with an NVIDIA GPU on the NVIDIA driver. Shale has never run on AMD graphics, and it
has not been tested with a pen, a touchscreen or an HDR monitor. [Known issues](known-issues.md) lists the details.

## Out of scope

Shale manages and draws windows. Bars, widgets and labels over windows belong in a desktop shell, which can build on
`shalec`, the event stream and the standard Wayland protocols. The bar, clock and notifications in these clips come from
Lattice, the desktop shell that the maintainer uses with shale. Shale works with other shells and bars too.

## Credits

The wallpapers and the video in the clips are from NASA and are not part of shale. NASA does not endorse shale.

- Wallpapers: the Cosmic Cliffs (NASA, ESA, CSA, STScI, 2022); Saturn (NASA/JPL/Space Science Institute, 2008); the Blue
  Marble (Suomi NPP, 2012); Jupiter (NASA/JPL-Caltech/SwRI/MSSS/Björn Jónsson); Curiosity (NASA/JPL-Caltech/MSSS); Earthrise
  (Apollo 8).
- Video: [GOLD Resources: ISS Airglow](https://images.nasa.gov/details/GSFC_20180124_m12825_ISS_Airglow) (NASA's Goddard
  Space Flight Center, 2018), a time-lapse from the International Space Station, slowed down and smoothed for these clips.

Shale is licensed under BSD-2-Clause.
