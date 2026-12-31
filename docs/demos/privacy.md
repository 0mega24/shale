# Private windows and idle

What your monitor shows, what a capture shows, and what happens when nobody is there.

## What you see, and what a recording sees

On the left the monitor, on the right a recording of it: the private window is missing or black. Good for a password manager while you share your screen; see the [limits](../windows.md#limits-of-private-windows).

[On the left, the monitor with a private window. On the right, a recording of the same moments, where the window is missing or black](https://github.com/0mega24/shale/blob/media/private-web.mp4)

```lua
rule("org.keepassxc.KeePassXC", {private = "black"})
rule("firefox:*:*Private Browsing*", {private = "hide"})
```

Shows: [`private`](../windows.md#rules)

## The private example

With the example `private.lua`, the password manager is black in a recording and a private browser window is hidden.

[With private.lua, the password manager is black in a recording and a private browser window is hidden](https://github.com/0mega24/shale/blob/media/private_ex-web.mp4)

Shows: [`private.lua`](examples.md#privatelua)

## Dim when nobody is there

After a time without input the monitors dim, then turn off, and a key wakes them. Then the session can lock, or a command of your own runs.

[After a time without input the monitors dim, then go dark and the lock screen shows; a key brings the windows back](https://github.com/0mega24/shale/blob/media/idle-web.mp4)

```lua
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 330000, action = "off"},
    {timeout_ms = 900000, action = "systemctl suspend", power = "battery"},  -- only on battery
})
config({["idle.fade_ms"] = 800, ["idle.dim_color"] = "#00000090", ["idle.power_fade_ms"] = 500})
```

Shows: [`idle`](../configuration.md#the-calls), [`idle timeout_ms`](../configuration.md#the-calls), [`idle action`](../configuration.md#the-calls),
[`idle power`](../configuration.md#the-calls), [`idle.fade_ms`](../settings.md#scratchpad-bindings-session-and-idle),
[`idle.dim_color`](../settings.md#scratchpad-bindings-session-and-idle), [`idle.power_fade_ms`](../settings.md#scratchpad-bindings-session-and-idle)

### What starts after login, and what happens while you are away

```lua tab="Lua"
autostart({"waybar", "swaybg -i ~/wallpaper.png"})
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 600000, action = "swaylock -f"},
    {timeout_ms = 900000, action = "off"},
})
```

```nix tab="Nix"
programs.shale = {
  autostart = [ "waybar" "swaybg -i ~/wallpaper.png" ];
  idle = [
    { timeout_ms = 300000; action = "dim"; }
    { timeout_ms = 600000; action = "swaylock -f"; }
    { timeout_ms = 900000; action = "off"; }
  ];
};
```

Shows: [`autostart`](../configuration.md#the-calls), [`programs.shale.autostart`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
