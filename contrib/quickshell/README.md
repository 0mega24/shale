# Quickshell for Shale

A desktop bar with an app launcher, quick settings, notifications, screenshots and a lock screen. Panels share a background with the bar and slide out from the screen edges.

## Running it

```sh
scripts/shellctl start
scripts/shellctl restart
```

Use `scripts/shellctl` for compositor shortcuts too. It starts the shell if needed. Restarting the shell leaves the separate lock process running.

Always restart with `shellctl`. Quickshell 0.3.2 can crash while shutting down, and its crash supervisor then starts the shell again under the `~/.config` symlink path, which `qs kill` and `-n` treat as a different config. `shellctl` stops every instance of this config by process ID.

`scripts/qs` uses the matching Quickshell runtime in `.runtime/quickshell-0.3.2` when available, otherwise `/usr/bin/qs`. The cached runtime avoids the Qt version mismatch with the system Quickshell build.

The shell needs Quickshell's Wayland, PAM, PipeWire, notification, tray, Bluetooth, UPower and PolicyKit modules. Helpers use Python 3 with `dbus-python`, NetworkManager, WirePlumber, `brightnessctl`, `loginctl`, `grim`, ImageMagick and `wl-clipboard`. Optional tools include `qalc`, `slurp`, `nmtui` and `blueman-manager`.

## Using it

- Click the clock for the dashboard: Overview (calendar, media), System (gauges and CPU/memory history), Storage (all mounts), Graphics (GPU and Shale stats) and Processes (top-style list, sortable by CPU or memory). The CPU/RAM bar item opens System.
- Click the status icons for quick settings. Arrows beside tiles open device settings.
- Click another bar item or hover it while a panel is open to switch panels. Escape or a click outside closes them.
- The launcher searches apps. Tab switches between Apps, Windows and Run. Start a search with `=` for calculations or `>` for shell actions.
- Scroll the workspace buttons to switch workspaces, or the status icons to change volume.
- Session buttons for logout, reboot and shutdown need a second press.

Keyboard: Super+A opens the dashboard, Super+N notifications, Super+. quick settings and Super+D the launcher. In the dashboard, Tab and Shift+Tab, the arrow keys or 1–5 switch tabs. Ctrl+Tab and Ctrl+Shift+Tab move between the bar panels. Backspace returns from Wi-Fi, Bluetooth, Sound and Appearance to quick settings. In the launcher, the up and down arrows wrap around. `scripts/qs ipc -p <config> call shell tab 0-4` opens a dashboard tab directly.

Common commands:

```sh
scripts/shellctl launcher
scripts/shellctl controls
scripts/shellctl appearance
scripts/shellctl dashboard
scripts/shellctl screenshot region
```

Other commands include `windows`, `run`, `dashboard`, `session`, `network`, `audio`, `bluetooth`, `notifications`, `caffeine`, `dnd` and `close`. `caffeine` toggles keep-awake; `dnd` toggles Do not disturb.

The screenshot picker captures a frozen screen. Drag a region or click a window. R, W and F select region, window and screen mode. Enter saves and copies, C copies, S saves, and Escape cancels. Saved images go to `~/Pictures/Screenshots`. `scripts/shellctl screenshot full` captures immediately.

## Settings and themes

Appearance changes are saved to `settings.json`. Defaults live in `Settings.qml`, including the wallpaper folder, `ghostty` terminal, 24-hour clock and 300-second lock timeout. Automatic locking and the screen frame are off by default. `suspendCommand` defaults to `loginctl suspend`.

The wallpaper themes use colors from the current wallpaper. Dusk, Dawn and Ocean use fixed colors. The lock screen reads the shell's saved palette. Shale's own colors are configured separately in `~/.config/shale/theme.lua`.

Panel opacity affects the bar and panel background; controls inside stay solid. Shale supplies background blur behind the visible panel area. Drop shadows (Appearance → Shadows) are drawn on a separate `quickshell-shadow` surface on the Overlay layer that Shale doesn't blur. It only draws outside the panel shapes, so it never covers panel content, and the shell surface's blur stays exactly the panel shape.

## CRT underscan

Configure Shale's `underscan.top`, `underscan.right`, `underscan.bottom`, and
`underscan.left` for the CRT identity in `monitors.lua` (40 logical pixels per
edge is a starting point). Tune live with
`shalec config -m crt underscan.left 48`. The compositor moves panels inside
these margins; the shell reads `content_rectangle` from monitor JSON to size
drawers and keep screenshot/recording coordinates aligned. No duplicate shell
margins are needed. Set all four Shale values to zero to disable.

## Overview integration

Shell components can call `Shale.overview("expose")`,
`Shale.overview("workspaces")`, `Shale.overview("activities")` or
`Shale.overview("switch")` to toggle Shale's native views. Optional filter and
layout arguments select, for example,
`Shale.overview("expose", "current-desktop", "grid")`.
`Shale.closeOverview()`, `Shale.focusWindow(id)` and `Shale.closeWindow(id)`
provide actions for custom controls. These helpers launch IPC commands on
interaction and do not poll for thumbnails. Workspace capture and custom
thumbnail limitations are recorded in
[the desktop integration audit](../../docs/performance-and-polish.md).

## Finding the code

| File or folder | What it controls |
| --- | --- |
| `shell.qml` | Startup, keyboard shortcuts sent through IPC, idle locking |
| `ShellState.qml` | Open panels, active screen, volume/brightness indicators |
| `Settings.qml` | Defaults and saving settings |
| `Colors.qml`, `Style.qml` | Colors, sizes, fonts and animation timing |
| `modules/` | Bar, launcher and panel pages |
| `modules/ShellWindow.qml` | Screen space, keyboard focus and click handling |
| `modules/Drawer.qml` | Panel position, size and opening animation |
| `modules/Background.qml` | Shared background behind the bar and panels |
| `components/` | Reusable buttons, sliders, text and icons |
| `services/` | Audio, network, notifications, media and system data |
| `lock/` | Separate lock screen and authentication |
| `scripts/` | Launchers and helpers for system commands |

Icons are Material Symbols Rounded SVGs in `assets/icons` (Apache-2.0). Add an SVG and run `python3 scripts/gen-icons.py` to update both icon maps. Use `Icon { name: "wifi" }`; existing Nerd Font characters also map to SVGs.

## Shale setup

Preview changes before applying them:

```sh
python3 scripts/integrate-shale.py
python3 scripts/integrate-shale.py --apply
```

The helper updates shortcuts, autostart, blur rules and lock-before-suspend. It saves originals under `integration/backups/`. Reload Shale with Super+Alt+R afterward. If swaybg is still running, stop it so the shell wallpaper is visible.

If shortcuts and autostart are already set up, `scripts/shellctl setup-shale` updates only the effect rules, reloads Shale and restarts the main shell. The rules enable blur behind visible shell pixels and disable Shale's scale animation for shell windows.

| Shortcut | Action |
| --- | --- |
| Super+D | Applications |
| Super+Shift+D / Super+Alt+L | Windows |
| Super+Alt+D | Run command |
| Super+Alt+X | Lock |
| Super+Comma | Session |
| Super+Ctrl+Alt+N | Network |
| Super+Alt+A | Audio |
| Super+Alt+B | Bluetooth |
| Super+Alt+V | Appearance |

`integration/shale-popup-parent.patch` contains a separate fix for a Shale popup crash. It must be applied and built in Shale's source tree. Tray menus and tooltips stay inside shell windows to avoid native popup grabs.

## Lock screen

```sh
scripts/shellctl lock-preview  # Preview in a window
scripts/shellctl lock-check    # Check loading without locking
scripts/shellctl lock          # Lock until authenticated
scripts/shellctl lock-status
scripts/shellctl suspend       # Lock, then suspend once the lock is secure
```

Type your password and press Enter or click the avatar ring. The ring reacts to typing, spins during authentication and flashes on failure. Password characters stay hidden.

The locker uses Wayland's session lock and PAM. Its local `lock/pam/quickshell` policy includes `/etc/pam.d/system-auth` by absolute path because relative includes resolve inside `lock/pam`. Test an unlock before enabling automatic locking. Killing the locker does not unlock the session.

Before locking, `grim` captures each monitor and ImageMagick blurs it. Only blurred images are saved, in a private temporary directory removed on exit. Capture has a two-second deadline; failures use the wallpaper. The background is a snapshot. A proposed live background is documented in [integration/live-lock-background.md](integration/live-lock-background.md).

Keep lock components inside `lock/`. Quickshell can replace imports outside that configuration root with missing `qs-blackhole` resources, so the locker reads shared settings as JSON.
