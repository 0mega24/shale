-- SPDX-License-Identifier: BSD-2-Clause
-- Windows that no screenshot, recording or shared monitor shows. You see them as always.
-- "black": who watches sees that a window is there. "hide": they see what is behind it.

-- A password manager has an app id of its own, so each of its windows is private from the first picture on.
-- For yours: `shalec watch --once | python3 -m json.tool | grep app_id` while it is open.
for _, app in ipairs({
    "org.keepassxc.KeePassXC", "bitwarden", "com.onepassword.OnePassword", "proton-pass",
    "org.gnome.World.Secrets", "org.gnome.seahorse.Application",
}) do
    rule(app, {private = "black"})
end

-- Firefox and Zen write it into the title of a private window. Two things to know:
-- - Only in English. In another language put your words here, as they stand in the title.
-- - The title comes after the window, so a recording can have its first pictures.
for _, app in ipairs({"firefox", "org.mozilla.firefox", "zen*"}) do -- the second one is that of Flatpak
    rule(app .. ":*:*Private Browsing*", {private = "hide"})
end

-- What no rule can tell:
-- - An incognito window of Chromium or Chrome: its app id and its title are those of any other window.
-- - A password manager that is an extension, and a password on a page: they are a part of the window of the browser.
-- - What you copied: the clipboard is no window.
-- For these make the whole browser private: rule("chromium", {private = "black"}). Or take this key, for the one window that
-- has the focus. It wins over the rules until the same key takes it back or the window closes.
bind("super+i", function()
    local window = shale.get("window")[shale.get("focus").window]
    if window and window.overrides.private then
        shale.run("node", "--clear-override", "private")
    elseif window then
        shale.run("node", "--override", "private=black")
    end
end, {label = "Keep the window out of all pictures, or not"})
