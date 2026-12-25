-- SPDX-License-Identifier: BSD-2-Clause
-- Workspaces: next, previous and last used, and keys that minimize or close all windows of a workspace.

-- In the order of the config. With several monitors, a workspace appears on all its monitors.
bind("super+Page_Down", "shalec workspace -f next", {label = "Next workspace"})
bind("super+Page_Up", "shalec workspace -f prev", {label = "Previous workspace"})
bind("super+b", "shalec workspace -f last", {label = "Back to the last used workspace"})

-- The Overview (Super+O) also shows minimized windows, and a click there restores one.
bind("super+x", "shalec node -g minimized=on", {label = "Minimize the window"})
bind("super+shift+x", "shalec workspace --minimize", {label = "Minimize all windows of the workspace"})
bind("super+ctrl+x", "shalec node newest.local.minimized -f", {label = "Restore the newest minimized window"})

-- Twice within a second, because it closes all windows. Protected and sticky windows stay open.
bind("super+shift+q;super+shift+q", "shalec workspace --close", {label = "Close all windows of the workspace"})
