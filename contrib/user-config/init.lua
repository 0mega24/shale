-- init.lua: entrypoint only. Each concern lives in its own module under
-- this directory (config.lua/rules.lua/keybinds.lua/autostart.lua/
-- idle.lua), mirroring the old sxhkdrc / bspwmrc / startup.sh split for
-- the same reason that split existed -- each piece is independently
-- reviewable, greppable, and (mostly) independently testable.
--
-- require() resolves against this file's own directory (config_lua.c's
-- add_require_path()), so these all load whether shale itself was started
-- from a TTY login shell, a display manager, or a systemd unit with an
-- unrelated cwd.

require("config").setup()
require("monitors").setup()
require("rules").setup()
require("keybinds").setup()
require("autostart").setup()
require("idle").setup()
