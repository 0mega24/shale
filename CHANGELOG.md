# Changelog

All notable changes to shale are in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html); before 1.0,
a minor version can change the IPC and config contracts.

Groups come from the Conventional Commit types: `feat` is Added, `fix` is Fixed,
`perf`, `refactor`, `build`, `ci` and `test` are Changed, removals are Removed,
and fixes to a security boundary are Security.

## [Unreleased]

### Fixed

- A monitor that was a mirror or disabled goes back to the place that it had, or that it got since. Before, it went beside the others,
  and moved aside when another monitor was placed over it.
- Programs such as wlr-randr and kanshi see where a mirror was, in place of 0,0.
- A refused `shalec node` command leaves a maximized window on its monitor, also in a workspace over two monitors.

## [0.1.0-rc.2] - 2026-12-25

The second version to try. It repairs rows and canvases over several monitors, and helps with the first start. How to install it is in the
[README](https://github.com/0mega24/shale/blob/v0.1.0-rc.2/README.md#install). What shale can do is in the list of 0.1.0-rc.1 below.

### Added

- **The first terminal** opens by itself in a session without a config, with the keys to begin with and the way to a config of your own.
  `shale-keys` prints them. When no terminal is installed, `shale-session` says so and names those that shale looks for.
- The log has `found no program` for a key or an `autostart()` whose program is not installed.
- `programs.shale.extendFirstConfig` for NixOS and home-manager: the first config with its keys, below your own options.

### Fixed

- `shalec` says that shale does not run, and ends each answer with a newline.
- A shale that cannot draw says why and ends with 1. Before, a shale in a window of another session ran on without a picture when there is no GPU.
- `shale-doctor` names a program for the notifications that are missing.
- A window that leaves fullscreen and gets smaller again on the way no longer shows two pictures when its program is late.
- A floating window whose middle is outside of all monitors keeps its place after a replug, and after fullscreen.
- A maximized window fills its monitor also when two parts of a workspace are side by side there. It took one half.
- In a row or a canvas over several monitors the focus brings a window in view also when the first monitor of its workspace line was never
  here and the next one is away. Before, it had the keyboard and stayed out of sight. A window that you move there and a changed gap are
  in place at once too.
- A canvas over two monitors whose workspace line begins with a monitor that was never here stays one also while both are away and a third
  one of another height is connected. Before, a command in that time parted it, and the windows of one half were on no monitor.
- A floating window of a row or a canvas over several monitors is on a monitor that shows it while its own is away. Before, with a workspace
  line that names only that monitor, it was on none and the focus did not bring it.
- While you drag a floating window below the fullscreen window of another monitor, that one has the keyboard, and your window
  has it again when you drag it away from there. Before, the fullscreen one got it only at the drop, also when you dropped elsewhere.
- When you give a monitor its old scale back, with a command or a display tool, two canvases that had parted become one at once. Before,
  they waited for the next command, which then moved windows, also to the other monitor.
- A `shalec node` command that is refused no longer ends the maximized state of the window.
- `shalec` refuses a command without a flag (`node focused`) and one with a word too many (`rule -r all extra`). Before, both did nothing or a part and ended with 0.
- `node -r` and `node -v` name a node that is not there, and a keyboard setting that makes no keymap is said with its key and value.

### Known bugs

- What you drag out of an X11 program does not arrive in a Wayland window. Copy and paste works.
- An Xwayland that hangs stops shale for 10 to 12 seconds. Then the X11 programs end, and the rest goes on.
- After a reset of the GPU a window can be missing or old until its program draws again.
- On Intel a frame can come one refresh late, some times an hour. On NVIDIA the login form once took 10 seconds to come after a logout.
  Both were seen with an older version.
- Without a GPU, recording a window can end shale when its width or height is no multiple of 4, and shale can crash, about once in some
  thousand starts, when it ends or a monitor goes.

[Known issues](https://github.com/0mega24/shale/blob/v0.1.0-rc.2/docs/known-issues.md) has the details, what helps, and the faults of single programs.

### Not run on real hardware

The tests run on the software renderer, and single features ran on one RTX 5060 with the driver of NVIDIA. Nobody has done this yet:

- Any run on Intel or AMD graphics.
- A fresh install with a login manager on Arch. The build is tested there and on Debian testing, in containers.
- A real touchpad, pen or touch panel, and a monitor that shows HDR. The tests pretend them.
- Suspend, a change of the console, and a replug with real monitors.
- Screen sharing with OBS, a browser and a video call.
- A full day of work, and a session with three monitors on NVIDIA.

An issue that says how it went helps, also when all is well.

## [0.1.0-rc.1] - 2026-12-25

The first release of shale, to try before 0.1.0. Shale is a tiling Wayland compositor on wlroots 0.20, with its own renderer for the
effects. You configure it in Lua and control it with `shalec`. To install it, follow the
[README](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/README.md#install), then the [first steps](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/docs/first-steps.md).

### Added

- **Tiles** in a tree that you shape by key or by mouse, also with more than two in a row, and tabs in one cell. Other layouts: columns
  that are wider than the monitor, a canvas without an end, and those that you write in Lua.
- **The canvas** can also keep a window exactly where you drop it, with room around it (`canvas.free_placement`).
- **Floating windows** that snap to the edges, scratchpads, fullscreen, maximize, and windows that no command closes by mistake.
- **Several monitors:** each keeps its settings on any connector, a workspace can be on several, and windows come home after a replug.
  Also scale, rotation, mirrors, zoom, VRR and HDR.
- **An Overview** of all windows, live, to search, to switch, and to drag a window to another workspace.
- **Looks:** blur, shadows, round corners, dimming, borders with a gradient or a color for a state, and animations. Each can be off.
  A film or a fullscreen window that gets smaller stays one picture on the way.
- **`init.lua`:** keys with chains and labels, rules, hooks, plugins, settings for one device, monitor or workspace, and what happens when
  you are away. A mistake costs only its own line, and a reload changes only what changed. The first config is built in, and there is a short
  example for each optional feature. NixOS and home-manager can write all of it.
- **`shalec` and one socket** with the full state, each change and all commands, for a bar or a script. It says also which mode a monitor
  has, and which part of it the bars leave free.
- **Commands for one window or a whole workspace:** `node --override` changes a rule option for one window, and `node --place` gives a floating
  one its exact box, both also in a scratchpad. `workspace --close` and `--minimize` take all windows but the protected and the sticky ones,
  and `workspace -f next` goes to the next workspace.
- **The rest of a session:** Xwayland, session lock, screen sharing of a monitor or a window, windows that no recording shows, touch, tablets,
  input methods, `shale-session` for the login, and `shale-doctor`, which names what the session misses.

### Known bugs

- When a workspace is on several monitors as one canvas and you change the scale of one of them, a window can be on the wrong monitor
  until the next change, and then it jumps.
- When both monitors of such a canvas are unplugged and a third one of another height is connected, windows can stay out of sight until
  the next command.
- A floating window of such a canvas is out of sight while its own monitor is away and the other one is here.
- What you drag out of an X11 program does not arrive in a Wayland window. Copy and paste works.
- An Xwayland that hangs stops shale for 10 to 12 seconds. Then the X11 programs end, and the rest goes on.
- After a reset of the GPU a window can be missing or old until its program draws again.
- On Intel a frame can come one refresh late, some times an hour. On NVIDIA the login form once took 10 seconds to come after a logout.
  Both were seen with an older version.
- Without a GPU, recording a window can end shale when its width or height is no multiple of 4, and shale can crash, about once in some
  thousand starts, when it ends or a monitor goes.

[Known issues](https://github.com/0mega24/shale/blob/v0.1.0-rc.1/docs/known-issues.md) has the details, what helps, and the faults of single programs.

### Not run on real hardware

The tests run on the software renderer, and single features ran on one RTX 5060 with the driver of NVIDIA. Nobody has done this yet:

- Any run on Intel or AMD graphics.
- A fresh install with a login manager on Arch. The build is tested there and on Debian testing, in containers.
- A real touchpad, pen or touch panel, and a monitor that shows HDR. The tests pretend them.
- Suspend, a change of the console, and a replug with real monitors.
- Screen sharing with OBS, a browser and a video call.
- A full day of work, and a session with three monitors on NVIDIA.

An issue that says how it went helps, also when all is well.
