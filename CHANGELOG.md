# Changelog

All notable changes to shale are listed in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). Before 1.0, a minor version can change the IPC and config
contracts.

The groups come from the Conventional Commit types: `feat` goes under Added, `fix` under Fixed, `perf`, `refactor`, `build`,
`ci` and `test` under Changed, removals under Removed, and fixes to a security boundary under Security.

## [Unreleased]

### Changed

- The zoom magnifies the whole desktop instead of one monitor. All monitors zoom together around the pointer and show one
  image. `shalec monitor --zoom` zooms all monitors, also when a monitor is named. You can no longer zoom one monitor alone (#592).
- `make promote` starts the new build once, without a screen, before the next login uses it. If it does not start, the installed
  version stays.

### Fixed

- Shale no longer crashes when an X11 window hides during a workspace slide that a key or command started (#596).

### Removed

- The flake no longer has the package `docs` and the module `nixosModules.site`: the documentation site is built elsewhere, from the
  pages in `docs/`. A page of it is now at `docs.omega24.dev/shale/NAME/`, without `docs/` before the name; the old addresses lead there.

## [0.1.0-rc.3] - 2026-12-25

The third release candidate, and the first release since the repository became public on 25 December 2026. It is mostly bug
fixes for monitors, the canvas and scratchpads, and shale now has a [documentation site](https://docs.omega24.dev/shale/)
with demo videos. The [README](https://github.com/0mega24/shale/blob/v0.1.0-rc.3/README.md#install) explains how to install
it, and the list for 0.1.0-rc.1 below shows what shale can do.

### Added

- There is now a [documentation site](https://docs.omega24.dev/shale/) that covers every setting and command, with short
  demo clips.

### Changed

- Many log and error messages are reworded, and the documentation uses one name for each feature. No command, setting or event
  changed. A script that searches the log needs the new text, for example `program not found` for `found no program`.

### Fixed

- A monitor that was a mirror or disabled now returns to its previous position, or to the one it was given since. Previously it
  was placed beside the other monitors, and moved aside when another monitor was placed over it.
- A disabled monitor that wlr-randr or kanshi turns on without a position is placed beside the other monitors, and a monitor that
  returns never stays on top of another one.
- Tools such as wlr-randr and kanshi now see a mirror's previous position instead of 0,0.
- A refused `shalec node` command leaves a maximized window on its monitor, also in a workspace that spans two monitors.
- `shalec subspace -v 1 0` moves the view of a canvas by exactly one view. Previously it went too far by the gap, so the next
  window touched the edge of the monitor.
- A program that `scratchpad toggle` starts opens as a scratchpad without a rule, as the documentation said, when its window opens
  within 10 seconds. Previously it opened as a tile unless a rule with `state=scratchpad` matched it. A rule with another `state`
  still decides.
- `shalec node -z` also accepts `west`, `east`, `north` and `south`, like every other command with a direction.
- `activation = "off"` in a rule also stops the terminal bell from marking a window as urgent.
- `make` works again when the build folder was set up by another version of Meson. It now sets the folder up again instead
  of stopping with an error.

### Known bugs

- Something dragged out of an X11 application does not arrive in a Wayland window. Copy and paste works.
- A hung Xwayland freezes shale for 10 to 12 seconds. Then the X11 applications end, and the rest of the session continues.
- After a GPU reset, a window can be missing or outdated until its application draws again.
- On Intel graphics a frame can come one refresh late, several times an hour. On NVIDIA, the login screen once took 10 seconds to
  appear after a logout. Both were seen with an older version.
- Without a GPU, recording a window can crash shale when the window's width or height is not a multiple of 4. Shale can also
  crash, roughly once in several thousand starts, when it exits or a monitor is removed.

[Known issues](https://github.com/0mega24/shale/blob/v0.1.0-rc.3/docs/known-issues.md) has the details, the workarounds, and
the problems of individual applications.

### Untested on real hardware

The tests run on the software renderer, and selected features were also tested on one RTX 5060 with the NVIDIA driver. Since
25 December 2026 the maintainer uses shale on a laptop with Intel Iris Xe graphics and on a desktop with an NVIDIA GPU. When
this release was made, nobody had yet tested:

- Any run on AMD graphics.
- A fresh install with a login manager on Arch. The build is tested there and on Debian testing, in containers.
- A physical touchpad, pen or touchscreen, or an HDR monitor. The tests simulate them.
- Suspend, switching to a text console (TTY), and unplugging and reconnecting physical monitors.
- Screen sharing with OBS, a browser and a video call.
- A full day of work, and a session with three monitors on NVIDIA.

Please open an issue with your results, even if everything works.

## [0.1.0-rc.2] - 2026-12-25

The second release candidate. It fixes scrolling columns and canvases that span several monitors, and makes the first start
easier. The [README](https://github.com/0mega24/shale/blob/v0.1.0-rc.2/README.md#install) explains how to install it. For what
shale can do, see the list for 0.1.0-rc.1 below.

### Added

- **A first-run terminal:** without a config, shale opens a terminal at startup that lists the default key bindings and explains
  how to create your own config. `shale-keys` prints the same list. When no terminal is installed, `shale-session` says so and
  names the terminals that shale looks for.
- The log reports `found no program` for a key binding or an `autostart()` entry whose program is not installed.
- `programs.shale.extendFirstConfig` for NixOS and home-manager keeps the default config, with its key bindings, underneath your
  own options.

### Fixed

- `shalec` reports when shale is not running, and ends each answer with a newline.
- When shale cannot render, it reports why and exits with status 1. Previously, without a GPU, shale running as a window inside
  another session kept running without showing anything.
- `shale-doctor` names a program to install when notifications are missing.
- A window that leaves fullscreen and shrinks back no longer shows two images on the way when its application is slow to draw.
- A floating window whose center is outside all monitors keeps its position after a monitor is reconnected, and after
  fullscreen.
- A maximized window fills its monitor even when two subspaces of one workspace are side by side there. Previously it filled
  only one half.
- On columns or a canvas that span several monitors, focusing a window brings it into view, also when the first monitor in its
  `workspace()` line has never been connected and the next one is disconnected. Previously the window received the keyboard
  focus but stayed out of view. A window that you move there, and a changed gap, now also take effect at once.
- A canvas that spans two monitors, whose `workspace()` line begins with a monitor that has never been connected, stays one
  canvas while both monitors are disconnected and a third monitor of a different height is connected. Previously a command run
  during that time split it, and the windows of one half were on no monitor.
- On columns or a canvas that span several monitors, a floating window is on a monitor that shows it while its own monitor is
  disconnected. Previously, when the `workspace()` line named only that monitor, the window was on no monitor and focusing it
  did not bring it into view.
- While you drag a floating window behind the fullscreen window of another monitor, the fullscreen window has the keyboard focus,
  and your window gets it back when you drag it away. Previously the fullscreen window got the focus only at the drop, even when
  you dropped elsewhere.
- When you restore a monitor's previous scale, with a command or a display tool, the two parts of a canvas that had split apart
  join again at once. Previously they waited for the next command, which then moved windows, some of them to the other monitor.
- A refused `shalec node` command no longer ends the window's maximized state.
- `shalec` refuses a command without a flag (`node focused`) and one with a surplus argument (`rule -r all extra`). Previously
  both did nothing or only part of the work, and exited with 0.
- `node -r` and `node -v` report a node that does not exist, and a keyboard setting that produces no keymap is reported with its
  key and value.

### Known bugs

- Something dragged out of an X11 application does not arrive in a Wayland window. Copy and paste works.
- A hung Xwayland freezes shale for 10 to 12 seconds. Then the X11 applications end, and the rest of the session continues.
- After a GPU reset, a window can be missing or outdated until its application draws again.
- On Intel graphics a frame can come one refresh late, several times an hour. On NVIDIA, the login screen once took 10 seconds to
  appear after a logout. Both were seen with an older version.
- Without a GPU, recording a window can crash shale when the window's width or height is not a multiple of 4. Shale can also
  crash, roughly once in several thousand starts, when it exits or a monitor is removed.

[Known issues](https://github.com/0mega24/shale/blob/v0.1.0-rc.2/docs/known-issues.md) has the details, the workarounds, and
the problems of individual applications.

### Untested on real hardware

The tests run on the software renderer, and selected features were also tested on one RTX 5060 with the NVIDIA driver. When this
release was made, nobody had yet tested:

- Any run on Intel or AMD graphics.
- A fresh install with a login manager on Arch. The build is tested there and on Debian testing, in containers.
- A physical touchpad, pen or touchscreen, or an HDR monitor. The tests simulate them.
- Suspend, switching to a text console (TTY), and unplugging and reconnecting physical monitors.
- Screen sharing with OBS, a browser and a video call.
- A full day of work, and a session with three monitors on NVIDIA.

Please open an issue with your results, even if everything works.

## [0.1.0-rc.1] - 2026-12-25

The first release of shale, a release candidate for 0.1.0. Shale is a tiling Wayland compositor built on wlroots 0.20, with its
own renderer for its effects. You configure it in Lua and control it with `shalec`. To install it, follow the
[README](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/README.md#install), then
[First steps](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/docs/first-steps.md).

### Added

- **The tree layout:** tiles in a split tree that you shape with keys or the mouse, including splits with more than two windows,
  and tabs in one cell. Other layouts: scrolling columns that extend past the monitor's edge, a canvas that you pan in any
  direction, and layouts that you write in Lua.
- **The canvas** can also keep a window exactly where you drop it, with space around it (`canvas.free_placement`).
- **Floating windows** that snap to edges, scratchpads, fullscreen, maximize, and protected windows that no command closes by
  mistake.
- **Multiple monitors:** each monitor keeps its settings on any connector, a workspace can span several monitors, and windows
  return to a monitor when it is reconnected. Also scale, rotation, mirroring, zoom, VRR and HDR.
- **The Overview** of all windows, with live previews, to search, switch, and drag a window to another workspace.
- **Effects:** blur, shadows, rounded corners, dimming, borders with a gradient or a color per window state, and animations. Each
  can be turned off. A video, or a fullscreen window that shrinks, stays one image during the animation.
- **`init.lua`:** key bindings with chains and labels, rules, hooks, Lua plugins, settings for one device, monitor or workspace,
  and idle behavior. A mistake usually costs only the item it is in (see [configuration](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/docs/configuration.md) for the
  exceptions; a syntax error on reload, for example, keeps the running config), and a reload changes only what changed. The
  default config is built in, and a short example covers each optional feature. NixOS and home-manager can write all of it.
- **`shalec` and the event stream:** one socket with the full state, every change and all commands, for a bar or a script. It
  also reports each monitor's mode and the area that the bars leave free.
- **Commands for one window or a whole workspace:** `node --override` changes a rule option for one window, and `node --place`
  gives a floating window an exact box, both also for a scratchpad. `workspace --close` and `--minimize` act on all windows
  except protected and sticky ones, and `workspace -f next` goes to the next workspace.
- **Session support:** Xwayland, session lock, screen sharing of a monitor or a window, private windows that supported captures
  hide, touchscreens, drawing tablets, input methods, `shale-session` for the login manager, and `shale-doctor`, which reports
  what the session is missing.

### Known bugs

- When a workspace spans several monitors as one canvas and you change the scale of one of them, a window can be on the wrong
  monitor until the next change, and then it jumps.
- When both monitors of such a canvas are unplugged and a third monitor of a different height is connected, windows can stay out
  of view until the next command.
- A floating window of such a canvas is out of view while its own monitor is disconnected and the other one is connected.
- Something dragged out of an X11 application does not arrive in a Wayland window. Copy and paste works.
- A hung Xwayland freezes shale for 10 to 12 seconds. Then the X11 applications end, and the rest of the session continues.
- After a GPU reset, a window can be missing or outdated until its application draws again.
- On Intel graphics a frame can come one refresh late, several times an hour. On NVIDIA, the login screen once took 10 seconds to
  appear after a logout. Both were seen with an older version.
- Without a GPU, recording a window can crash shale when the window's width or height is not a multiple of 4. Shale can also
  crash, roughly once in several thousand starts, when it exits or a monitor is removed.

[Known issues](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/docs/known-issues.md) has the details, the workarounds, and
the problems of individual applications.

### Untested on real hardware

The tests run on the software renderer, and selected features were also tested on one RTX 5060 with the NVIDIA driver. When this
release was made, nobody had yet tested:

- Any run on Intel or AMD graphics.
- A fresh install with a login manager on Arch. The build is tested there and on Debian testing, in containers.
- A physical touchpad, pen or touchscreen, or an HDR monitor. The tests simulate them.
- Suspend, switching to a text console (TTY), and unplugging and reconnecting physical monitors.
- Screen sharing with OBS, a browser and a video call.
- A full day of work, and a session with three monitors on NVIDIA.

Please open an issue with your results, even if everything works.
