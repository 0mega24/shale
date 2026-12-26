# Animation

Give an animation a name, then use it for all windows, for one application, or for a bar.

## An animation of your own

Windows rise from below with a small bounce, then the same steps with a calm animation; the video has its own. Opening, showing, hiding, closing and moving each have a duration, curve, scale and offset.

[Windows rise from below with a small bounce, then the same steps with a calm animation, and the video with its own](https://github.com/0mega24/shale/blob/media/bouncy-web.mp4)

```lua
animation("rise", {open = {duration_ms = 260, offset_dy = 60, curve = "cubic-bezier(0.2,1.3,0.4,1)"}})
config("animation.profile", "rise")
rule("mpv", {animation = "rise"})
```

Shows: [`animation`](../configuration.md#the-calls), [`animation.profile`](../settings.md#effects-and-animations), [`animation`](../windows.md#rules)

## Every part of an animation

A definition has a table for each kind of change, and each table the same fields. What a table leaves out comes from `default`:

```lua
animation("all", {
    open = {duration_ms = 200, opacity_from = 0, opacity_to = 1, scale_from = 0.9, curve = "ease-out"},
    show = {duration_ms = 150, tracks = {"opacity"}},
    hide = {duration_ms = 120, tracks = {"opacity", "offset"}, offset_dx = 0, offset_dy = 40},
    close = {duration_ms = 120, opacity_to = 0, curve = "linear"},
    geometry = {duration_ms = 180, curve = "cubic-bezier(0.2,0.9,0.3,1)"},
})
```

Shows: [`animation open`](../lua.md#animations), [`animation show`](../lua.md#animations), [`animation hide`](../lua.md#animations),
[`animation close`](../lua.md#animations), [`animation geometry`](../lua.md#animations), [`animation duration_ms`](../lua.md#animations),
[`animation opacity_from`](../lua.md#animations), [`animation opacity_to`](../lua.md#animations), [`animation scale_from`](../lua.md#animations),
[`animation offset_dx`](../lua.md#animations), [`animation offset_dy`](../lua.md#animations), [`animation curve`](../lua.md#animations),
[`animation tracks`](../lua.md#animations)

### A named animation, used for all windows

```lua tab="Lua"
animation("rise", {
    open = {duration_ms = 260, offset_dy = 60,
            curve = "cubic-bezier(0.2,1.3,0.4,1)"},
    close = {duration_ms = 120},
})
config("animation.profile", "rise")
```

```nix tab="Nix"
programs.shale = {
  animations.rise = {
    open = {
      duration_ms = 260;
      offset_dy = 60;
      curve = "cubic-bezier(0.2,1.3,0.4,1)";
    };
    close.duration_ms = 120;
  };
  settings.animation.profile = "rise";
};
```

```sh tab="shalec"
shalec config animation.profile rise
```

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
