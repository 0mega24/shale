-- SPDX-License-Identifier: BSD-2-Clause
-- The Lua plugins that come with shale, and keys for two more layouts.
-- Copy the plugin folders too: cp -r /usr/local/share/shale/plugins ~/.config/shale/
-- docs/lua.md describes each plugin and all its options.

plugin("smart_gaps", {gap = 8}) -- no gap around a window that is alone
plugin("swallow") -- an application started from a terminal takes the terminal's place until it closes

-- Two more layouts, each with a key.
plugin("master_stack", {ratio = 0.55}) -- one large window, the others stacked beside it
plugin("centered_master", {ratio = 0.5}) -- one large window in the middle, the others at its sides
bind("super+g", "shalec subspace -l master_stack", {label = "Use the master-stack layout"})
bind("super+shift+g", "shalec subspace -l centered_master", {label = "Use the centered-master layout"})
bind("super+ctrl+g", "shalec subspace -l tree", {label = "Use the tree layout"})

-- After a login, the applications of the last session start again. List in `skip` what autostart() already starts.
plugin("restore", {enabled = false, skip = {"waybar"}})

-- A 25-minute quiet time, during which new windows wait. It needs a workspace `later`, and once you call workspace() you
-- must name all workspaces:
--   for i = 1, 9 do workspace(tostring(i), {"any"}) end
--   workspace("0", {"any"})
--   workspace("later", {"any"})
--   plugin("quiet", {minutes = 25})
--   bind("super+n", "shalec lua quiet", {label = "Toggle quiet time"})
