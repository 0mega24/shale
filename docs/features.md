# Features

This page gives one short definition for each user-visible feature and its status.
Plans and order are in [the roadmap](roadmap.md). Names and values are in the
[configuration reference](configuration-and-features.md) and the [IPC specification](ipc.md).

Status values:

- **done**: implemented and covered by automated tests. Hardware checks can still be open in bd.
- **partial**: implemented, but bd has open correctness work or open acceptance for it.
- **planned**: not implemented. A bd task exists.
- **deferred**: not implemented. Work starts only after a recorded decision.

## Window management

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| BSP tiling tree | done | Each desktop is a binary tree of windows. Split, rotate, flip, equalize, balance, circulate and preselect. | |
| Receptacles, void and count split | done | Empty slots that hold a place in the tree for the next window. | |
| Monocle | done | One tiled window fills the desktop. | |
| Floating windows | done | Windows outside the tree. Move and resize with the pointer modifier. | |
| Keyboard move chords | done | Move a window with keys, with the same result as drag and drop. | |
| Committed and pending geometry | partial | Resize and fullscreen show correct frames while a client is slow to commit. | shale-bf9.10 |
| Scrolling layout | later | A niri-style desktop: an endless strip of columns that scrolls to the focused window. Needs a size estimate and a roadmap entry first. | shale-7v6.1 |
| Scratchpad | done | Named windows outside the tree that show and hide on command. | shale-9nc.4, shale-9nc.6 |
| Sticky windows | partial | The flag, selectors and rules exist. The cross-desktop visibility policy is not defined. | shale-7v6.3 |
| Window rules | done | Match app id, class or title, then set floating, desktop, monitor, effects and other properties. | |
| EasyMotion | done | Labels on each window; type a label to focus that window. Moves to the Quickshell shell. | shale-mux.17 |

## Desktops and monitors

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| Desktop rings | done | Each monitor has its own ordered list of desktops. Move, swap and reorder desktops. | |
| Output configuration | done | Mode, position, fractional scale (0.5 to 8), eight transforms, enable and disable. | shale-y41.3 |
| Mirroring | done | Mirror one output on another, also for overlapping regions. | |
| Underscan | done | Inset the usable area of an output, for CRT screens. | |
| Primary monitor | done | Name one monitor as primary; without one, the top-left monitor is primary. Other settings, such as a mirror source, can refer to it. A monitor without a role that leaves hands its desktops to the primary. Focus starts on the primary. | |
| Monitor identity profiles | partial | Settings follow a monitor by EDID identity, on any port. Physical reconnect is not validated. | shale-y41.8 |
| Workspace groups and monitor roles | partial | Roles map monitors to purposes. Groups switch desktops on several monitors together. Fallback, park and collapse policy is open. | shale-y9w.1, shale-y9w.2, shale-y9w.3, shale-y9w.6 |
| Group status reporting | planned | Query and events show group state and each transition. | shale-y9w.4 |

## Overview

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| Overview modes | partial | Exposé, window switcher, workspace carousel and Activities view on all connected monitors. The workspace carousel and Activities view are experimental. The native core is frozen at these modes. | shale-2cc.1, shale-2cc.2 |
| Live previews | done | Each preview updates while Overview is open: of a window on screen, of one that Overview covers, and of one on a hidden desktop, at most `preview.max_fps` times a second. | shale-8u6h.2 |
| Hidden windows draw on demand | done | A window on a hidden desktop draws only while Overview or a capture session (OBS, a shell preview) asks for it. Without one, and while the session is locked, it sleeps. | shale-2cc.13, shale-8u6h.2 |

## Effects and animation

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| Blur | done | SceneFX background blur behind transparent windows and layer surfaces, with a cache. | shale-9nc.1, shale-9nc.7 |
| Rounded corners, shadows, opacity | done | Per-window effects from config and rules. | |
| Inactive-window dim | done | Unfocused windows are dimmed. The change is instant. | |
| Animated inactive dim | planned | The dim fades on focus change. | shale-7v6.4 |
| Window and layer animations | done | Open, close and move animations with easing profiles. | shale-9nc.11 |
| Workspace transitions | partial | Engine hooks exist. Synchronized multi-output transitions are open. | shale-9nc.12 |
| Native zoom | planned | Magnify the output around the cursor, without an external process. | shale-lcz.1, shale-lcz.2, shale-lcz.3 |

## Configuration and control

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| Lua configuration | partial | LuaJIT `init.lua` sets keys, bindings, rules, profiles, roles, autostart and idle. A key can call a Lua function. | shale-bf9.7, shale-43k.3 |
| Config check | done | `shale --check-config [PATH]` prints every error of a config without a session. | shale-ggm |
| Fail-soft load | done | A bad item in `init.lua` is reported with file and line and skipped; the rest applies, at startup and on reload. | shale-5zr, shale-43k.2, shale-43k.4 |
| Native key bindings | partial | Chords, chains, modal bindings and key repeat, without an external hotkey daemon. | shale-43k.6 |
| First-run defaults | planned | An installed default `init.lua` that works with an empty user config. | shale-43k.5 |
| IPC and `shalec` | partial | bspwm-style commands, selectors and queries over a Unix socket. Bounds and framing work is open. | shale-bf9.3, shale-bf9.4, shale-bf9.9 |
| JSON queries and events | partial | Tree, monitor and effect state as JSON; an event stream for subscribers. | shale-bf9.5, shale-bf9.6 |
| State dump | done | Dump config, rules, bindings, desktops and the tree as JSON. | |
| CLI help and version | partial | `--help` and `--version` on `shale` and `shalec`; bad arguments fail. | shale-y41.6 |
| Logging | done | Info level by default, `-d` for debug, `-l FILE` for a rotated log file. | |

## Session, input and capture

| Feature | Status | Definition | bd |
| --- | --- | --- | --- |
| Session lock | partial | Fail-closed lock: outputs stay covered and input stays blocked if the locker dies. | shale-y41.1 |
| Idle policy | done | Idle stages, screen dim fade, output power-off and idle inhibitors. | shale-y41.4 |
| Input device configuration | partial | XKB layout and repeat, libinput settings, hotplug. | shale-y41.2 |
| Cursor theme and size | done | Set the XCursor theme and size; clients started later get the same values. | shale-n1f |
| Touch and tablet | partial | Touch, pen and tablet pad input. | shale-bf9.13 |
| Input methods | partial | IME relay for text input. | shale-y41.5 |
| Xwayland | partial | X11 applications, including popups and override-redirect windows. | shale-y41.3 |
| Screen capture | partial | Output and window capture for grim, OBS and portals. Real-client validation is open. | shale-y41.7 |
| Session files | partial | `shale-session`, a wayland-sessions entry and portal configuration. | shale-y41.6 |

## Out of scope

Shale does not include status bars or widgets, a plugin runtime, third-party
extensions, custom Wayland protocols, custom shaders, or forks of wlroots or SceneFX.
UI that a shell can build from `shalec` and standard protocols (Overview extensions,
window labels, screenshot wrappers, application rule sets) belongs in the shell or the user
config, not in the compositor.

## Wayland protocols

Status values:

- **supported**: implemented and wire-tested. No open acceptance in the catalogue.
- **partial**: implemented, but hardware, GPU or real-client acceptance is open.
- **optional**: works only with a build option, a backend or a hardware feature.
- **not planned**: Shale will not implement it.

Do not edit the table by hand. It comes from the inventory in [wayland-protocols.md](wayland-protocols.md).
Regenerate it with `python3 scripts/sync-wayland-catalogue.py`.

<!-- protocols:begin -->
| Protocol | Status | Notes |
| --- | --- | --- |
| wl_compositor / wl_subcompositor | supported | implemented via wlroots and SceneFX; synchronized and desynchronized subsurface lifecycle wire-tested |
| wl_shm | supported | implemented via wlroots; SHM pool/buffer submission and mapped surface lifecycle wire-tested |
| linux-dmabuf-v1 | partial | wired; duplicate global fixed and registry tested, GPU acceptance open |
| linux-drm-syncobj-v1 | optional | Needs DRM timeline support in the driver. implemented; DRM timeline gated synchronization, snapshot acquire and GPU release ownership; hardware acceptance pending |
| wl_drm | optional | Legacy; only when the renderer has a DRM device. implemented; renderer-gated legacy DRM PRIME compatibility; flink explicitly rejected |
| wl_data_device_manager | supported | implemented; serial-validated pointer/touch data-device drags and composed icons; pointer payload evidence |
| wl_seat | supported | implemented; configurable XKB/client repeat and libinput settings with accurate device capability lifecycle |
| wl_output / xdg-output | partial | wired; advertised mode preparation tested, physical output acceptance open |
| viewporter | supported | implemented via wlroots and SceneFX; viewport automated wire lifecycle passed |
| fractional-scale-v1 | supported | implemented via wlroots and SceneFX; fractional-scale automated wire lifecycle passed |
| single-pixel-buffer-v1 | supported | implemented via wlroots and SceneFX; single-pixel automated wire lifecycle passed |
| alpha-modifier-v1 | supported | implemented via wlroots and SceneFX; alpha automated wire lifecycle passed |
| presentation-time | supported | implemented via wlroots and SceneFX; presentation automated wire lifecycle passed |
| fifo-v1 / commit-timing-v1 | supported | implemented; ordered refresh-barrier and presentation-clock timestamp constraints |
| xdg-shell | supported | implemented; xdg-shell state, bounds, suspension, fullscreen targets and popup constraint policy; targeted evidence |
| xdg-decoration | supported | implemented; initial and repeated xdg decoration negotiation wire-tested |
| KDE server-decoration | supported | implemented; legacy decoration negotiation enforces the documented server-side border policy |
| xdg-activation-v1 | supported | implemented; recent-input token policy with visible desktop activation, replay protection and urgency fallback |
| wlr-layer-shell v5 | supported | implemented; exclusive/on-demand layer focus, reserved layout and fullscreen stacking policy |
| Xwayland | optional | Needs XCB at build time and Xwayland at run time. implemented; plain startup, X11 window states, interactive requests and override-redirect geometry |
| ext-session-lock-v1 | supported | implemented; presentation-gated lock boundary with unit and isolated client evidence |
| xdg-dialog-v1 | supported | implemented; modal hint, floating policy and teardown wire-tested |
| xdg-foreign-v2 | partial | implemented; export/import revocation tested, parenting acceptance open |
| xdg-toplevel-icon-v1 | supported | implemented; icon lifetime, replacement and overview consumption tested |
| xdg-system-bell-v1 | supported | implemented; unfocused bell sets urgency in wire contract |
| xdg-toplevel-drag-v1 | supported | implemented; source-owned toplevel movement integrated with data-device drag lifecycle; wire drop evidence |
| cursor-shape-v1 | supported | implemented; pointer and tablet-tool focus-aware cursor shape requests with modal and serial guards |
| tablet-v2 | supported | implemented; pen axes, cursor/focus, pointer fallback and tablet pad routing; synthetic backend tests passed |
| pointer-gestures-v1 | supported | implemented; swipe pinch hold payload and focus cancellation wire-tested |
| pointer-constraints-v1 | partial | implemented; focused pointer lock and confinement; automated wire evidence, physical acceptance pending |
| relative-pointer-v1 | supported | implemented; relative motion wire payload and routing tested |
| primary-selection-v1 | supported | implemented; byte-exact primary transfer tested |
| text-input-v3 | partial | implemented; focused text-input lifecycle and committed editor context; IME relay tracked separately |
| input-method-v2 | supported | implemented; bidirectional focused IME relay, keyboard grabs and candidate popups; automated separate-client evidence |
| virtual-keyboard-v1 | supported | implemented; client keymap and focused key delivery wire-tested |
| wlr-virtual-pointer | supported | implemented; trusted pointer injection wire events tested |
| keyboard-shortcuts-inhibit-v1 | supported | implemented; shortcut forwarding and emergency escape wire-tested |
| idle-inhibit-v1 | supported | implemented; fullscreen workspace visibility and inhibitor lifetime tested |
| ext-idle-notify-v1 | supported | implemented; notification timeout and inhibition transitions wire-tested |
| ext-transient-seat-v1 | supported | implemented; independent trusted transient seats with virtual input, focus, capabilities and lifecycle evidence |
| wlr-foreign-toplevel-mgmt | supported | implemented; taskbar state controls, parent relationships and visible output membership with headless wire evidence |
| ext-foreign-toplevel-list | supported | implemented; foreign list identification and capture source lookup wire-tested |
| ext-workspace-v1 | supported | implemented; transactional workspace publication and desktop create/activate/assign/remove requests |
| wlr-data-control | supported | implemented via wlroots; legacy data-control clipboard transfer and source destruction wire-tested |
| ext-data-control-v1 | partial | implemented; clipboard payload tested, lifecycle acceptance open |
| security-context-v1 | supported | implemented policy; all privileged desktop globals filtered from security-context clients, direct bind denial tested |
| wlr-output-management | supported | implemented; startup heads and integer scale transactions tested |
| wlr-output-power-mgmt | supported | implemented; power feedback and monitor ownership tested |
| wlr-gamma-control | optional | Needs a gamma LUT on the output. implemented via wlroots and SceneFX; unsupported headless gamma LUT reports protocol failure, physical LUT acceptance pending |
| color-management-v1 | partial | implemented; explicit SDR color description support; HDR and ICC capabilities not advertised |
| tearing-control-v1 | partial | implemented; opt-in fullscreen asynchronous DRM commits with synchronized fallback; physical evidence pending |
| content-type-v1 | supported | implemented; advisory content hint lifecycle tested |
| drm-lease-v1 | optional | DRM backend only. implemented; DRM-backend non-desktop lease policy and lock revocation; hardware acceptance pending |
| wlr-screencopy | supported | implemented; sustained composed frame capture through idle gaps wire-tested |
| ext-image-copy-capture (output) | supported | implemented via wlroots and SceneFX; composed output source and SHM frame capture wire-tested |
| ext-image-copy-capture (toplevel) | supported | implemented; isolated toplevel SHM capture with exact content dimensions wire-tested |
| wlr-export-dmabuf | supported | implemented; trusted output DMA-BUF export with backend cancellation and FD lifecycle evidence |
| xdg-desktop-portal (config) | supported | implemented; installed session/portal integration with isolated package and environment-import evidence |
<!-- protocols:end -->
