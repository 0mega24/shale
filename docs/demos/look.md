# Look

Each effect can be tuned or turned off.

## Gaps and borders

The gaps around and between the windows grow and shrink, then the border width. Good to find the spacing that suits your monitor.

[The gaps around and between the windows grow and shrink, then the border width](https://github.com/0mega24/shale/blob/media/look_gaps-web.mp4)

```lua
config({outer_gap = 12, inner_gap = 8, border_width = 2})
```

Shows: [`outer_gap`](../settings.md#tree-layout-navigation-and-pointer), [`inner_gap`](../settings.md#tree-layout-navigation-and-pointer),
[`border_width`](../settings.md#tree-layout-navigation-and-pointer)

## Rounded corners

The corners grow rounder, and the border keeps its width all the way around at any radius. A rule gives one application its own radius.

[The corners of the windows grow rounder](https://github.com/0mega24/shale/blob/media/look_corners-web.mp4)

```lua
config("corner.radius", 10)
rule("mpv", {corner = 0})
```

Shows: [`corner.radius`](../settings.md#effects-and-animations), [`corner`](../windows.md#rules)

## Shadows

A shadow appears under each window and changes its size, offset and color. Good to tell floating windows from the tiles below.

[The shadows of the windows appear and change size, offset and color](https://github.com/0mega24/shale/blob/media/look_shadow-web.mp4)

```lua
config({["shadow.enabled"] = true, ["shadow.blur_sigma"] = 14, ["shadow.offset_y"] = 4, ["shadow.color"] = "#0A101899"})
```

Shows: [`shadow.blur_sigma`](../settings.md#effects-and-animations), [`shadow.color`](../settings.md#effects-and-animations),
[`shadow.enabled`](../settings.md#effects-and-animations), [`shadow.offset_x`](../settings.md#effects-and-animations),
[`shadow.offset_y`](../settings.md#effects-and-animations)

## Blur

A translucent terminal blurs the video behind it, and the blur follows what moves. A window needs the `blur` rule option too.

[A translucent terminal over the video: the blur turns on, each blur setting changes in turn, and xray shows the wallpaper in place of the video](https://github.com/0mega24/shale/blob/media/look_blur-web.mp4)

```lua
config({["blur.enabled"] = true, ["blur.passes"] = 3, ["blur.radius"] = 6})
rule("foot", {opacity = 0.85, blur = true})
```

Shows: [`blur.enabled`](../settings.md#effects-and-animations), [`blur.radius`](../settings.md#effects-and-animations),
[`blur.passes`](../settings.md#effects-and-animations), [`blur.saturation`](../settings.md#effects-and-animations),
[`blur.brightness`](../settings.md#effects-and-animations), [`blur.contrast`](../settings.md#effects-and-animations),
[`blur.noise`](../settings.md#effects-and-animations), [`blur.strength`](../settings.md#effects-and-animations),
[`blur.xray`](../settings.md#effects-and-animations), [`blur`](../windows.md#rules)

## Blur, and an animation for the launcher

Blur turns on behind the windows, and the launcher slides up with an animation of its own. `animation.layer.<namespace>` sets the animation of anything a desktop shell draws; `shalec query --layer-surfaces` lists the namespaces.

[Blur turns on behind the windows, and the launcher slides up from the bottom with an animation of its own](https://github.com/0mega24/shale/blob/media/glass-web.mp4)

```lua
config({["blur.enabled"] = true, ["animation.layer.quickshell-launcher"] = "slide-up"})
rule("foot", {opacity = 0.85, blur = true})
```

Shows: [`animation.layer.<namespace>`](../settings.md#effects-and-animations), [`look-glass.lua`](examples.md#look-glasslua)

## Translucent windows

All windows become translucent, except the video, which a rule keeps solid. Good to see the wallpaper or a window behind.

[All windows become translucent, except the video, which a rule excludes](https://github.com/0mega24/shale/blob/media/look_opacity-web.mp4)

```lua
config({["opacity.enabled"] = true, ["opacity.default"] = 0.92})
rule("mpv", {opacity = 1})
```

Shows: [`opacity.default`](../settings.md#effects-and-animations), [`opacity.enabled`](../settings.md#effects-and-animations),
[`opacity`](../windows.md#rules)

## Dim unfocused windows

The windows without focus turn darker, and the dimming follows the focus. Good to find the focused window at a glance.

[The windows without focus turn darker, the dimming follows the focus and takes a color, and an urgent window dims in yellow](https://github.com/0mega24/shale/blob/media/look_dim-web.mp4)

```lua
config({["dim_unfocused.strength"] = 0.25, ["dim_unfocused.fade_ms"] = 150})
```

Shows: [`dim_unfocused.color`](../settings.md#effects-and-animations), [`dim_unfocused.fade_ms`](../settings.md#effects-and-animations),
[`dim_unfocused.strength`](../settings.md#effects-and-animations), [`dim_unfocused.urgent_color`](../settings.md#effects-and-animations)

## Gradient borders

The focused border shows a gradient of up to eight colors that turns around the window and fades when the focus moves.

[The focused border shows a teal to coral gradient that turns around the window, and fades when the focus moves](https://github.com/0mega24/shale/blob/media/borders-web.mp4)

```lua
config({focused_border_color = "#74B9D3,#F89F7D,45deg", ["border.turn_ms"] = 4000, ["border.fade_ms"] = 200})
```

Shows: [`border.fade_ms`](../settings.md#tree-layout-navigation-and-pointer), [`border.turn_ms`](../settings.md#tree-layout-navigation-and-pointer),
[`focused_border_color`](../settings.md#tree-layout-navigation-and-pointer), [`borders.lua`](examples.md#borderslua)

## The flat look

The example `look-flat.lua`: no gaps, square corners, a thin border and no animations. It is the cheapest look to draw.

[The example look-flat.lua: no gaps, square corners, a thin border and no animations](https://github.com/0mega24/shale/blob/media/look-flat-web.mp4)

Shows: [`look-flat.lua`](examples.md#look-flatlua)

## The soft look

The example `look-soft.lua`: gaps, rounded corners, a shadow and short animations.

[The example look-soft.lua: gaps, rounded corners, a shadow and short animations](https://github.com/0mega24/shale/blob/media/look-soft-web.mp4)

Shows: [`look-soft.lua`](examples.md#look-softlua)

## The sunset look

The example `look-sunset.lua` puts light blue and coral on dark blue: on borders, gaps, corners, the shadow, tabs, the preselection, the drop preview and the Overview.

[The sunset look: light blue and coral borders on dark blue while windows open, take the focus and close](https://github.com/0mega24/shale/blob/media/look-sunset-web.mp4)

Shows: [`look-sunset.lua`](examples.md#look-sunsetlua)

Load it next to your config, or copy what you need:

```lua tab="Lua"
config({
    focused_border_color = "#74B9D3,#F89F7D,45deg",
    unfocused_border_color = "#33445A",
    urgent_border_color = "#FACC15",
    ["tabs.focused_color"] = "#F89F7D",
    ["preselect.color"] = "#F89F7D",
    ["overview.selection_color"] = "#F89F7D",
})
```

```nix tab="Nix"
programs.shale.settings = {
  focused_border_color = "#74B9D3,#F89F7D,45deg";
  unfocused_border_color = "#33445A";
  urgent_border_color = "#FACC15";
  tabs.focused_color = "#F89F7D";
  preselect.color = "#F89F7D";
  overview.selection_color = "#F89F7D";
};
```

### Terminal colors to match

The 16 colors of a terminal in the same palette, with `#e7eaef` text on a `#0e151e` background:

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

## Without a clip

The rest of the blur settings, and rule options for blur and dimming:

```lua
config({["blur.tiled_backdrop"] = "exact", ["blur.ignore_transparent"] = true})
rule("waybar", {blur = true, blur_strength = 3, blur_xray = true})
rule("foot", {blur_ignore_transparent = false, dim_unfocused = 0.4})
```

Shows: [`blur.tiled_backdrop`](../settings.md#effects-and-animations), [`blur.ignore_transparent`](../settings.md#effects-and-animations),
[`blur_strength`](../windows.md#rules), [`blur_xray`](../windows.md#rules), [`blur_ignore_transparent`](../windows.md#rules),
[`dim_unfocused`](../windows.md#rules)

### Gaps, a gradient border, rounded corners and shadows

```lua tab="Lua"
config({
    outer_gap = 8,
    inner_gap = 8,
    border_width = 2,
    focused_border_color = "#74B9D3,#F89F7D,45deg",
    ["corner.radius"] = 10,
    ["shadow.enabled"] = true,
})
```

```nix tab="Nix"
programs.shale = {
  settings = {
    outer_gap = 8;
    inner_gap = 8;
    border_width = 2;
    focused_border_color = "#74B9D3,#F89F7D,45deg";
    corner.radius = 10;
    shadow.enabled = true;
  };
};
```

```sh tab="shalec"
shalec config corner.radius 10
```

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
