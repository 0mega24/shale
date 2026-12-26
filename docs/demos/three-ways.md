# Lua, Nix and shalec

Every setting exists in Lua, in the Nix modules and over IPC. What you set in `init.lua` or in Nix stays. `shalec` changes the running session until shale restarts; a value set with it also survives a reload, until that line of the file changes.

## One setting, three ways

```lua tab="Lua"
monitor("DEL:U2720Q:ABC123", {name = "desk"})
config("corner.radius", 10)
config_for("desk", "outer_gap", 16)
```

```nix tab="Nix"
programs.shale.monitors."DEL:U2720Q:ABC123".name = "desk";
programs.shale.settings.corner.radius = 10;
programs.shale.scopes.desk.outer_gap = 16;
```

```sh tab="shalec"
shalec config corner.radius 10
shalec config -m desk outer_gap 16
```

![Three windows with large round corners](https://github.com/0mega24/shale/raw/media/look_corners-still.jpg)

## Every Nix option

This home-manager config uses every option of `programs.shale`. Below it is the `init.lua` that the module writes from it. On NixOS, `extraSessionCommands` runs before the session starts, and `extraPackages` is the list of programs installed with shale, which you replace (default: `xdg-user-dirs`).

[home.nix](outputs/home.nix "show")

[init.lua, as the module writes it](outputs/nix-init.lua "show")

```nix
# NixOS
programs.shale = {
  enable = true;
  extraSessionCommands = "export WLR_DRM_DEVICES=/dev/dri/card1";
  extraPackages = [ pkgs.foot pkgs.fuzzel ];
};
```

Shows: [`programs.shale.extendFirstConfig`](../install.md#the-configuration-in-nix),
[`programs.shale.settings`](../install.md#the-configuration-in-nix), [`programs.shale.scopes`](../install.md#the-configuration-in-nix),
[`programs.shale.inputs`](../install.md#the-configuration-in-nix), [`programs.shale.mirrors`](../install.md#the-configuration-in-nix),
[`programs.shale.scratchpads`](../install.md#the-configuration-in-nix), [`programs.shale.layerAnimations`](../install.md#the-configuration-in-nix),
[`programs.shale.animations`](../install.md#the-configuration-in-nix), [`programs.shale.monitors`](../install.md#the-configuration-in-nix),
[`programs.shale.workspaces`](../install.md#the-configuration-in-nix), [`programs.shale.rules`](../install.md#the-configuration-in-nix),
[`programs.shale.binds`](../install.md#the-configuration-in-nix), [`programs.shale.gestures`](../install.md#the-configuration-in-nix),
[`programs.shale.hooks`](../install.md#the-configuration-in-nix), [`programs.shale.commands`](../install.md#the-configuration-in-nix),
[`programs.shale.layouts`](../install.md#the-configuration-in-nix), [`programs.shale.autostart`](../install.md#the-configuration-in-nix),
[`programs.shale.idle`](../install.md#the-configuration-in-nix), [`programs.shale.extraLua`](../install.md#the-configuration-in-nix),
[`programs.shale.plugins`](../install.md#the-configuration-in-nix), [`programs.shale.luaModules`](../install.md#the-configuration-in-nix),
[`programs.shale.enable`](../install.md#the-configuration-in-nix), [`programs.shale.extraSessionCommands`](../install.md#the-configuration-in-nix),
[`programs.shale.extraPackages`](../install.md#the-configuration-in-nix), [`programs.shale.package`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
