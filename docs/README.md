# Documentation

This index lists every page of shale's documentation: first for people who use shale, then for people who work on it. The
[glossary](STYLE_GUIDE.md#words) defines monitor, workspace, subspace and node.

## For users

- [Install](install.md): packages, the NixOS module, and installs from source
- [First steps](first-steps.md): your own config, a bar, a screen locker
- [Compared with others](compare.md): sway, Hyprland and niri, feature by feature
- [Keys](keys.md): every default key binding, and the examples that add more
- [Session setup](session-integration.md): login, portals, screen sharing, `shale-doctor`
- [Configuration](configuration.md): how `init.lua` loads, what a reload does, every call
  - [Settings](settings.md): every setting, with its default
  - [Monitors and workspaces](monitors.md): which workspace appears on which monitor, mirrors, zoom, tilt, HDR
  - [Windows](windows.md): rules, borders, tabs, private windows, and the columns and canvas layouts
  - [Lua](lua.md): functions, commands, layouts, hooks and Lua plugins
- [Start page](index.md) of the docs site: layouts, features, status
- [Demos](demos/index.md), a clip and a short config for each feature: [shale in use](demos/use.md), [layouts](demos/layouts.md),
  [windows](demos/windows.md), [monitors](demos/monitors.md), [the Overview](demos/overview.md),
  [workspaces and touchpad](demos/workspaces.md), [keyboards, touchpad and pen](demos/input.md),
  [keys and session](demos/session.md), [look](demos/look.md), [animation](demos/motion.md),
  [private windows and idle](demos/privacy.md), [Lua and scripts](demos/lua.md), [plugins](demos/plugins.md),
  [example configs](demos/examples.md), [programs](demos/utilities.md), [Lua, Nix and shalec](demos/three-ways.md)
- [IPC](ipc.md): `shalec`, selectors, queries, and the names of keys and gestures
- [Event stream](stream.md): the full state, then every change
- [Wayland protocols](wayland-protocols.md)
- [Known issues](known-issues.md): drivers, applications and their workarounds
- [Changelog](../CHANGELOG.md) and [removed features](removed.md)

## For contributors

- [Contributing](../CONTRIBUTING.md), [style guide](STYLE_GUIDE.md) and [code review](review.md)
- [Build and develop](building.md): the development setup, wlroots, and the docs site
- [Colors](colors.md): the palette of the clips and the icon
- [Architecture](architecture.md): how shale works, and why
- [Testing](testing.md) and [performance](performance.md)
- [Roadmap and decision record](roadmap.md)
- [Release checklist](release-checklist.md), with the severity levels for bugs

IDs such as `shale-t26a.14` in the roadmap refer to the maintainer's own issue tracker, not to GitHub issues.
