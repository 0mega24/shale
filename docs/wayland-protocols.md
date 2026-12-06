# Wayland protocol catalogue

This table lists the 58 audit entries. An entry is a protocol family, Xwayland or a
portal/session configuration. It is not one global.

Each state is evidence, not a conformance claim. A missing or partial entry is open.
Per-protocol support is in [features.md](features.md). The per-entry evidence is in the
private shale-wiki repo.

## Inventory

| ID | Entry | Area | Current evidence/state |
| --- | --- | --- | --- |
| WL-01 | wl_compositor / wl_subcompositor | Core | implemented via wlroots and SceneFX; synchronized and desynchronized subsurface lifecycle wire-tested |
| WL-02 | wl_shm | Core | implemented via wlroots; SHM pool/buffer submission and mapped surface lifecycle wire-tested |
| WL-03 | linux-dmabuf-v1 | Core | wired; duplicate global fixed and registry tested, GPU acceptance open |
| WL-04 | linux-drm-syncobj-v1 | Core | implemented; DRM timeline gated synchronization, snapshot acquire and GPU release ownership; hardware acceptance pending |
| WL-05 | wl_drm | Core | implemented; renderer-gated legacy DRM PRIME compatibility; flink explicitly rejected |
| WL-06 | wl_data_device_manager | Core | implemented; serial-validated pointer/touch data-device drags and composed icons; pointer payload evidence |
| WL-07 | wl_seat | Core | implemented; configurable XKB/client repeat and libinput settings with accurate device capability lifecycle |
| WL-08 | wl_output / xdg-output | Core | wired; advertised mode preparation tested, physical output acceptance open |
| WL-09 | viewporter | Core | implemented via wlroots and SceneFX; viewport automated wire lifecycle passed |
| WL-10 | fractional-scale-v1 | Core | implemented via wlroots and SceneFX; fractional-scale automated wire lifecycle passed |
| WL-11 | single-pixel-buffer-v1 | Core | implemented via wlroots and SceneFX; single-pixel automated wire lifecycle passed |
| WL-12 | alpha-modifier-v1 | Core | implemented via wlroots and SceneFX; alpha automated wire lifecycle passed |
| WL-13 | presentation-time | Core | implemented via wlroots and SceneFX; presentation automated wire lifecycle passed |
| WL-14 | fifo-v1 / commit-timing-v1 | Core | implemented; ordered refresh-barrier and presentation-clock timestamp constraints |
| WL-15 | xdg-shell | Shell | implemented; xdg-shell state, bounds, suspension, fullscreen targets and popup constraint policy; targeted evidence |
| WL-16 | xdg-decoration | Shell | implemented; initial and repeated xdg decoration negotiation wire-tested |
| WL-17 | KDE server-decoration | Shell | implemented; legacy decoration negotiation enforces the documented server-side border policy |
| WL-18 | xdg-activation-v1 | Shell | implemented; recent-input token policy with visible desktop activation, replay protection and urgency fallback |
| WL-19 | wlr-layer-shell v5 | Shell | implemented; exclusive/on-demand layer focus, reserved layout and fullscreen stacking policy |
| WL-20 | Xwayland | Shell | implemented; plain startup, X11 window states, interactive requests and override-redirect geometry |
| WL-21 | ext-session-lock-v1 | Shell | implemented; presentation-gated lock boundary with unit and isolated client evidence |
| WL-22 | xdg-dialog-v1 | Shell | implemented; modal hint, floating policy and teardown wire-tested |
| WL-23 | xdg-foreign-v2 | Shell | implemented; export/import revocation tested, parenting acceptance open |
| WL-24 | xdg-toplevel-icon-v1 | Shell | implemented; icon lifetime, replacement and overview consumption tested |
| WL-25 | xdg-system-bell-v1 | Shell | implemented; unfocused bell sets urgency in wire contract |
| WL-26 | xdg-toplevel-drag-v1 | Shell | implemented; source-owned toplevel movement integrated with data-device drag lifecycle; wire drop evidence |
| WL-27 | cursor-shape-v1 | Input | implemented; pointer and tablet-tool focus-aware cursor shape requests with modal and serial guards |
| WL-28 | tablet-v2 | Input | implemented; pen axes, cursor/focus, pointer fallback and tablet pad routing; synthetic backend tests passed |
| WL-29 | pointer-gestures-v1 | Input | implemented; swipe pinch hold payload and focus cancellation wire-tested |
| WL-30 | pointer-constraints-v1 | Input | implemented; focused pointer lock and confinement; automated wire evidence, physical acceptance pending |
| WL-31 | relative-pointer-v1 | Input | implemented; relative motion wire payload and routing tested |
| WL-32 | primary-selection-v1 | Input | implemented; byte-exact primary transfer tested |
| WL-33 | text-input-v3 | Input | implemented; focused text-input lifecycle and committed editor context; IME relay tracked separately |
| WL-34 | input-method-v2 | Input | implemented; bidirectional focused IME relay, keyboard grabs and candidate popups; automated separate-client evidence |
| WL-35 | virtual-keyboard-v1 | Input | implemented; client keymap and focused key delivery wire-tested |
| WL-36 | wlr-virtual-pointer | Input | implemented; trusted pointer injection wire events tested |
| WL-37 | keyboard-shortcuts-inhibit-v1 | Input | implemented; shortcut forwarding and emergency escape wire-tested |
| WL-38 | idle-inhibit-v1 | Input | implemented; fullscreen workspace visibility and inhibitor lifetime tested |
| WL-39 | ext-idle-notify-v1 | Input | implemented; notification timeout and inhibition transitions wire-tested |
| WL-40 | ext-transient-seat-v1 | Input | implemented; independent trusted transient seats with virtual input, focus, capabilities and lifecycle evidence |
| WL-41 | wlr-foreign-toplevel-mgmt | Desktop | implemented; taskbar state controls, parent relationships and visible output membership with headless wire evidence |
| WL-42 | ext-foreign-toplevel-list | Desktop | implemented; foreign list identification and capture source lookup wire-tested |
| WL-43 | ext-workspace-v1 | Desktop | implemented; transactional workspace publication and desktop create/activate/assign/remove requests |
| WL-44 | wlr-data-control | Desktop | implemented via wlroots; legacy data-control clipboard transfer and source destruction wire-tested |
| WL-45 | ext-data-control-v1 | Desktop | implemented; clipboard payload tested, lifecycle acceptance open |
| WL-46 | security-context-v1 | Desktop | implemented policy; all privileged desktop globals filtered from security-context clients, direct bind denial tested |
| WL-47 | wlr-output-management | Output | implemented; startup heads and integer scale transactions tested |
| WL-48 | wlr-output-power-mgmt | Output | implemented; power feedback and monitor ownership tested |
| WL-49 | wlr-gamma-control | Output | implemented via wlroots and SceneFX; unsupported headless gamma LUT reports protocol failure, physical LUT acceptance pending |
| WL-50 | color-management-v1 | Output | implemented; explicit SDR color description support; HDR and ICC capabilities not advertised |
| WL-51 | tearing-control-v1 | Output | implemented; opt-in fullscreen asynchronous DRM commits with synchronized fallback; physical evidence pending |
| WL-52 | content-type-v1 | Output | implemented; advisory content hint lifecycle tested |
| WL-53 | drm-lease-v1 | Output | implemented; DRM-backend non-desktop lease policy and lock revocation; hardware acceptance pending |
| WL-54 | wlr-screencopy | Capture | implemented; sustained composed frame capture through idle gaps wire-tested |
| WL-55 | ext-image-copy-capture (output) | Capture | implemented via wlroots and SceneFX; composed output source and SHM frame capture wire-tested |
| WL-56 | ext-image-copy-capture (toplevel) | Capture | implemented; isolated toplevel SHM capture with exact content dimensions wire-tested |
| WL-57 | wlr-export-dmabuf | Capture | implemented; trusted output DMA-BUF export with backend cancellation and FD lifecycle evidence |
| WL-58 | xdg-desktop-portal (config) | Capture | implemented; installed session/portal integration with isolated package and environment-import evidence |
