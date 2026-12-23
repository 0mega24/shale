-- Written by Nix (programs.shale).
rule("firefox:*:*", {
  ["desktop"] = "2",
  ["follow"] = false
})
rule("mpv", {
  ["blur_xray"] = "auto",
  ["position"] = "-20,100%",
  ["size"] = "640x50%",
  ["state"] = "floating"
})
plugin("focus", {})
plugin("overruled", {})
plugin("smart_gaps", {
  ["gap"] = 12
})
config({
  ["animation.layer.lattice-*"] = "none",
  ["blur.enabled"] = true,
  ["focused_border_color"] = "#112233",
  ["keyboard.layout"] = "us",
  ["mirror.HDMI-A-1"] = "primary",
  ["scratchpad.profile_notes"] = "sh -c \"echo 'a\\\\b' ]]\"",
  ["window_gap"] = 8
})
input("type:touchpad", {
  ["scroll_method"] = "edge",
  ["tap_to_click"] = false
})
profile("fast", {
  ["open"] = {
    ["curve"] = "ease-out",
    ["duration_ms"] = 140,
    ["tracks"] = {
      "opacity"
    }
  }
})
monitor("DEL:U2720Q:ABC123", {
  ["desktop"] = {
    "1",
    "2"
  },
  ["name"] = "desk",
  ["pos"] = {
    0,
    -1440
  },
  ["scale"] = 1.5,
  ["vrr"] = "fullscreen"
})
role("primary", {
  ["identity"] = "DEL:U2720Q:ABC123"
})
group("work", {
  ["primary"] = "1"
})
config_for("desk", "window_gap", 12)
bind("super+Return", "ghostty")
bind("super+l", "latticectl lock", {
  ["repeats"] = false
})
bind("super+scroll_up", "shalec desktop -f prev")
bind("super+w", (function()
shale.run("node", "-f", "west")
end))
gesture("pinch:2:in", "shalec overview open")
gesture("swipe:3:left", (function()
shale.run("desktop", "-f", "next")
end))
on("window", (function(new, old)
if not old then shale.spawn('true') end
end))
command("gap", (function(args)
shale.run('config', 'window_gap', args[1])
end))
autostart({
  "latticectl start"
})
idle({
  {
    ["action"] = "dim",
    ["timeout_ms"] = 300000
  }
})
require('extra').setup()
