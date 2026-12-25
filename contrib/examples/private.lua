-- SPDX-License-Identifier: BSD-2-Clause
-- Windows that no screenshot, recording or shared monitor shows. You see them as always.
-- "black": who watches sees that a window is there. "hide": they see what is behind it.

-- A password manager has an app id of its own, so each of its windows is private from the first picture on.
-- For yours: `shalec watch --once | python3 -m json.tool | grep app_id` while it is open.
rule("org.keepassxc.KeePassXC", {private = "black"})
rule("org.gnome.World.Secrets", {private = "black"})

-- Firefox writes it into the title of a private window. Two things to know:
-- - Only in English. In another language put your words here, as they stand in the title.
-- - The title comes after the window, so a recording can have its first pictures.
rule("firefox:*:*Private Browsing", {private = "hide"})
rule("org.mozilla.firefox:*:*Private Browsing", {private = "hide"}) -- the one of Flatpak

-- What no rule can tell:
-- - An incognito window of Chromium or Chrome: its app id and its title are those of any other window.
-- - A password manager that is an extension, and a password on a page: they are a part of the window of the browser.
-- - What you copied: the clipboard is no window.
-- For these make the whole browser private: rule("chromium", {private = "black"}).
