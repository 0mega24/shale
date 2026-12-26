-- Written by Nix (programs.shale).
dofile("/nix/store/q8a62jdfk5ry681axp51bpjy9bsy5n9x-shale-0.1.0-rc.3/share/shale/init.lua")
rule("mpv", {
  ["size"] = "640x50%",
  ["state"] = "floating"
})
plugin("smart_gaps", {})
config({
  ["animation.layer.waybar"] = "appear",
  ["blur.enabled"] = true,
  ["corner.radius"] = 10,
  ["focused_border_color"] = "#7DD3FC,#F0ABFC,45deg",
  ["inner_gap"] = 8,
  ["mirror.HDMI-A-1"] = "desk",
  ["outer_gap"] = 8,
  ["scratchpad.command.notes"] = "foot -e nvim notes.md"
})
input("type:touchpad", {
  ["natural_scroll"] = true,
  ["tap_to_click"] = true
})
animation("rise", {
  ["close"] = {
    ["duration_ms"] = 120
  },
  ["open"] = {
    ["curve"] = "cubic-bezier(0.2,1.3,0.4,1)",
    ["duration_ms"] = 260,
    ["offset_dy"] = 60
  }
})
monitor("DEL:U2720Q:ABC123", {
  ["mode"] = "2560x1440@144",
  ["name"] = "desk",
  ["scale"] = 1.25
})
workspace("web", {
  "desk"
})
workspace("code", {
  "desk"
}, (each("external", "desk")))
config_for("desk", "outer_gap", 16)
bind("super+Return", "foot")
bind("super+g", (function()
shale.run("config", "outer_gap", 0)
end))
bind("super+n", "shalec scratchpad toggle notes")
gesture("swipe:4:up", "shalec overview open")
on("session", (function(new, old)
if new.locked and not old.locked then shale.spawn("playerctl pause") end
end))
command("gap", (function(args)
shale.run("config", "outer_gap", args[1])
end))
layout("rows", (function(area, windows)
local boxes = {}
for i in ipairs(windows) do
  boxes[i] = {x = 0, y = (i - 1) * area.height / #windows, width = area.width, height = area.height / #windows}
end
return boxes
end))
autostart({
  "waybar"
})
idle({
  {
    ["action"] = "dim",
    ["timeout_ms"] = 300000
  },
  {
    ["action"] = "swaylock -f",
    ["timeout_ms"] = 600000
  }
})
require("keys")
