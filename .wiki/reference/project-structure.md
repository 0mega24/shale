# Project structure

Use [architecture](architecture.md) for the runtime design. Use
[MASTER.md](../MASTER.md) for scope, status, debt and work order.
[CODEOWNERS](../../.github/CODEOWNERS) assigns all paths to `@0mega24`.
The groups below describe functional responsibility. A file can serve more
than one subsystem; its group identifies its main responsibility.

## Top-level layout

| Path | Contents |
|---|---|
| `src/` | Compositor implementation, shared declarations and library build rules. |
| `shalec/` | Command-line IPC client and its Meson target. |
| `test/` | C fixtures, protocol clients, shell/Python drivers and Meson test registration. `contract/` holds shared-session fragments; `protocol/` holds client protocol XML. |
| `protocol/` | Repository copy of the layer-shell protocol XML. |
| `scripts/` | Build, launch, reference generation, documentation checks and evidence tools. |
| `contrib/` | Session and portal integration, example Lua configuration, desktop shell and capture helpers. |
| `subprojects/` | Tracked Meson wrap files for SceneFX, wlroots and wayland-protocols; downloaded source directories are ignored. |
| `docs/` | Performance audits, JSON measurement artifacts and the `video/` explainer sources and render tools. |
| `.wiki/` | Master record, reference pages, upstream research, evidence and archived records. Use its [index](../README.md) to navigate. |
| `.github/` | CI workflows and CODEOWNERS rules. |

`meson.build` defines dependencies, protocol generation, subdirectories,
reference generation and session installation. `flake.nix` and `flake.lock`
define and pin the Nix development environment. `README.md` is the entry point;
`CONTRIBUTING.md` gives commit rules; `LICENSE` gives the license terms.
`.clang-format`, `.clang-tidy` and `.editorconfig` hold tool settings.
`.gitignore` defines ignored build output and local files.

## Source files by subsystem

`src/meson.build` registers the shared `shale_lib` static library and the
`shale` executable. `main.c` supplies the executable entry point. The other
C files below compile into the library. Each row gives a purpose and owner
group; the owner account for every group is `@0mega24`.

| File | Purpose | Owner group |
|---|---|---|
| `src/history.c` | Process-global focus history. | Window model |
| `src/monitor.c` | Monitor/desktop graph and migration. | Window model |
| `src/scratchpad.c` | Scratchpad membership, launch queue and visibility. | Window model |
| `src/tree.c` | BSP model, geometry, borders, focus and scene translation. | Window model |
| `src/window_state.c` | Window minimized/maximized/fullscreen state requests. | Window model |
| `src/workspace_protocol.c` | Workspace protocol publication. | Window model |
| `src/animation.c` | Animation interpolation math. | Rendering/protocols |
| `src/drm_lease.c` | DRM lease protocol wiring. | Rendering/protocols |
| `src/fx.c` | Blur policy, scene geometry and blur telemetry. | Rendering/protocols |
| `src/idle.c` | Idle action timers and dim transitions. | Rendering/protocols |
| `src/layer.c` | Layer protocol lifetime, focus, layout and effects. | Rendering/protocols |
| `src/mirror.c` | Output mirror rendering and lifetime. | Rendering/protocols |
| `src/output.c` | Output lifetime, mode transactions, power, frame rendering and telemetry. | Rendering/protocols |
| `src/output_management.c` | Output-management protocol adapter. | Rendering/protocols |
| `src/pacing.c` | FIFO and commit-timing protocol queues. | Rendering/protocols |
| `src/protocols.c` | Protocol globals and assorted state refresh. | Rendering/protocols |
| `src/scene_effects.c` | Scene-buffer crop, corner and opacity adapter. | Rendering/protocols |
| `src/session_lock.c` | Session lock lifetime and secure output scenes. | Rendering/protocols |
| `src/surface.c` | Xdg lifetime, effects, snapshots, animation, capture and shell state. | Rendering/protocols |
| `src/syncobj.c` | Explicit-sync buffer lifetime tracking. | Rendering/protocols |
| `src/xwayland.c` | X11 toplevel adapter and Xwayland lifetime. | Rendering/protocols |
| `src/constraints.c` | Pointer constraint lifetime and activation. | Input |
| `src/dnd.c` | Drag icon and data-device drag state. | Input |
| `src/gestures.c` | Pointer gesture forwarding. | Input |
| `src/input.c` | Input registration and keyboard policy. | Input |
| `src/input_method.c` | IME grabs and popup placement. | Input |
| `src/keybind.c` | Native bindings, chord and repeat state. | Input |
| `src/move_chord.c` | Keyboard window move/resize mode. | Input |
| `src/seat.c` | Keyboard focus, pointer dispatch and interactive grabs. | Input |
| `src/tablet.c` | Tablet-v2 input tools and pads. | Input |
| `src/text_input.c` | Text-input focus and IME bridge. | Input |
| `src/toplevel_drag.c` | Native toplevel drag state. | Input |
| `src/touch.c` | Touch point routing and pointer fallback. | Input |
| `src/transient_seat.c` | Transient seat devices, focus and cursor state. | Input |
| `src/animation_profile.c` | Runtime animation profile store. | Config/Lua |
| `src/config.c` | Scoped config values and defaults. | Config/Lua |
| `src/config_lua.c` | Lua parsing, staging, validation and apply. | Config/Lua |
| `src/monitor_profile.c` | Pending monitor identity profiles. | Config/Lua |
| `src/rule.c` | Rule storage and match options. | Config/Lua |
| `src/workspace_group.c` | Role and workspace group state plus migration. | Config/Lua |
| `src/easymotion.c` | Node labels and modal action dispatch. | Modal UI |
| `src/overview.c` | Modal UI, capture, actions, layout placement and animations. | Modal UI |
| `src/overview_layout.c` | Pure overview placement algorithms. | Modal UI |
| `src/overview_layout.h` | Pure overview placement algorithms. | Modal UI |
| `src/child.c` | Child process spawn and reap helpers. | Runtime/shared |
| `src/log.c` | Log sinks and rotation. | Runtime/shared |
| `src/log.h` | Log sinks and rotation. | Runtime/shared |
| `src/main.c` | Process startup, signals and teardown. | Runtime/shared |
| `src/session_environment.c` | Session environment import. | Runtime/shared |
| `src/shale.h` | Global server, all subsystem structs and APIs. | Runtime/shared |
| `src/ipc/dispatch.c` | Command execution by subject. | IPC |
| `src/ipc/json_parse.c` | Private JSON parser declarations/implementation. | IPC |
| `src/ipc/json_parse.h` | Private JSON parser declarations/implementation. | IPC |
| `src/ipc/parse.c` | CLI token parsing by subject. | IPC |
| `src/ipc/query.c` | JSON queries and event serialization. | IPC |
| `src/ipc/selector.c` | Node/desktop/monitor selectors. | IPC |
| `src/ipc/server.c` | IPC socket transport. | IPC |
| `src/ipc/state.c` | State dump and restore. | IPC |
| `src/ipc/subscribe.c` | Subscriptions, event fanout and reports. | IPC |
| `src/ipc.h` | IPC wire commands, events and shared declarations. | IPC |

`shalec/main.c` implements the IPC client (Client shalec group).
`shalec/meson.build` builds and installs it.

## Tests and registration

`test/meson.build` builds fixtures and clients with `executable()` and
registers checks with `test(..., suite: ...)`. The top-level `meson.build`
also registers `reference_drift` in the unit suite. Most C unit fixtures link
`shale_lib`. Test registration depends on available libraries; inspect a
configured build with `meson test -C build --list`.

| Suite | Contents | Command |
|---|---|---|
| `unit` | Parser, selectors, tree, configuration, input, lifecycle and effects fixtures, plus reference drift. | `meson test -C build --suite shale:unit --print-errorlogs` |
| `contract` | IPC and Wayland clients, session packaging, CLI behavior and shell/Python session drivers. | `meson test -C build --suite shale:contract --print-errorlogs` |
| `render` | `blur_render` and `blur_render_large` pixel comparisons. | `meson test -C build --suite shale:render --print-errorlogs` |

Wayland client tests are registered in the `wayland-client` block; X11 tests
use XCB. Protocol XML generates client headers and C code in the build tree.
Meson supplies binary paths through test environment variables such as
`SHALE_BIN` and `SHALEC_BIN`. `test/contract_test.sh` sources fragments from
`test/contract/` in order. Other files in `test/` include manual TTY, memory
and performance tools; a file's presence does not register a test.
See [testing](testing.md) for renderer requirements and manual procedures.

## CI gates

`.github/workflows/ci.yml` runs on pushes, pull requests and manual dispatch.
Its build job configures Meson, checks C formatting, compiles, runs the unit
suite and runs the IPC verb, user surface and wiki checks. The separate
headless contract job runs only on manual dispatch. The workflow does not
select the render suite.

## Scripts and integration

| Script | Purpose |
|---|---|
| `scripts/check-ipc-verb-coverage.sh` | Compare documented IPC verbs with parser literals. |
| `scripts/check-user-surface-coverage.sh` | Check documentation for user-facing names. |
| `scripts/check-wiki.py` | Check wiki links and preservation of migrated records. |
| `scripts/gen-reference.py` | Generate `build/reference.html` and `contrib/reference-config.lua`; check reference drift. |
| `scripts/reference-page.html` | HTML template for reference generation. |
| `scripts/install-deps.sh` | Install development dependencies or print commands with `--dry-run`. |
| `scripts/clean_launch.sh` | Build and launch a compositor session. |
| `scripts/record-wayland-evidence.py` | Record Wayland verification evidence. |
| `scripts/sync-wayland-catalogue.py` | Update the protocol catalogue from evidence. |
| `scripts/sync-wiki-master.py` | Refresh the repository master snapshot from the authoritative record, or check alignment. |

`contrib/user-config/` holds Lua configuration modules.
`contrib/quickshell/` holds the QML desktop shell, services, assets and
integration scripts. `contrib/shale-session.in` and
`contrib/wayland-sessions/shale.desktop.in` are installed session templates.
The portal directories hold desktop portal selection and capture settings.
`contrib/shale-screenshot` and `contrib/shale-flameshot` are capture helpers;
`contrib/shalerc.example` is a legacy shell configuration example. See the
[contrib setup notes](../../contrib/README.md).

`docs/` holds audit material and measurement artifacts. `.wiki/reference/`
holds interface and design references; `.wiki/research/` holds upstream
studies; `.wiki/evidence/` holds verification records; `.wiki/archive/`
preserves superseded records. These folders do not define separate status
ledgers. The master record owns status.

## Generated and ignored folders

Meson writes binaries, static libraries, generated protocol code and headers,
reference HTML, test logs and introspection data into the selected build
folder. `.gitignore` excludes `build/`, `build-*/` and `builddir/`; use these
ignored names for build folders. `build*` here describes build output, not a
tracked source subsystem.

`subprojects/*/` contains downloaded dependency sources or package caches and
is ignored. The three tracked `.wrap` files specify dependencies; generated
or downloaded dependency trees are not Shale source files. The ignore rules
also reserve an exception for `subprojects/packagefiles/`.

Local runtime state and tool caches include `.runtime/`, `.cache/`,
`__pycache__/` and Quickshell runtime/backups. They are ignored and are not
part of the repository layout above.
