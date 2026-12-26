# Workspaces and touchpad

Switch workspaces by key, by command, or with three fingers.

## Switch workspaces

Switch workspaces and choose how the change looks: at once, sliding or fading. Good for one workspace per task.

[Super and a number change the workspace; the change is instant, fades or slides, as a command sets it](https://github.com/0mega24/shale/blob/media/works-web.mp4)

```lua
config("animation.workspace_change", "slide")  -- or "fade", or "none"
bind("super+2", "shalec workspace -f 2")
```

Shows: [`animation.workspace_change`](../settings.md#effects-and-animations),
[`workspace --focus`](../ipc.md#workspace-for-a-workspace-on-all-its-monitors), [`workspaces.lua`](examples.md#workspaceslua),
[`Super+0 to 9`](../keys.md#default-keys-initlua)

## Swipes that follow the fingers

A three-finger swipe moves the workspaces with the fingers, scrolls a strip of columns or pans a canvas; four fingers up open the Overview. Good on a laptop without a mouse.

[A three-finger swipe moves the workspaces with the fingers and a short one springs back; on columns the strip scrolls, on a canvas the view pans; four fingers up open the Overview](https://github.com/0mega24/shale/blob/media/f_works-web.mp4)

```lua
config("gestures.follow_fingers", true)
gesture("swipe:4:up", "shalec overview open", {label = "Open the Overview"})
```

Shows: [`gestures.follow_fingers`](../settings.md#turning-devices-off), [`gesture`](../configuration.md#the-calls),
[`gesture label`](../configuration.md#the-calls), [`programs.shale.gestures`](../install.md#the-configuration-in-nix),
[`laptop.lua`](examples.md#laptoplua)

## Without a clip

Close a whole workspace, focus one subspace, and react to both:

```sh
shalec workspace --close 3   # ask every window of workspace 3 to close
shalec subspace -f 2         # focus subspace 2; the other monitors show the rest of its workspace
```

```lua
on("subspace", function(new, old)
    if new and new.shown and not (old and old.shown) then shale.spawn("logger -t shale subspace") end
end)
on("workspace", function(new, old)
    if not new then shale.spawn("logger -t shale workspace-gone") end
end)
```

Shows: [`workspace --close`](../ipc.md#workspace-for-a-workspace-on-all-its-monitors),
[`subspace --focus`](../ipc.md#subspace-for-the-subspaces-of-a-monitor), [`subspace`](../lua.md#hooks), [`workspace`](../lua.md#hooks)

### Touchpad settings, swipes that follow the fingers, and a gesture of your own

```lua tab="Lua"
input("type:touchpad", {
    natural_scroll = true,
    disable_while_typing = true,
})
config("gestures.follow_fingers", true)
gesture("swipe:4:up", "shalec overview open")
```

```nix tab="Nix"
programs.shale = {
  inputs."type:touchpad" = {
    natural_scroll = true;
    disable_while_typing = true;
  };
  settings.gestures.follow_fingers = true;
  gestures."swipe:4:up" = "shalec overview open";
};
```

```sh tab="shalec"
shalec config -i type:touchpad input.natural_scroll true
```

Shows: [`programs.shale.inputs`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
