# Compared with others

This page lists features of shale next to three other Wayland compositors. Each entry comes from the project's own
documentation, as of December 2026. "Not documented there" means that the documentation does not say; the feature may still
exist. Corrections are welcome as [issues](https://github.com/0mega24/shale/issues).

For speed and memory, [Performance](performance.md) describes how to measure shale next to sway and SwayFX on your own
machine.

## Placing windows

| Feature | shale | sway | Hyprland | niri |
| --- | --- | --- | --- | --- |
| Tree of tiles | Yes: any number of windows in a split | Yes: any number of windows in a split | Partly: two windows in a split | No: columns are its main layout |
| Scrolling columns | Yes | No: its layouts are splits, stacking and tabs | Yes | Yes: its main layout |
| Canvas that pans in every direction | Yes | No: its layouts are splits, stacking and tabs | Not documented there; its scrolling layout moves in one direction | Not documented there |
| Layouts written by the user | Yes: in Lua | No: its layouts are splits, stacking and tabs | Yes: in Lua | Not documented there |
| Tabs | Yes: a row without titles, or drawn by a desktop shell | Yes | Yes: as groups | Yes: in a column |
| Drag a window to snap it to half of the monitor | Yes | Not documented there | Not documented there; it snaps windows to edges | Not documented there |
| Scratchpad | Yes | Yes | Yes: as special workspaces | Not documented there |

## Monitors

| Feature | shale | sway | Hyprland | niri |
| --- | --- | --- | --- | --- |
| One workspace across several monitors | Yes: tree, columns or canvas | Not documented there | Not documented there | No: each monitor has its own workspaces |
| Variable refresh rate | Yes | Yes | Yes | Yes |
| HDR | Partly: not yet tested on an HDR monitor | Yes: with its Vulkan renderer | Yes: experimental | Not documented there |
| Tearing for fullscreen games | Yes | Yes | Yes | Not documented there |
| Zoom | Yes | Not documented there | Yes | No: other programs, such as wooz |

## Looks

| Feature | shale | sway | Hyprland | niri |
| --- | --- | --- | --- | --- |
| Blur, rounded corners, shadows | Yes | Partly: in the fork SwayFX | Yes | Yes: blur since 26.04 |
| Gradient borders | Yes: they can rotate | No: one color for each part of a border | Yes: they can rotate | Yes |
| Overview | Yes: three styles | Not documented there | Not documented there | Yes |
| Swipes that follow the fingers | Yes | No: a swipe runs a command | Yes: 1:1 trackpad gestures | Not documented there; swipes switch workspaces and move the view |

## Config and extensions

| Feature | shale | sway | Hyprland | niri |
| --- | --- | --- | --- | --- |
| Config language | Lua | its own, close to i3 | Lua | KDL |
| Plugins | Yes: Lua plugins | Not documented there | Yes: C++, built against the headers of the same version | Not documented there |
| Event stream for bars | Yes | Yes | Yes | Yes |
| Hide a window from captures | Yes: black, or what is behind it | Not documented there | Yes: black | Partly: black in 26.04; hiding the window comes in its next release |
| X11 applications | Yes: Xwayland | Yes: Xwayland | Yes: Xwayland | Yes: xwayland-satellite |

## The project

| Feature | shale | sway | Hyprland | niri |
| --- | --- | --- | --- | --- |
| Written in | C, on wlroots | C, on wlroots | C++, on its own library aquamarine | Rust, on Smithay |
| Latest version | 0.1.0-rc.3, December 2026 | 1.12, May 2026 | 0.57.2, November 2026 | 26.04, April 2026 |

## Sources

- sway: [release 1.12](https://github.com/swaywm/sway/releases/tag/1.12), its man pages
  [sway(5)](https://github.com/swaywm/sway/blob/1.12/sway/sway.5.scd) and
  [sway-output(5)](https://github.com/swaywm/sway/blob/1.12/sway/sway-output.5.scd), and [SwayFX](https://github.com/wlrfx/swayfx)
- Hyprland: [the wiki](https://wiki.hypr.land/), its [plugins page](https://wiki.hypr.land/hyprland-plugins/using-plugins/) and the
  [release notes of 0.57](https://hypr.land/news/update57/)
- niri: [the repository](https://github.com/niri-wm/niri) and [the documentation](https://niri-wm.github.io/niri/)
- shale: [Features in the README](../README.md#features), [Known issues](known-issues.md) and the reference pages
