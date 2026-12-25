-- SPDX-License-Identifier: BSD-2-Clause
-- Private windows: hidden in supported screenshots, recordings and screen sharing, but shown as usual on your monitor.
-- "black": viewers see that a window is there. "hide": they see what is behind it.

-- A password manager has its own app ID, so each of its windows is private from its first frame.
-- To find an app ID: `shalec watch --once | python3 -m json.tool | grep app_id` while the application is open.
for _, app in ipairs({
    "org.keepassxc.KeePassXC", "bitwarden", "com.onepassword.OnePassword", "proton-pass",
    "org.gnome.World.Secrets", "org.gnome.seahorse.Application",
}) do
    rule(app, {private = "black"})
end

-- Firefox and Zen mark a private window in its title. Two limits:
-- - Only in English. For another language, put the words that your title shows here.
-- - The title arrives after the window, so a recording can capture its first frames.
for _, app in ipairs({"firefox", "org.mozilla.firefox", "zen*"}) do -- the second one is the Flatpak
    rule(app .. ":*:*Private Browsing*", {private = "hide"})
end

-- What no rule can detect:
-- - An incognito window of Chromium or Chrome: its app ID and title are those of any other window.
-- - A password manager extension, and a password on a web page: they are part of the browser window.
-- - What you copied: the clipboard is not a window.
-- For these, make the whole browser private: rule("chromium", {private = "black"}). Or use this key for the focused window.
-- It overrides the rules until you press the key again or the window closes.
bind("super+i", function()
    local window = shale.get("window")[shale.get("focus").window]
    if window and window.overrides.private then
        shale.run("node", "--clear-override", "private")
    elseif window then
        shale.run("node", "--override", "private=black")
    end
end, {label = "Toggle private window"})
