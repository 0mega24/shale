# Lua and scripts

The same Lua calls work in your config and in a Lua plugin. [Lua](../lua.md) has the details.

## React to a window

A hook makes the video fullscreen when it opens, and another pauses it when the session locks. Each hook gets the state before and after the change.

[A hook makes the video fullscreen when it opens, and another pauses it when the session locks](https://github.com/0mega24/shale/blob/media/hook-web.mp4)

```lua
on("window", function(new, old)
    if new and not old and new.app_id == "mpv" then
        shale.run("node", new.id, "-t", "fullscreen")
    end
end)
on("session", function(new, old)
    if new.locked and not (old and old.locked) then
        shale.spawn("playerctl pause")
    end
end)
```

Shows: [`on`](../configuration.md#the-calls), [`window`](../lua.md#hooks), [`session`](../lua.md#hooks), [`shale.run`](../configuration.md#the-calls),
[`shale.spawn`](../configuration.md#the-calls)

## Your own commands

A command written in Lua runs from a terminal or a key, and prints its answer. Good for a small tool that knows the session.

[A command written in Lua sets the gap from a terminal and prints its answer](https://github.com/0mega24/shale/blob/media/command_lua-web.mp4)

```lua
command("gap", function(args)
    shale.run("config", "outer_gap", args[1])
    shale.run("config", "inner_gap", args[1])
    return "the gap is " .. args[1]
end)
bind("super+g", "shalec lua gap 0")
```

Shows: [`command`](../configuration.md#the-calls), [`lua NAME [ARGS...]`](../ipc.md#lua-for-functions-of-the-config)

## Change the config while it runs

Edit the config, save it and reload: each change applies to the running session, and the windows stay. Only what changed is applied.

[A config file is edited, saved and reloaded: the gap, the corners and the border color change, and the windows stay](https://github.com/0mega24/shale/blob/media/reload-web.mp4)

Shows: [`Super+Shift+R`](../keys.md#default-keys-initlua)

## The event stream

The event stream sends the full state once, then one message for each change; here `jq` keeps the windows of each change. Good for a bar or a script that reacts to the session.

[A terminal prints one line for each change of a window while a video opens, floats, moves and closes](https://github.com/0mega24/shale/blob/media/stream-web.mp4)

```sh
shalec watch | jq -c --unbuffered 'select(.type == "patch") | .windows // empty | .[] | {title, state, box}'
```

Shows: [`watch`](../stream.md#messages), [`patch`](../stream.md#messages)

## Read the state from Lua

Four commands that use `shale.get`, `shale.monitors`, `shale.query` and `shale.after`, and what they answer:

```lua
command("names", function()
    local names = {}
    for _, w in pairs(shale.get("window")) do names[#names + 1] = w.app_id end
    table.sort(names)
    return table.concat(names, ", ")
end)
command("monitors", function() return table.concat(shale.monitors(), "\n") end)
command("tiles", function() return #shale.query("-T").root.children .. " tiles at the top of the tree" end)
command("later", function()
    shale.after(100, function() shale.run("config", "outer_gap", 12) end)
    return "outer_gap becomes 12 in 100 ms"
end)
```

[shalec lua](outputs/lua.console "show")

Shows: [`shale.get`](../configuration.md#the-calls), [`shale.query`](../configuration.md#the-calls),
[`shale.monitors`](../configuration.md#the-calls), [`shale.after`](../configuration.md#the-calls), [`focus`](../lua.md#hooks),
[`stack`](../lua.md#hooks)

## The event stream, message by message

One connection to the socket: `hello`, then `watch`, the full state, a `do` command, its `patch` and its `done`:

[The socket](outputs/stream.txt "show")

Shows: [`hello`](../stream.md#messages), [`watch`](../stream.md#messages), [`full`](../stream.md#messages), [`patch`](../stream.md#messages),
[`do`](../stream.md#messages), [`done`](../stream.md#messages), [`watch --once`](../stream.md#messages)

### A layout of your own

```lua tab="Lua"
layout("rows", function(area, windows)
    local boxes = {}
    local h = area.height / #windows
    for i in ipairs(windows) do
        boxes[i] = {x = 0, y = (i - 1) * h,
                    width = area.width, height = h}
    end
    return boxes
end)
```

```nix tab="Nix"
programs.shale = {
  layouts.rows = ''
    local boxes = {}
    local h = area.height / #windows
    for i in ipairs(windows) do
      boxes[i] = {x = 0, y = (i - 1) * h,
                  width = area.width, height = h}
    end
    return boxes
  '';
};
```

```sh tab="shalec"
shalec subspace -l rows
```

Shows: [`programs.shale.layouts`](../install.md#the-configuration-in-nix)

### A key that runs a Lua function

```lua tab="Lua"
bind("super+g", function()
    local gap = tonumber(shale.run("config", "outer_gap"))
    shale.run("config", "outer_gap", gap == 0 and 8 or 0)
end)
```

```nix tab="Nix"
programs.shale = {
  binds."super+g".lua = ''
    local gap = tonumber(shale.run("config", "outer_gap"))
    shale.run("config", "outer_gap", gap == 0 and 8 or 0)
  '';
};
```

## When shale exits

`on("exit")` runs once, when shale ends, for what a session started and should stop with it:

```lua
on("exit", function()
    shale.spawn("pkill -x waybar")
end)
```

Shows: [`exit`](../lua.md#hooks)

## Your own Lua files

A file next to `init.lua` can hold part of the config, and `extraLua` adds lines at the end in Nix:

```nix
programs.shale.luaModules.keys = ''bind("super+b", "firefox")'';
programs.shale.extraLua = ''require("keys")'';
```

Shows: [`programs.shale.luaModules`](../install.md#the-configuration-in-nix), [`programs.shale.extraLua`](../install.md#the-configuration-in-nix)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
