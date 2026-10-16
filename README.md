# shale

A BSP tiling Wayland compositor built on wlroots and SceneFX. Shale owns the
window tree, input, scene policy and IPC; `shalec` is its command-line client.
Lua configuration supplies native bindings, rules, monitor profiles, workspace
groups, autostart and idle policy.

The [master record](.wiki/MASTER.md) is the single source for scope, implementation
status, technical debt, fix order and release gates. Read it before adding features.
All project documentation lives in [`.wiki`](.wiki/README.md); previous plans and
audits are preserved as explicitly superseded history.

## Build and check

Required development dependencies are declared in `meson.build`: a C toolchain,
Meson 1.3+/Ninja, compatible wlroots 0.20 and SceneFX 0.5, Wayland/protocols/scanner,
LuaJIT, xkbcommon, Pixman, GLES2, Cairo/Pango, Fontconfig and FreeType. Meson wraps
provide wlroots, SceneFX and wayland-protocols fallbacks; the SceneFX wrap pins
the artifact-fix revision.
System dependency builds must follow the provenance notes in the master record.

`scripts/install-deps.sh` installs the dependencies with pacman (Arch) or apt
(Debian/Ubuntu). Pass `--dry-run` to print the install commands.

```sh
scripts/install-deps.sh
meson setup build
meson compile -C build
meson test -C build --suite shale:unit --print-errorlogs
meson test -C build --suite shale:contract --print-errorlogs
bash scripts/check-ipc-verb-coverage.sh
bash scripts/check-user-surface-coverage.sh
python3 scripts/check-wiki.py
```

Headless contracts require a working SceneFX GLES renderer environment, Python
and the test-client dependencies. See the [testing reference](.wiki/reference/testing.md)
for what is registered and what requires manual hardware validation. Current test
results and unresolved failures belong only in the master record.

## Configure and use

Startup looks for `$XDG_CONFIG_HOME/shale/init.lua` (otherwise
`~/.config/shale/init.lua`), then `/etc/xdg/shale/init.lua`, then embedded defaults.
The repository includes the current desktop configs in `contrib/user-config/`
and `contrib/quickshell/`. See [the setup notes](contrib/README.md) for copying
them to another device and adapting monitor, wallpaper and application settings.
The installed first-run/package path is still tracked as debt in the master record.

```sh
shalec query -T
shalec node -f west
shalec config border_width 2
```

See the [configuration reference](.wiki/reference/configuration-and-features.md),
[IPC specification](.wiki/reference/ipc.md) and [screen-capture setup](.wiki/reference/screen-capture.md).
`shale-hkd` was removed; hotkeys are implemented by the built-in Lua/native binding core.
`contrib/shalerc.example` is a legacy shell-scripting example.

## Design and license

Keep subsystem ownership understandable and preserve SceneFX-owned damage and
rendering mechanisms. See [architecture](.wiki/reference/architecture.md),
[design rationale](.wiki/reference/design-notes.md) and [style](.wiki/reference/STYLE_GUIDE.md).

BSD-2-Clause; see [LICENSE](LICENSE). picom is design inspiration; no MPL-2.0 source
is included in Shale.
