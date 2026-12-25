-- SPDX-License-Identifier: BSD-2-Clause
-- The plugins that come with shale, and keys for two more layouts.
-- Copy their folders too: cp -r /usr/local/share/shale/plugins ~/.config/shale/
-- docs/lua.md says what each one does and has all options.

plugin("smart_gaps", {gap = 8}) -- no gap around a window that is alone
plugin("swallow") -- a program that you start from a terminal takes its place until it closes

-- Two more layouts, each with a key.
plugin("master_stack", {ratio = 0.55}) -- one large window, the others beside it
plugin("centered_master", {ratio = 0.5}) -- the same with the large one in the middle
bind("super+g", "shalec subspace -l master_stack", {label = "One large window at the left"})
bind("super+shift+g", "shalec subspace -l centered_master", {label = "One large window in the middle"})
bind("super+ctrl+g", "shalec subspace -l tree", {label = "Tiles, without a large one"})

-- After a login the programs of the last session start again. What autostart() starts goes in `skip`.
plugin("restore", {enabled = false, skip = {"waybar"}})

-- 25 minutes in which new windows wait. It needs a workspace `later`, and with one workspace() line you name all of them:
--   for i = 1, 9 do workspace(tostring(i), {"any"}) end
--   workspace("0", {"any"})
--   workspace("later", {"any"})
--   plugin("quiet", {minutes = 25})
--   bind("super+n", "shalec lua quiet", {label = "Quiet time, and its end"})
