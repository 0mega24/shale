-- Written by Nix (programs.shale).
rule("firefox:*:*", {
  ["go_to_window"] = false,
  ["workspace"] = "2"
})
rule("mpv", {
  ["blur_xray"] = "auto",
  ["position"] = "-20,100%",
  ["private"] = "black",
  ["size"] = "640x50%",
  ["state"] = "floating"
})
plugin("overruled", {})
plugin("quiet", {})
plugin("restore", {
  ["programs"] = {
    ["Code"] = "code --new-window"
  },
  ["skip"] = {
    "firefox"
  }
})
plugin("smart_gaps", {
  ["gap"] = 12
})
config({
  ["animation.layer.quickshell-*"] = "none",
  ["blur.enabled"] = true,
  ["focused_border_color"] = "#112233,#445566cc,45deg",
  ["keyboard.layout"] = "us",
  ["layout.default"] = "first",
  ["mirror.HDMI-A-1"] = "primary",
  ["monitor.primary"] = {
    "desk",
    "laptop"
  },
  ["outer_gap"] = 8,
  ["scratchpad.command.notes"] = "sh -c \"echo 'a\\\\b' ]]\"",
  ["sticky_border_color"] = ""
})
input("1d50:615e:ZMK Project Corne:0A1B2C3D", {
  ["layout"] = "de"
})
input("Wacom HID 5256 Pen", {
  ["map_keep_shape"] = true,
  ["map_position"] = "0,0",
  ["map_size"] = "actual",
  ["monitor"] = "DP-1"
})
input("type:touchpad", {
  ["scroll_method"] = "edge",
  ["tap_to_click"] = false
})
animation("fast", {
  ["open"] = {
    ["curve"] = "ease-out",
    ["duration_ms"] = 140,
    ["tracks"] = {
      "opacity"
    }
  }
})
monitor("DEL:U2720Q:ABC123", {
  ["name"] = "desk",
  ["position"] = {
    0,
    -1440
  },
  ["scale"] = 1.5,
  ["vrr"] = "fullscreen"
})
workspace("2", {
  "desk"
}, {
  "DP-2",
  "desk"
})
workspace("1", (each("external", "desk")))
config_for("desk", "outer_gap", 12)
bind("XF86AudioPlay", "playerctl play-pause", {
  ["while_locked"] = true
})
bind("super+Return", "ghostty")
bind("super+l", "latticectl lock", {
  ["label"] = "Lock",
  ["repeats"] = false
})
bind("super+scroll_up", "shalec subspace -f prev")
bind("super+w", (function()
shale.run("node", "-f", "west")
end))
gesture("pinch:2:in", "shalec overview open")
gesture("swipe:3:left", (function()
shale.run("subspace", "-f", "next")
end), {
  ["label"] = "Next workspace"
})
on("window", (function(new, old)
if not old then shale.spawn('true') end
end))
command("gap", (function(args)
shale.run('config', 'outer_gap', args[1])
end))
layout("first", (function(area, windows)
return #windows == 1 and { area } or nil
end))
autostart({
  "latticectl start"
})
idle({
  {
    ["action"] = "dim",
    ["timeout_ms"] = 300000
  },
  {
    ["action"] = "off",
    ["power"] = "battery",
    ["timeout_ms"] = 600000
  }
})
require('extra').setup()
