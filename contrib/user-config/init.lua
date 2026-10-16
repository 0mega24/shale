-- Shale loads this file at startup and on Super+Alt+r.
require("config").setup()     -- appearance, input and behavior
require("monitors").setup()   -- displays and workspace groups
require("rules").setup()      -- app rules and scratchpad profiles
require("keybinds").setup()   -- keyboard shortcuts
require("autostart").setup()  -- commands run once at startup
require("idle").setup()       -- inactivity timeouts
