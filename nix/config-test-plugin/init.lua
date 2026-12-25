-- SPDX-License-Identifier: BSD-2-Clause
-- For config-test.nix: a plugin that sets a rule and a bind which the config sets too.
return function()
    rule("mpv", { state = "tiled" })
    bind("super+Return", "foot")
end
