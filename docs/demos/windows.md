# Windows

States, flags and rules for single windows. [Windows and layouts](../windows.md) has the details.

## Window states

A window floats, gets an exact box, and becomes maximized or fullscreen, and each time it returns to its tile. Good for a window that needs to be large for a moment.

[An editor floats, is placed at an exact box, becomes pseudo-tiled, maximized and fullscreen, and returns to its tile](https://github.com/0mega24/shale/blob/media/modes-web.mp4)

```sh
shalec node -t floating
shalec node --place 60%,10%,35%x40%
shalec node -l above
shalec node -t maximized
shalec node -t tiled
```

Shows: [`tiled`](../windows.md#window-states), [`floating`](../windows.md#window-states), [`pseudo-tiled`](../windows.md#window-states),
[`fullscreen`](../windows.md#window-states), [`maximized`](../windows.md#window-states),
[`floating.width_ratio`](../settings.md#tree-layout-navigation-and-pointer),
[`floating.height_ratio`](../settings.md#tree-layout-navigation-and-pointer), [`node --state`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --level`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`Super+F`](../keys.md#default-keys-initlua),
[`Super+M`](../keys.md#default-keys-initlua), [`Super+Space`](../keys.md#default-keys-initlua), [`Super+T`](../keys.md#default-keys-initlua)

## Snap to half of the monitor

Drag a floating window to an edge and it fills that half of the monitor; drag it away and it gets its size back. Good for two windows side by side without tiling them.

[A floating window dragged to each edge fills that half of the monitor, and gets its old size back when dragged away](https://github.com/0mega24/shale/blob/media/snap-web.mp4)

```lua
config("floating.snap", true)
```

Shows: [`floating.snap`](../settings.md#tree-layout-navigation-and-pointer)

## Flags and their borders

Each flag gives a window a border color of its own, and a protected window refuses `node -c` and Super+Q (`node -k` still ends it). Good to see at a glance which window stays on every workspace or waits for you.

[Windows get the marked, protected, urgent and sticky flags in turn, each with its own border color. A protected window refuses to close](https://github.com/0mega24/shale/blob/media/border_states-web.mp4)

```lua
config({sticky_border_color = "#9FD0E2", protected_border_color = "#34D399", urgent_border_color = "#FACC15"})
rule("org.keepassxc.KeePassXC", {protected = true})
bind("super+y", "shalec node -g sticky=toggle")
```

Shows: [`node --flag`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`node --close`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`floating_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`marked_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`protected_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`sticky_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`urgent_border_color`](../settings.md#tree-layout-navigation-and-pointer),
[`unfocused_border_color`](../settings.md#tree-layout-navigation-and-pointer), [`protected`](../windows.md#rules)

## The scratchpad

One key shows a notes window above all others and hides it again; the first press starts it. Good for notes, a calculator or a terminal that you need for a moment.

[One key shows a notes window above all others and hides it; a second scratchpad cycles in; a window moves in and out of the scratchpad](https://github.com/0mega24/shale/blob/media/scratch-web.mp4)

```lua
config({["scratchpad.command.notes"] = "foot -e nvim notes.md", ["scratchpad.width_ratio"] = 0.6})
bind("super+n", "shalec scratchpad toggle notes")
bind("super+shift+n", "shalec scratchpad move")
```

Shows: [`scratchpad toggle [NAME|last]`](../ipc.md#scratchpad-for-windows-shown-on-demand),
[`scratchpad cycle`](../ipc.md#scratchpad-for-windows-shown-on-demand), [`scratchpad move [NAME]`](../ipc.md#scratchpad-for-windows-shown-on-demand),
[`scratchpad.default`](../settings.md#scratchpad-bindings-session-and-idle),
[`scratchpad.height_ratio`](../settings.md#scratchpad-bindings-session-and-idle),
[`scratchpad.width_ratio`](../settings.md#scratchpad-bindings-session-and-idle),
[`scratchpad.command.<name>`](../settings.md#scratchpad-bindings-session-and-idle)

## Rules

A rule matches the app ID, instance and title, and sets where a window opens, its state and its look; `--override` changes one open window. Good for applications that should always open the same way.

[Rules typed in a terminal: the video opens floating at a set size and place and gets its own opacity, corners and border color, another program opens on workspace 3, and an override changes one open window](https://github.com/0mega24/shale/blob/media/rules-web.mp4)

```lua
rule("mpv", {state = "floating", size = "30%x30%", position = "-20,-20"})
rule("mpv", {opacity = 0.9, corner = 14, unfocused_border_color = "#F89F7D"})
rule("firefox", {workspace = "3", go_to_window = true})
```

Shows: [`rule --add`](../ipc.md#rule-for-window-rules), [`rule --list`](../ipc.md#rule-for-window-rules),
[`node --override`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --clear-override`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`workspace`](../windows.md#rules),
[`go_to_window`](../windows.md#rules), [`size`](../windows.md#rules), [`position`](../windows.md#rules), [`state`](../windows.md#rules),
[`opacity`](../windows.md#rules), [`corner`](../windows.md#rules), [`unfocused_border_color`](../windows.md#rules),
[`rule`](../configuration.md#the-calls)

## When an application asks for focus

An application on another workspace asks for focus: it gets it, turns urgent, or nothing happens, as its rule says. Good against windows that jump in front while you type.

[Three terminals on another workspace ask for focus: one gets it, one turns urgent, and for one nothing happens](https://github.com/0mega24/shale/blob/media/activation-web.mp4)

```lua
rule("foot", {activation = "urgent"})
rule("firefox", {activation = "focus"})
```

Shows: [`activation`](../windows.md#rules)

## Focus and the pointer

The focus follows the pointer, the pointer follows the focus, and focus by direction crosses to the next monitor. Good with two monitors when you switch between keys and mouse.

[On two monitors the focus follows the pointer, the pointer jumps to a focused window, and focus moves across the monitor edge](https://github.com/0mega24/shale/blob/media/focus-web.mp4)

```lua
config({focus_follows_pointer = true, pointer_follows_focus = true, ["navigation.cross_monitor"] = true})
```

Shows: [`focus_follows_pointer`](../settings.md#tree-layout-navigation-and-pointer),
[`pointer_follows_focus`](../settings.md#tree-layout-navigation-and-pointer),
[`pointer_follows_monitor`](../settings.md#tree-layout-navigation-and-pointer),
[`navigation.cross_monitor`](../settings.md#tree-layout-navigation-and-pointer), [`Super+H or Super+Left`](../keys.md#default-keys-initlua),
[`Super+J or Super+Down`](../keys.md#default-keys-initlua), [`Super+K or Super+Up`](../keys.md#default-keys-initlua),
[`Super+L or Super+Right`](../keys.md#default-keys-initlua), [`Super+Shift+H or Super+Shift+Left`](../keys.md#default-keys-initlua),
[`Super+Shift+J or Super+Shift+Down`](../keys.md#default-keys-initlua), [`Super+Shift+K or Super+Shift+Up`](../keys.md#default-keys-initlua),
[`Super+Shift+L or Super+Shift+Right`](../keys.md#default-keys-initlua)

## Without a clip

More rule options, and commands that a clip does not show:

```lua
config("move_step", 40)  -- node -v west moves a floating window by 40 px
rule("pavucontrol", {state = "floating", level = "above", monitor = "DP-1"})
rule("foot:notes", {sticky = true, border = false})
rule("thunderbird", {minimized = true, marked = true})
rule("make", {urgent = true})
-- Every border color is a rule option too: focused_, unfocused_, urgent_, marked_, protected_, sticky_, floating_,
-- recording_, private_, keyboard_grabbed_, maximized_, keeps_awake_, monitor_focused_ and unresponsive_border_color.
rule("org.keepassxc.KeePassXC", {protected_border_color = "#34D399", private_border_color = "#A78BFA"})
bind("super+ctrl+q", "shalec node -k")  -- the default: kill an application that does not close
```

```sh
shalec node -v west      # a floating window moves by move_step
shalec rule -r 1         # remove rule 1; rule -l shows the numbers
shalec scratchpad hide   # hide the scratchpad in front
```

Shows: [`move_step`](../settings.md#tree-layout-navigation-and-pointer), [`node --move`](../ipc.md#node-for-windows-and-the-cells-of-the-tree),
[`node --kill`](../ipc.md#node-for-windows-and-the-cells-of-the-tree), [`Super+Ctrl+Q`](../keys.md#default-keys-initlua),
[`rule --remove`](../ipc.md#rule-for-window-rules), [`scratchpad hide [NAME]`](../ipc.md#scratchpad-for-windows-shown-on-demand),
[`level`](../windows.md#rules), [`monitor`](../windows.md#rules), [`sticky`](../windows.md#rules), [`border`](../windows.md#rules),
[`minimized`](../windows.md#rules), [`marked`](../windows.md#rules), [`urgent`](../windows.md#rules), [`focused_border_color`](../windows.md#rules),
[`unfocused_border_color`](../windows.md#rules), [`urgent_border_color`](../windows.md#rules), [`marked_border_color`](../windows.md#rules),
[`protected_border_color`](../windows.md#rules), [`sticky_border_color`](../windows.md#rules), [`floating_border_color`](../windows.md#rules),
[`recording_border_color`](../windows.md#rules), [`private_border_color`](../windows.md#rules),
[`keyboard_grabbed_border_color`](../windows.md#rules), [`maximized_border_color`](../windows.md#rules),
[`keeps_awake_border_color`](../windows.md#rules), [`monitor_focused_border_color`](../windows.md#rules),
[`unresponsive_border_color`](../windows.md#rules)

## X11 popups and the rule list

Some X11 applications open popups that should not take the focus. A rule turns that off; `rule -l` lists the rules in their order.

[shalec rule](outputs/rules.console "show")

Shows: [`x11_popup_focus`](../windows.md#rules)

### Rules: where a window opens, how it looks, and what a capture shows

```lua tab="Lua"
rule("firefox", {workspace = "3"})
rule("mpv", {
    state = "floating",
    size = "640x50%", position = "-20,100%",
})
rule("org.keepassxc.KeePassXC", {private = "black"})
```

```nix tab="Nix"
programs.shale = {
  rules = [
    { pattern = "firefox"; workspace = "3"; }
    {
      pattern = "mpv";
      state = "floating";
      size = "640x50%";
      position = "-20,100%";
    }
    { pattern = "org.keepassxc.KeePassXC"; private = "black"; }
  ];
};
```

```sh tab="shalec"
shalec rule -a mpv state=floating size=640x50%
```

Shows: [`rule`](../configuration.md#the-calls)

### A notes scratchpad on one key

```lua tab="Lua"
config("scratchpad.command.notes", "foot -e nvim notes.md")
bind("super+n", "shalec scratchpad toggle notes")
```

```nix tab="Nix"
programs.shale = {
  scratchpads.notes = "foot -e nvim notes.md";
  binds."super+n" = "shalec scratchpad toggle notes";
};
```

```sh tab="shalec"
shalec scratchpad toggle notes
```

Shows: [`programs.shale.scratchpads`](../install.md#the-configuration-in-nix),
[`scratchpad.command.<name>`](../settings.md#scratchpad-bindings-session-and-idle)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
