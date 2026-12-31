# Keys and session

The default key bindings, what you bind yourself, and what happens when the config has a mistake.

## The default keys

Without a config of your own these keys open a terminal and the launcher, move the focus and windows, switch workspaces, and open the Overview; [Keys](../keys.md) lists them all.

[The default config: a terminal, the launcher, focus and move by direction, a window sent to another workspace, the Overview, windows closed, and the quit key waiting for its second press](https://github.com/0mega24/shale/blob/media/keys-web.mp4)

Shows: [`Super+Enter`](../keys.md#default-keys-initlua), [`Super+D`](../keys.md#default-keys-initlua), [`Super+Q`](../keys.md#default-keys-initlua),
[`Super+O`](../keys.md#default-keys-initlua), [`Super+H or Super+Left`](../keys.md#default-keys-initlua),
[`Super+J or Super+Down`](../keys.md#default-keys-initlua), [`Super+K or Super+Up`](../keys.md#default-keys-initlua),
[`Super+L or Super+Right`](../keys.md#default-keys-initlua), [`Super+Shift+H or Super+Shift+Left`](../keys.md#default-keys-initlua),
[`Super+Shift+J or Super+Shift+Down`](../keys.md#default-keys-initlua), [`Super+Shift+K or Super+Shift+Up`](../keys.md#default-keys-initlua),
[`Super+Shift+L or Super+Shift+Right`](../keys.md#default-keys-initlua), [`Super+0 to 9`](../keys.md#default-keys-initlua),
[`Super+Shift+0 to 9`](../keys.md#default-keys-initlua), [`Super+Shift+E, twice`](../keys.md#default-keys-initlua)

## Keep the computer awake

One command holds off every idle step until you turn it off. Another one puts a monitor to sleep until the next key. Good during a talk or a long download.

[One command holds off every idle step until it is turned off, and another one puts one monitor to sleep](https://github.com/0mega24/shale/blob/media/n_awake-web.mp4)

```lua
bind("super+shift+a", "shalec wm --stay-awake toggle")
bind("super+shift+o", "shalec monitor all --awake false")  -- until the next key
rule("mpv", {idle_inhibit = "fullscreen"})
```

Shows: [`wm --stay-awake`](../ipc.md#wm-for-shale-itself), [`idle_inhibit`](../windows.md#rules),
[`monitor --awake`](../ipc.md#monitor-for-the-monitors)

## A key that works under the lock

The Play key pauses a video while the session is locked; all other keys wait for the unlock. Good for music while you are away.

[A video pauses with the Play key while the lock screen is shown, and continues afterwards](https://github.com/0mega24/shale/blob/media/n_lock-web.mp4)

```lua
bind("XF86AudioPlay", "playerctl play-pause", {while_locked = true})
-- at runtime: shalec wm --bind XF86AudioPlay --while-locked -- playerctl play-pause
```

Shows: [`wm --while-locked`](../ipc.md#wm-for-shale-itself), [`bind while_locked`](../configuration.md#the-calls)

## A mistake in the config

A config with a typo reloads: the rest applies, and the error names the line. `shale --check-config` finds the same before you reload.

[A config with a typo reloads. The rest of the config applies, and the error names the line](https://github.com/0mega24/shale/blob/media/n_error-web.mp4)

```sh
shale --check-config ~/.config/shale/init.lua
```

Shows: [`shale --check-config`](utilities.md#shale---check-config), [`config`](../configuration.md#the-calls)

## Key bindings that say what they do

Each binding can have a label, for a panel that shows what a key does. Good for remembering the keys you rarely use.

[A window lists the key bindings with their labels, then a video goes fullscreen and the Overview opens](https://github.com/0mega24/shale/blob/media/n_labels-web.mp4)

```lua
bind("super+b", "firefox", {label = "Browser"})
-- at runtime: shalec wm --bind super+b --label Browser -- firefox
```

Shows: [`wm --label`](../ipc.md#wm-for-shale-itself), [`bind label`](../configuration.md#the-calls)

## Bind keys at runtime

Bindings from `shalec wm` last until shale restarts, also across a reload. `--binds` lists all of them as JSON:

[shalec wm --bind](outputs/wm-binds.console "show")

Shows: [`wm --bind`](../ipc.md#wm-for-shale-itself), [`wm --unbind`](../ipc.md#wm-for-shale-itself), [`wm --binds`](../ipc.md#wm-for-shale-itself),
[`wm --repeat-delay`](../ipc.md#wm-for-shale-itself), [`wm --repeat-interval`](../ipc.md#wm-for-shale-itself),
[`bind`](../configuration.md#the-calls), [`programs.shale.binds`](../install.md#the-configuration-in-nix)

## Chains, tables and repeat

A chain is two keys in a row, `super+w;s`; a key table stays active until Escape, `super+w:h`. They and held keys use these settings, and a binding can have its own repeat:

```lua
config{["bindings.chain_timeout_ms"] = 1000, ["bindings.repeat_delay_ms"] = 300, ["bindings.repeat_interval_ms"] = 40}
bind("super+w;s", "shalec subspace -l columns")
bind("super+w:h", "shalec node -z west -40 0")
bind("super+Right", "shalec node -f east", {repeat_delay_ms = 200, repeat_interval_ms = 30})
bind("super+Return", "foot", {repeats = false})  -- held down, it opens one terminal
```

Shows: [`bindings.chain_timeout_ms`](../settings.md#scratchpad-bindings-session-and-idle),
[`bindings.repeat_delay_ms`](../settings.md#scratchpad-bindings-session-and-idle),
[`bindings.repeat_interval_ms`](../settings.md#scratchpad-bindings-session-and-idle), [`bind repeat_delay_ms`](../configuration.md#the-calls),
[`bind repeat_interval_ms`](../configuration.md#the-calls), [`bind repeats`](../configuration.md#the-calls)

## End the session

The default config runs this on Super+Shift+E pressed twice:

```sh
shalec wm --quit
```

Shows: [`wm --quit`](../ipc.md#wm-for-shale-itself)

## Session settings

These have no picture. `shalec config` reads a setting back:

```lua
config{["session.vt_switching"] = true, ["xwayland.enabled"] = true}
```

[shalec config](outputs/config.console "show")

Shows: [`session.vt_switching`](../settings.md#scratchpad-bindings-session-and-idle),
[`xwayland.enabled`](../settings.md#scratchpad-bindings-session-and-idle), [`config <KEY> [VALUE]`](../ipc.md#config-for-settings),
[`config -m <SEL> <KEY> [VALUE]`](../ipc.md#config-for-settings), [`programs.shale.settings`](../install.md#the-configuration-in-nix)

### Key bindings: a program, a chain of two keys, and a key that repeats while held

```lua tab="Lua"
bind("super+Return", "foot")
bind("super+w;s", "shalec subspace -l columns")
bind("super+Right", "shalec node -f east",
     {repeat_delay_ms = 300})
```

```nix tab="Nix"
programs.shale = {
  binds = {
    "super+Return" = "foot";
    "super+w;s" = "shalec subspace -l columns";
    "super+Right" = {
      command = "shalec node -f east";
      repeat_delay_ms = 300;
    };
  };
};
```

```sh tab="shalec"
shalec wm --bind super+Return -- foot
```

### Volume and media keys under the lock

```lua tab="Lua"
bind("XF86AudioMute",
     "wpctl set-mute @DEFAULT_SINK@ toggle",
     {while_locked = true})
```

```nix tab="Nix"
programs.shale = {
  binds."XF86AudioMute" = {
    command = "wpctl set-mute @DEFAULT_SINK@ toggle";
    while_locked = true;
  };
};
```

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
