-- SPDX-License-Identifier: BSD-2-Clause
-- Workspaces: the next one, the last one, and all windows of one minimized or closed at once.

-- In the order of the config. With several monitors a workspace shows on all that it has.
bind("super+Page_Down", "shalec workspace -f next", {label = "Next workspace"})
bind("super+Page_Up", "shalec workspace -f prev", {label = "Workspace before"})
bind("super+b", "shalec workspace -f last", {label = "Back to the last workspace"})

-- A minimized window is in the Overview too (Super+O), and a click there shows it.
bind("super+x", "shalec node -g minimized=on", {label = "Minimize the window"})
bind("super+shift+x", "shalec workspace --minimize", {label = "Minimize all windows of the workspace"})
bind("super+ctrl+x", "shalec node newest.local.minimized -f", {label = "Show a minimized window of the workspace again"})

-- Twice within a second, because it closes all of them. Protected windows and those on all workspaces stay.
bind("super+shift+q;super+shift+q", "shalec workspace --close", {label = "Close all windows of the workspace"})
