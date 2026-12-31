# Colors

Shale's clips and icon share one palette: a sunset over a river, with dark slate, teal, coral and gold. This page is its
only source.

## The palette

Each color has a dark and a light value, for a page in dark mode and in light mode.

| Name | Dark | Light | Use |
|---|---|---|---|
| `page` | `#0e151e` | `#f8f9fb` | The background |
| `deep` | `#0a1018` | `#e8edf3` | The header and the sidebar |
| `panel` | `#151d29` | `#e8edf3` | Cards, code and tables |
| `line` | `#2a394c` | `#ccd6e2` | Borders |
| `text` | `#e7eaef` | `#1a2431` | Text |
| `muted` | `#9eb0c7` | `#4a5a6e` | Secondary text |
| `teal` | `#74b9d3` | `#1b6381` | Where you can go: links, the current page, the second button. Keywords in code |
| `coral` | `#f89f7d` | `#a8432a` | What matters: the main button, marks, the line under headings, setting names, table heads. Strings in code |
| `gold` | `#fac08c` | `#855510` | Small lights: numbers in code, tips |
| `green` | `#b4c6a7` | `#3f6530` | Success, and the fourth color of code |

Teal, coral and gold never fill large areas; the page stays dark slate or pale
gray.

## The logo

The logo uses teal, coral and gold in the light and dark values above, and three colors of its own. The files are in
[branding](../branding/README.md).

| Name | Value | Use |
|---|---|---|
| `slate` | `#46607e` | The fourth tile, the same on light and dark |
| `ink` | `#231f20` | The name on light, and the ground on dark |
| `white` | `#ffffff` | The name on dark, and the ground on light |

## Contrast

Every color that text uses (`text`, `muted`, `teal`, `coral`, `gold` and `green`) has a contrast of at least 4.5:1 on
`page` and on `panel`, in both modes, and so has `page` on `coral`, the text of the main button. Borders of controls have at
least 3:1.

## Window states in the clips

The clips use these border colors. Each is a setting of shale; [Settings](settings.md#tree-layout-navigation-and-pointer) lists them.

| State | Color | Setting |
|---|---|---|
| Focused | `#74B9D3,#F89F7D,45deg`, teal to coral | `focused_border_color` |
| Not focused | `#33445A` | `unfocused_border_color` |
| Urgent | `#FACC15` | `urgent_border_color` |
| Recorded | `#F43F5E` | `recording_border_color` |
| Private | `#A78BFA` | `private_border_color` |
| Protected | `#34D399` | `protected_border_color` |
| Sticky | `#9FD0E2` | `sticky_border_color` |

## Wallpapers and video

The clips show only NASA's wallpapers and a NASA film. They are not part of shale, and NASA does not endorse shale. No
wallpaper of anyone else is in them: an image goes in only with its license.

- Wallpapers: the Cosmic Cliffs (NASA, ESA, CSA, STScI, 2022); Saturn (NASA/JPL/Space Science Institute, 2008); the Blue
  Marble (Suomi NPP, 2012); Jupiter (NASA/JPL-Caltech/SwRI/MSSS/Björn Jónsson); Curiosity (NASA/JPL-Caltech/MSSS); Earthrise
  (Apollo 8).
- Video: [GOLD Resources: ISS Airglow](https://images.nasa.gov/details/GSFC_20180124_m12825_ISS_Airglow) (NASA's Goddard
  Space Flight Center, 2018), a time-lapse from the International Space Station, slowed down and smoothed for these clips.

## Use the palette in your config

The example [look-sunset.lua](../contrib/examples/look-sunset.lua) puts the palette on borders, gaps, corners, the shadow,
tabs, the preselection, the drop preview and the Overview. Load it next to your config, or copy what you need:

```lua
config({
    focused_border_color = "#74B9D3,#F89F7D,45deg",
    unfocused_border_color = "#33445A",
    urgent_border_color = "#FACC15",
    ["tabs.focused_color"] = "#F89F7D",
    ["preselect.color"] = "#F89F7D",
    ["overview.selection_color"] = "#F89F7D",
})
```

The same in Nix:

```nix
programs.shale.settings = {
  focused_border_color = "#74B9D3,#F89F7D,45deg";
  unfocused_border_color = "#33445A";
  urgent_border_color = "#FACC15";
  tabs.focused_color = "#F89F7D";
  preselect.color = "#F89F7D";
  overview.selection_color = "#F89F7D";
};
```

### Terminal colors

The 16 colors of a terminal in the same palette, with `text` on `page` as foreground and background:

| Color | Normal | Bright |
|---|---|---|
| Black | `#0a1018` | `#2a394c` |
| Red | `#e06c5a` | `#f89f7d` |
| Green | `#8fb07c` | `#b4c6a7` |
| Yellow | `#e0a86a` | `#fac08c` |
| Blue | `#4f9cbd` | `#74b9d3` |
| Magenta | `#a78bfa` | `#c4b1fc` |
| Cyan | `#6fb8b8` | `#9fd0e2` |
| White | `#9eb0c7` | `#e7eaef` |

For foot, in `~/.config/foot/foot.ini`:

```ini
[colors]
foreground=e7eaef
background=0e151e
regular0=0a1018
regular1=e06c5a
regular2=8fb07c
regular3=e0a86a
regular4=4f9cbd
regular5=a78bfa
regular6=6fb8b8
regular7=9eb0c7
bright0=2a394c
bright1=f89f7d
bright2=b4c6a7
bright3=fac08c
bright4=74b9d3
bright5=c4b1fc
bright6=9fd0e2
bright7=e7eaef
```
