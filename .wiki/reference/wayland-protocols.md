---
type: reference
title: Wayland protocol catalogue
updated: 2026-10-14
tags:
  - shale
  - wayland
---

# Wayland protocol catalogue

[Master scope and gates](../MASTER.md#daily-driver-remediation-plan)

Target: handle all 58 original audit entries with implementation, policy, tests and explicit evidence. The inventory includes protocol families, Xwayland and portal/session configuration; it is not 58 independent globals.

> Source baseline: 2b19119. Advertisement, source wiring, automated behavior and hardware acceptance are different evidence levels. Missing or partial entries remain open. A test file is not a test pass.

Structured source: vault-owned wayland-protocols.json, mirrored here for standalone clones. Regenerate with python3 scripts/sync-wayland-catalogue.py; --check verifies both snapshots.

## Implementation progress

58 entries have dedicated implementation, fix or verification records. 0 entries remain unimplemented. This is not a count of fully conformant protocols.

Per-protocol logs live in .wiki/evidence/wayland/. Each implementation slice has its own Conventional Commit. The shared lifecycle and client harness have separate infrastructure commits. No production session was replaced or restarted.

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

## WL-01 — wl_compositor / wl_subcompositor

**What:** Surface trees and subsurfaces.

**Why:** Every toolkit needs windows composed from buffers and child surfaces.

**Implementation and policy:** wlroots owns surface commit/lifetime validation; SceneFX builds subsurface trees.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_compositor_create
- [src/surface.c](../../src/surface.c) — server_new_xdg_toplevel

**Evidence:** implemented via wlroots and SceneFX; synchronized and desynchronized subsurface lifecycle wire-tested.
- test/headless_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-01.txt: PASS: meson test -C build wayland_subsurface; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Map/destroy nested synchronized and desynchronized surfaces; verify ordering and pixels.

**Original audit observation:** Surfaces and subsurfaces work via the scene graph.

**Protocol commits:**

- 7b5321f test(wayland): record core surface and subsurface behavior

**Specification:** subprojects/wayland/protocol/wayland.xml — https://gitlab.freedesktop.org/wayland/wayland

## WL-02 — wl_shm

**What:** Shared-memory buffer transport.

**Why:** Software clients and fallback rendering need a common CPU buffer path.

**Implementation and policy:** Initialize only SHM through renderer helper; scene consumes supported buffer formats.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_renderer_init_wl_shm

**Evidence:** implemented via wlroots; SHM pool/buffer submission and mapped surface lifecycle wire-tested.
- test/headless_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-02.txt: PASS: meson test -C build wayland_shell-map; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Map SHM formats, damage and release; reject malformed buffers.

**Original audit observation:** Shared-memory buffers with renderer formats.

**Protocol commits:**

- a7cbb02 test(wayland): record shared memory buffer submission

**Specification:** subprojects/wayland/protocol/wayland.xml — https://gitlab.freedesktop.org/wayland/wayland

## WL-03 — linux-dmabuf-v1

**What:** DMA-BUF buffer import and feedback.

**Why:** GPU clients share images without copying through CPU memory.

**Implementation and policy:** One renderer-backed v5 global plus scene feedback; combined initialization no longer creates a duplicate.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_linux_dmabuf_v1_create_with_renderer

**Evidence:** wired; duplicate global fixed and registry tested, GPU acceptance open.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-03.txt: PASS: meson test -C build wayland_dmabuf; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** DRM registry must expose exactly one global; import modifier/format buffers and verify release/feedback on real GPU.

**Original audit observation:** v5 with scanout feedback. Bug: wlr_renderer_init_wl_display also creates a v4 global, so clients see two.

**Protocol commits:**

- d2e7618 fix(render): advertise a single linux dmabuf global

**Specification:** subprojects/wayland-protocols/stable/linux-dmabuf/linux-dmabuf-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/stable/linux-dmabuf/linux-dmabuf-v1.xml

## WL-04 — linux-drm-syncobj-v1

**What:** DRM syncobj explicit synchronization.

**Why:** GPU producers and consumers need acquire/release ordering, especially on explicit-sync driver paths.

**Implementation and policy:** Advertise syncobj-v1 only when both renderer/backend support timelines and have DRM FDs. wlroots synchronizes surface commits and SceneFX consumes acquire/release fences. Overview and close snapshot copies preserve acquire timelines/points. Committed buffer state retains its release merger until all scene/snapshot buffer ownership ends; per-sample GPU waiters retain buffers until every output consumer signals completion, covering copies and secondary outputs. Failed waiter allocation retains rather than prematurely releases a buffer. While explicit synchronization is active, reject newly attached outputs lacking DRM timelines instead of rendering explicit buffers unsafely.

**Code surface:**

- [src/syncobj.c](../../src/syncobj.c) — shale_syncobj_init, surface_committed, sampled, shale_scene_buffer_copy_buffer
- [src/output.c](../../src/output.c) — server_new_output capability admission, output_frame sample tracking
- [src/overview.c](../../src/overview.c) — copy_scene_buffer acquire dependency copying
- [src/surface.c](../../src/surface.c) — close_snapshot_capture_buffer acquire dependency copying

**Evidence:** implemented; DRM timeline gated synchronization, snapshot acquire and GPU release ownership; hardware acceptance pending.
- .wiki/evidence/wayland/WL-04.txt: PASS: meson test -C build syncobj; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Real render-node DRM timeline test (not KMS rendering) verifies capability gating, copied acquire timeline/point, a snapshot buffer retained after both scene nodes are destroyed, and release only after the real DRM timeline point is signalled. Remaining: full Wayland DMA-BUF acquire/release wire cycle, NVIDIA/Vulkan applications, DRM scanout and multi-GPU/output stress. Headless-only sessions do not advertise the global because their SceneFX outputs lack timelines.

**Original audit observation:** Explicit sync. Needed for a good NVIDIA experience; SceneFX already supports it.

**Protocol commits:**

- 526c6e1 feat(render): preserve explicit synchronization across scene snapshots

**Specification:** subprojects/wayland-protocols/staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml

## WL-05 — wl_drm

**What:** Legacy wl_drm transport.

**Why:** Older EGL clients may require the deprecated negotiation path.

**Implementation and policy:** Renderer-gated wlroots wl_drm v2 advertises the DRM render node, supported implicit-modifier formats and PRIME capability. Authentication succeeds for render nodes; PRIME buffers enter the regular wlr_buffer renderer path and release lifecycle. Deprecated global-name/flink requests explicitly fail, following the wlroots PRIME-only compatibility policy; linux-dmabuf remains the preferred modern interface.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_drm_create after renderer initialization
- [subprojects/wlroots/types/wlr_drm.c](../../subprojects/wlroots/types/wlr_drm.c) — drm_handle_create_prime_buffer, buffer_handle_release

**Evidence:** implemented; renderer-gated legacy DRM PRIME compatibility; flink explicitly rejected.
- .wiki/evidence/wayland/WL-05.txt: PASS: meson test -C build wayland_legacy-drm; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Automated headless/GLES2 wire check verifies render node, PRIME-only capabilities, formats and authentication. Remaining: a Mesa legacy client importing an actual PRIME buffer and buffer release under rendering; flink is intentionally unsupported legacy behavior.

**Original audit observation:** Legacy EGL path; only very old clients care.

**Protocol commits:**

- 7e1ccbd feat(render): expose legacy drm prime buffer compatibility

**Specification:** subprojects/wlroots/protocol/drm.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-06 — wl_data_device_manager

**What:** Clipboard and drag-and-drop.

**Why:** Applications exchange copied text, images and dragged files.

**Implementation and policy:** Core clipboard requests use wlroots serial checks and are blocked while locked. Data-device drag requests validate an active pointer or touch grab serial and reject invalid/modal/locked requests. wlroots manages offers, actions, data FDs and drop/finish lifecycle; the compositor forwards target motion, renders a composed drag icon, omits drag visuals from target selection, and cancels on lock/modal entry. Touch drags retarget through the touch grab API rather than retaining the original contact target.

**Code surface:**

- [src/dnd.c](../../src/dnd.c) — requested, shale_dnd_update, shale_dnd_touch_motion, shale_dnd_scene_at
- [src/seat.c](../../src/seat.c) — seat_request_set_selection, server_cursor_button, process_cursor_motion
- [src/touch.c](../../src/touch.c) — touch drag target routing
- [src/session_lock.c](../../src/session_lock.c) — clear_lock_input drag cancellation

**Evidence:** implemented; serial-validated pointer/touch data-device drags and composed icons; pointer payload evidence.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-06.txt: PASS: meson test -C build wayland_drag-drop; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Pointer wire test starts from a real virtual-pointer button serial, negotiates a copy action, drops, transfers MIME payload over an FD and finishes; invalid serial case must cancel without an offer/drop. Remaining: separate-application payloads, physical/emulated touch drags, source/target death, icon rendering and lock cancellation stress.

**Original audit observation:** Copy/paste works. Drag-and-drop never starts (no start_drag handler), and there's no drag icon.

**Protocol commits:**

- 4f3208f feat(input): handle data-device drag and drop grabs

**Specification:** subprojects/wayland/protocol/wayland.xml — https://gitlab.freedesktop.org/wayland/wayland

## WL-07 — wl_seat

**What:** Seat input capabilities and focus.

**Why:** Toolkits discover keyboards, pointers and touch and receive input on focused surfaces.

**Implementation and policy:** Track main-seat devices and recompute keyboard/pointer/touch capabilities on addition and destruction. Hot-removing the active keyboard selects a remaining keyboard, and the last device removes its capability. Configure native XKB rules/model/layout/variant/options through keyboard.* settings; blank values inherit XKB environment defaults. keyboard.repeat_rate and keyboard.repeat_delay_ms update existing main/transient keyboards, while virtual keyboards retain client-provided keymaps. Invalid layouts/repeat/acceleration settings preserve the previous setting. Configure available libinput tap-to-click (default on), natural scrolling (default off), left-handed mode, acceleration speed/profile; virtual devices bypass libinput. Keyboard input with no keymap is safely ignored. Lua reload reapplies input settings.

**Code surface:**

- [src/input.c](../../src/input.c) — shale_input_update_capabilities, shale_input_reconfigure, configure_libinput
- [src/config.c](../../src/config.c) — keyboard.* and input.* settings, rollback on invalid input configuration
- [src/transient_seat.c](../../src/transient_seat.c) — shale_transient_seats_reconfigure
- [src/touch.c](../../src/touch.c) — touch capability removal

**Evidence:** implemented; configurable XKB/client repeat and libinput settings with accurate device capability lifecycle.
- test/test_session_lock.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-07.txt: PASS: meson test -C build input_config; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Unit test verifies live German layout, configurable repeat, invalid-setting rollback, fallback keyboard selection and pointer/keyboard capability removal down to zero. Separate transient wire test verifies independent capabilities and key/button routing. Remaining physical acceptance: libinput touchpads, hotplug under held keys/buttons, hardware layout groups and VT/lock transitions. Binding-repeat local overrides are tracked separately from wl_keyboard client repeat.

**Original audit observation:** Single seat0. Pointer capability always advertised; keyboard removal doesn't update capabilities.

**Protocol commits:**

- d5c7eb8 feat(input): configure seat devices and refresh hotplug capabilities

**Specification:** subprojects/wayland/protocol/wayland.xml — https://gitlab.freedesktop.org/wayland/wayland

## WL-08 — wl_output / xdg-output

**What:** Output identity and logical geometry.

**Why:** Panels and apps need monitor names, dimensions, scale and logical placement.

**Implementation and policy:** Output layout and xdg-output describe the monitor topology; disabled-output global lifecycle still needs review.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_xdg_output_manager_v1_create
- [src/output.c](../../src/output.c) — server_new_output

**Evidence:** wired; advertised mode preparation tested, physical output acceptance open.
- test/contract_multimonitor.sh: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-08.txt: PASS: meson test -C build output_modes; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Enter/leave, geometry and global removal/reappearance under disable/reconnect/scale/rotation.

**Original audit observation:** Works. Minor: output globals are never destroyed, so disabled outputs stay advertised.

**Protocol commits:**

- 969783d fix(output): preserve advertised monitor mode timings

**Specification:** subprojects/wayland/protocol/wayland.xml — https://gitlab.freedesktop.org/wayland/wayland

**Specification:** subprojects/wayland-protocols/unstable/xdg-output/xdg-output-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/xdg-output/xdg-output-unstable-v1.xml

## WL-09 — viewporter

**What:** Viewport source/destination mapping.

**Why:** Video and toolkits crop and scale surface content independently of buffer size.

**Implementation and policy:** wlroots validates viewport state; SceneFX applies source/destination geometry.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_viewporter_create
- [subprojects/scenefx/types/scene/wlr_scene.c](../../subprojects/scenefx/types/scene/wlr_scene.c) — scene buffer rendering

**Evidence:** implemented via wlroots and SceneFX; viewport automated wire lifecycle passed.
- test/ext_image_copy_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-09.txt: PASS: meson test -C build wayland_viewport; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Pixel assertions for crops, transforms, invalid dimensions and scale interactions.

**Original audit observation:** Scene graph handles it.

**Protocol commits:**

- dd7e80e test(wayland): record viewport crop and destination lifecycle

**Specification:** subprojects/wayland-protocols/stable/viewporter/viewporter.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/stable/viewporter/viewporter.xml

## WL-10 — fractional-scale-v1

**What:** Fractional surface scale hints.

**Why:** Clients choose buffer resolution for logical output scaling.

**Implementation and policy:** Global exists; Shale currently accepts integer output scales only. Do not claim fractional output support.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_fractional_scale_manager_v1_create
- [src/surface.c](../../src/surface.c) — surface rendering

**Evidence:** implemented via wlroots and SceneFX; fractional-scale automated wire lifecycle passed.
- .wiki/evidence/wayland/WL-10.txt: PASS: meson test -C build wayland_fractional-scale; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Observe preferred_scale on output moves; distinguish valid hint support from deferred fractional output policy.

**Original audit observation:** Global exists, but output scale is integer-only (see Outputs), so clients only ever see whole numbers.

**Protocol commits:**

- 631ee13 test(wayland): verify preferred scale feedback

**Specification:** subprojects/wayland-protocols/staging/fractional-scale/fractional-scale-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/fractional-scale/fractional-scale-v1.xml

## WL-11 — single-pixel-buffer-v1

**What:** Single-pixel solid buffers.

**Why:** Toolkits create solid backgrounds without allocating large SHM images.

**Implementation and policy:** wlroots validates immutable pixel buffers and SceneFX renders them.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_single_pixel_buffer_manager_v1_create
- [subprojects/scenefx/types/scene/wlr_scene.c](../../subprojects/scenefx/types/scene/wlr_scene.c) — single pixel rendering

**Evidence:** implemented via wlroots and SceneFX; single-pixel automated wire lifecycle passed.
- .wiki/evidence/wayland/WL-11.txt: PASS: meson test -C build wayland_single-pixel; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** One-pixel buffer color/alpha and viewport expansion with image assertions.

**Original audit observation:** Scene graph handles it.

**Protocol commits:**

- 88b6fa7 test(wayland): exercise immutable single pixel buffers

**Specification:** subprojects/wayland-protocols/staging/single-pixel-buffer/single-pixel-buffer-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/single-pixel-buffer/single-pixel-buffer-v1.xml

## WL-12 — alpha-modifier-v1

**What:** Surface alpha multipliers.

**Why:** Clients apply opacity without rewriting buffer pixels.

**Implementation and policy:** wlroots synchronized alpha state is consumed by the scene graph.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_alpha_modifier_v1_create
- [src/surface.c](../../src/surface.c) — scene opacity

**Evidence:** implemented via wlroots and SceneFX; alpha automated wire lifecycle passed.
- .wiki/evidence/wayland/WL-12.txt: PASS: meson test -C build wayland_alpha; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Double-buffered alpha, parent/subsurface combination and capture/overview fidelity.

**Original audit observation:** Scene graph handles it.

**Protocol commits:**

- 0219937 test(wayland): exercise alpha modifier commit and teardown

**Specification:** subprojects/wayland-protocols/staging/alpha-modifier/alpha-modifier-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/alpha-modifier/alpha-modifier-v1.xml

## WL-13 — presentation-time

**What:** Presentation feedback.

**Why:** Media clients need actual presentation timing rather than frame callback guesses.

**Implementation and policy:** Presentation manager is bound to the backend and scene outputs.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_presentation_create
- [src/output.c](../../src/output.c) — output_frame

**Evidence:** implemented via wlroots and SceneFX; presentation automated wire lifecycle passed.
- .wiki/evidence/wayland/WL-13.txt: PASS: meson test -C build wayland_presentation; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Presented/discarded feedback, sequence/timestamps and output changes on real display.

**Original audit observation:** Present feedback for video players.

**Protocol commits:**

- 766521b test(wayland): verify presentation feedback delivery

**Specification:** subprojects/wayland-protocols/stable/presentation-time/presentation-time.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/stable/presentation-time/presentation-time.xml

## WL-14 — fifo-v1 / commit-timing-v1

**What:** FIFO and timed commit readiness.

**Why:** Vulkan FIFO clients need refresh barriers and scheduled content latching.

**Implementation and policy:** Implement both factories using wlroots pending-state locks and sequence-numbered per-surface commit records. FIFO set-barrier becomes active when its commit applies; wait-barrier holds later commits until a composed output latches the earlier state. Synchronized subsurface FIFO waits are ignored and offscreen/unmapped surfaces can progress. Commit timestamps use the same CLOCK_MONOTONIC domain as presentation, validate nanoseconds/duplicate pending timestamps, and release cached commits no earlier than the deadline while preserving order. Pending and committed constraints survive protocol-object destruction; surface destruction makes resources inert and cancels their queued records.

**Code surface:**

- [src/pacing.c](../../src/pacing.c) — client_committed, applied, wake, shale_pacing_latched
- [src/output.c](../../src/output.c) — output_frame latch notification after scene commit
- [src/meson.build](../../src/meson.build) — generated FIFO and commit-timing server interfaces

**Evidence:** implemented; ordered refresh-barrier and presentation-clock timestamp constraints.
- .wiki/evidence/wayland/WL-14.txt: PASS: meson test -C build wayland_pacing; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Headless wire test observes FIFO callbacks on separate refreshes (17 ms in recorded run), then verifies a future timestamp is honored after destroying the timer; FIFO destruction also preserves its committed wait. Remaining: duplicate/invalid request protocol errors, synchronized subsurface and external-fence ordering stress, occlusion, multi-output cadence and physical presentation timing. Applies no earlier than target, with event-loop millisecond scheduling precision.

**Original audit observation:** Newer frame-pacing protocols (Mesa/Vulkan FIFO present mode). Nice to have.

**Protocol commits:**

- 77c1074 feat(render): pace surface commits with fifo barriers and timestamps

**Specification:** subprojects/wayland-protocols/staging/fifo/fifo-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/fifo/fifo-v1.xml

**Specification:** subprojects/wayland-protocols/staging/commit-timing/commit-timing-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/commit-timing/commit-timing-v1.xml

## WL-15 — xdg-shell

**What:** Desktop window and popup roles.

**Why:** Normal apps need size/state negotiation, fullscreen, interaction and correctly positioned menus.

**Implementation and policy:** Advertise xdg-shell v6 with implemented maximize/fullscreen/minimize capabilities, configure bounds and suspension. Maximize fits the usable output area and restores tiled/floating state; minimize hides without closing, persists across workspace visibility changes and restores on explicit focus/activation. Fullscreen honors initial and repeated requests and requested output changes for tiled/floating/fullscreen windows, retains saved floating geometry and restores the owning desktop. Floating move/resize validates grab serials. Popups resolve root surface/CSD coordinates, constrain positioner geometry to their output at initial configure/reposition and update after root/output movement, including nested/layer parents. Ping/pong remains wlroots-managed, and close preserves a live save/cancel prompt.

**Code surface:**

- [src/window_state.c](../../src/window_state.c) — shale_toplevel_set_maximized, shale_toplevel_set_minimized, shale_toplevel_request_fullscreen
- [src/surface.c](../../src/surface.c) — xdg state handlers, popup_constraint, shale_shell_update
- [src/tree.c](../../src/tree.c) — shale_tree_set_fullscreen restoration
- [src/monitor.c](../../src/monitor.c) — hidden-window workspace visibility
- [src/output.c](../../src/output.c) — bounds/suspension/geometry updates

**Evidence:** implemented; xdg-shell state, bounds, suspension, fullscreen targets and popup constraint policy; targeted evidence.
- test/desktop_protocol_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-15.txt: PASS: meson test -C build wayland_window-state; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire cases cover repeated fullscreen and ignored close beyond two seconds, repeated maximize with fullscreen nesting and tiled restoration, minimize visibility/persistence/explicit focus, initial fullscreen, requested output origin/repeated retarget and bottom-right popup flip/slide plus reposition acknowledgement. Remaining: full floating/fullscreen output-change matrix, CSD/nested/layer popup visuals, actual suspension observations, real save dialogs and physical output/scale changes.

**Original audit observation:** v3 only (no bounds, wm_capabilities, suspended). Fullscreen, minimize, move, resize and window-menu requests are ignored; maximize is acknowledged only. Popups aren't unconstrained. No ping/pong.

**Protocol commits:**

- ad2b653 feat(shell): handle window state requests and constrain xdg popups
- f9d1bbb fix(xdg-shell): preserve tiled state on repeated fullscreen requests
- 056f466 fix(xdg-shell): honor fullscreen and preserve pending close windows

**Specification:** subprojects/wayland-protocols/stable/xdg-shell/xdg-shell.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/stable/xdg-shell/xdg-shell.xml

## WL-16 — xdg-decoration

**What:** xdg decoration negotiation.

**Why:** GTK/Qt clients and tiler agree who draws decorations.

**Implementation and policy:** Always select server decoration; Shale intentionally draws borders/effects without titlebars.

**Code surface:**

- [src/surface.c](../../src/surface.c) — decoration_request_mode

**Evidence:** implemented; initial and repeated xdg decoration negotiation wire-tested.
- test/headless_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-16.txt: PASS: meson test -C build wayland_decoration; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Real GTK/Qt decoration negotiation and mode changes; no duplicate client/server borders.

**Original audit observation:** Always forces server-side. Shale draws borders, corners and shadows only, with no titlebars, which is intended for a tiler.

**Protocol commits:**

- 3b6828e test(shell): verify xdg decoration negotiation

**Specification:** subprojects/wayland-protocols/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml

## WL-17 — KDE server-decoration

**What:** Legacy KDE decoration negotiation.

**Why:** Older GTK/Qt applications need the previous server-decoration protocol.

**Implementation and policy:** Advertise server decoration as the default and enforce it when legacy clients request another mode, matching the xdg-decoration border-only policy. Track per-decoration mode/destroy listeners and detach them before wlroots frees the object.

**Code surface:**

- [src/surface.c](../../src/surface.c) — new_kde_decoration; kde_decoration_mode; kde_decoration_destroy

**Evidence:** implemented; legacy decoration negotiation enforces the documented server-side border policy.
- .wiki/evidence/wayland/WL-17.txt: PASS: meson test -C build wayland_kde-decoration; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Bind legacy decoration client and verify server-mode events and usable rendering.

**Original audit observation:** Default mode SERVER, for older GTK/Qt clients.

**Protocol commits:**

- 597671a fix(shell): enforce legacy server decoration negotiation

**Specification:** subprojects/wlroots/protocol/server-decoration.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-18 — xdg-activation-v1

**What:** Activation tokens.

**Why:** Launchers and portals request attention/focus without arbitrary focus stealing.

**Implementation and policy:** Record whether each client token was minted from a currently focused seat0 client with a valid serial and recent user input; expire tokens after five seconds. wlroots rejects unknown, expired and consumed tokens. Allowed activation reveals the target desktop (including floating ownership), focuses its monitor and window, and clears urgency; requests before map defer this action until the target maps. Serial-less/background or modal/locked activation does not steal focus and marks an existing target urgent. Compositor-issued tokens remain trusted.

**Code surface:**

- [src/surface.c](../../src/surface.c) — activation_new_token, xdg_activation_request_activate, shale_toplevel_activate_visible
- [src/input.c](../../src/input.c) — shale_input_note_user_action
- [src/seat.c](../../src/seat.c) — pointer user-action tracking
- [src/touch.c](../../src/touch.c) — touch user-action tracking

**Evidence:** implemented; recent-input token policy with visible desktop activation, replay protection and urgency fallback.
- .wiki/evidence/wayland/WL-18.txt: PASS: meson test -C build wayland_activation; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test mints a valid token from a real pointer serial, hides the source workspace and verifies activation reveals it. Replay does not activate again; serial-less activation leaves the other desktop focused. Remaining: before-map launcher tokens, actual timeout, foreign-client tokens and modal/lock urgency assertions.

**Original audit observation:** Focuses unconditionally: no focus-steal policy or urgency fallback, and it doesn't switch to the window's desktop, so an invisible window can take focus. xdg windows only.

**Protocol commits:**

- fe51a69 fix(shell): validate activation intent and reveal target desktops

**Specification:** subprojects/wayland-protocols/staging/xdg-activation/xdg-activation-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xdg-activation/xdg-activation-v1.xml

## WL-19 — wlr-layer-shell v5

**What:** Layer-shell surfaces.

**Why:** Bars, wallpapers, launchers and notifications need anchored desktop layers.

**Implementation and policy:** Layer arrangement reserves positive exclusive zones before placing non-reserving surfaces. ON_DEMAND layers take keyboard focus only on click; TOP/OVERLAY EXCLUSIVE layers hold focus, preserve the prior window for restoration and are promoted above fullscreen when needed. Ordinary TOP panels remain below fullscreen; OVERLAY and session lock remain above. Popups use output bounds and repositioning from the xdg-shell implementation. Mode changes, unmap and destruction restore eligible focus.

**Code surface:**

- [src/layer.c](../../src/layer.c) — shale_layer_focus_exclusive; shale_layer_focus_surface; arrange_layer
- [src/seat.c](../../src/seat.c) — shale_focus_toplevel and pointer focus admission
- [src/shale.h](../../src/shale.h) — enum shale_fx_layer

**Evidence:** implemented; exclusive/on-demand layer focus, reserved layout and fullscreen stacking policy.
- .wiki/evidence/wayland/WL-19.txt: PASS: meson test -C build wayland_layer-focus; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Headless wire test covers reserved-zone geometry, on-demand click focus, exclusive focus retention against explicit window focus and restoration when interactivity becomes NONE. Remaining: real panels/launchers, nested popup visuals, fullscreen stacking pixels, output destruction and lock stress.

**Original audit observation:** Zones, anchors and layer changes work. The top layer stacks above fullscreen (bars over video). On-demand surfaces never get focus on click. Exclusive keyboard focus isn't enforced. Layer popups render under windows.

**Protocol commits:**

- fa4b7d5 fix(shell): enforce layer keyboard focus and fullscreen ordering

**Specification:** subprojects/wlroots/protocol/wlr-layer-shell-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-20 — Xwayland

**What:** X11 compatibility server.

**Why:** Steam, Wine and older apps still use X11 rather than native Wayland.

**Implementation and policy:** Start the lazy Xwayland server independently of startup commands and publish DISPLAY. Managed X11 windows use shared maximize/minimize/fullscreen and visible-desktop activation. Floating configure requests respect requested fields and min/max size hints; fixed-size and transient windows float. Pointer-held move/resize requests use the focused-surface interactive path. Override-redirect surfaces remain outside the tiling tree, use an upper scene layer, follow X geometry, and restore parent focus on unmap. wlroots owns XWM, ICCCM/EWMH transport and X11 surface association. Logical coordinates follow the compositor layout; scaled X11 sharpness is a hardware/application acceptance item. X11 surfaces also participate in shared seat/window-state updates and isolated capture lifecycle, including lock revocation and recreation.

**Code surface:**

- [src/xwayland.c](../../src/xwayland.c) — start_xwayland; xwayland_surface_request_configure; xwayland_surface_geometry; request handlers
- [src/window_state.c](../../src/window_state.c) — shared maximize/minimize/fullscreen state
- [src/surface.c](../../src/surface.c) — toplevel_is_transient; toplevel_has_fixed_size

**Evidence:** implemented; plain startup, X11 window states, interactive requests and override-redirect geometry.
- test/contract_xwayland.sh: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-20-startup.txt: PASS: rebuilt security_context_smoke and contract_xwayland_startup; complements the plain-start X11 contract
- .wiki/evidence/wayland/WL-20.txt: PASS: contract_xwayland, contract_xwayland_startup, session_lock, session_lock_contract and ext_image_copy_smoke (5/5); X11 window capture and shared lifecycle regression

**Remaining acceptance:** Both plain and startup-command launch contracts pass; the XCB client verifies maximize/fullscreen EWMH round trips and exercises override-redirect map/move/destroy. Remaining: actual X11 menus/dialogs, mouse move/resize, ICCCM hint combinations, urgency, scaled-output quality and mixed-DPI applications. The expanded X11 contracts additionally copy an actual isolated X11 window frame; five X11/capture/lock regression cases pass.

**Original audit observation:** Starts only with -s. Override-redirect menus are placed in the tiled layer and can open behind their window. No set_geometry, X restacking, urgency or X cursor. POPUP_MENU and TOOLTIP windows get tiled. Blurry on scaled outputs.

**Protocol commits:**

- 318c297 fix(xwayland): include x11 windows in shared seat and capture paths
- ee82366 fix(xwayland): handle window requests and unmanaged popup geometry
- 4908e48 fix(xwayland): start the server without a startup command

**Specification:** subprojects/wayland-protocols/staging/xwayland-shell/xwayland-shell-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xwayland-shell/xwayland-shell-v1.xml

## WL-21 — ext-session-lock-v1

**What:** Session locking.

**Why:** A locker must establish an opaque fail-closed security boundary.

**Implementation and policy:** TD-01 implements presentation-gated lock acknowledgement, cover, lock-only input and capture revocation.

**Code surface:**

- [src/session_lock.c](../../src/session_lock.c) — shale_session_lock_init

**Evidence:** implemented; presentation-gated lock boundary with unit and isolated client evidence.
- test/session_lock_contract.py: test source; execution evidence, when available, is recorded separately
- test/test_session_lock.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-21.txt: PASS: meson test -C build session_lock; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Physical GPU lock/crash/recovery, hotplug, VT and protected capture; headless evidence is not hardware acceptance.

**Original audit observation:** Fail-closed after TD-01. Hardware acceptance still pending.

**Protocol commits:**

- 53e7dd8 test(session): include tablet pads in the lock boundary fixture

**Specification:** subprojects/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-session-lock/ext-session-lock-v1.xml

## WL-22 — xdg-dialog-v1

**What:** Modal dialog hints.

**Why:** Toolkits identify dialogs that should block interaction with their parent.

**Implementation and policy:** Create the dialog manager, track modal changes and dialog destruction, and integrate modal dialogs into transient floating placement. Creating a nonmodal dialog object, unsetting its modal flag or destroying that object does not move an ordinary window out of the BSP tree. Focusing a parent resolves a mapped modal xdg child; client ownership and parent-cycle validation remain in wlroots. Modal focus policy obeys the lock and exclusive-layer boundary.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — new_dialog; dialog_modal; dialog_destroy
- [src/surface.c](../../src/surface.c) — toplevel_is_transient
- [src/seat.c](../../src/seat.c) — shale_focus_toplevel modal-child resolution

**Evidence:** implemented; modal hint, floating policy and teardown wire-tested.
- .wiki/evidence/wayland/WL-22.txt: PASS: dialog-default, dialog, shell-map and window-state (4/4); nonmodal object before/after map stays tiled, modal hint still floats
- .wiki/evidence/wayland/dialog-default-apps.txt: PASS: actual Nautilus, Ghostty and Alacritty all BSP tiled together in an isolated headless session with empty configuration

**Remaining acceptance:** Regression reproduced on the pre-fix code: merely constructing xdg-dialog before map yielded an empty BSP root. The new test covers construction before/after map, unset/destruction without a modal hint, and genuine modal floating. Real Nautilus/Ghostty/Alacritty windows are also verified as tiled in an isolated session. Remaining: parent focus blocking and dialog destruction/lock stress with real application workflows.

**Original audit observation:** Modal-dialog hints. Dialogs are currently detected by parent or fixed size at map.

**Protocol commits:**

- 2136435 fix(shell): keep nonmodal dialog windows in the bsp tree
- c2d0d49 feat(shell): apply xdg dialog placement and modal focus policy

**Specification:** subprojects/wayland-protocols/staging/xdg-dialog/xdg-dialog-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xdg-dialog/xdg-dialog-v1.xml

## WL-23 — xdg-foreign-v2

**What:** Cross-client window parenting.

**Why:** Portal file pickers need to be transient children of another process's window.

**Implementation and policy:** wlroots foreign registry and v2 importer/exporter validate handles, maintain xdg parent relationships and revoke on destruction.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_init
- [src/surface.c](../../src/surface.c) — toplevel_is_transient

**Evidence:** implemented; export/import revocation tested, parenting acceptance open.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-23.txt: PASS: meson test -C build wayland_foreign; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Export/import revocation is tested; cross-process parent placement and invalid/cyclic parent requests still need tests.

**Original audit observation:** Portals use it to parent file pickers over the calling app; without it, those dialogs open as unrelated windows.

**Protocol commits:**

- d2c7f74 feat(wayland): support xdg foreign window parenting handles

**Specification:** subprojects/wayland-protocols/unstable/xdg-foreign/xdg-foreign-unstable-v2.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/xdg-foreign/xdg-foreign-unstable-v2.xml

## WL-24 — xdg-toplevel-icon-v1

**What:** Toplevel icon metadata.

**Why:** Apps supply icons for window lists and switchers.

**Implementation and policy:** Advertise 32/48/64 icon size preferences. Take a reference on set_icon, release the previous icon on replacement/clear and the final reference on toplevel destruction. Overview consumes named/buffer icons as a window badge and rebuilds on changes. wlroots validates icon buffers and freezes icon objects after submission.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — set_icon and icon manager sizes
- [src/overview.c](../../src/overview.c) — icon badge creation
- [src/surface.c](../../src/surface.c) — toplevel icon lifetime

**Evidence:** implemented; icon lifetime, replacement and overview consumption tested.
- .wiki/evidence/wayland/WL-24.txt: PASS: meson test -C build wayland_icon; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Name/buffer icons, sizes, replacement/clear and refcount teardown; render a real icon consumer.

**Original audit observation:** Window icons for taskbars.

**Protocol commits:**

- e48deac feat(shell): retain toplevel icons and render overview badges

**Specification:** subprojects/wayland-protocols/staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml

## WL-25 — xdg-system-bell-v1

**What:** System bell attention requests.

**Why:** A background terminal needs a visible attention signal.

**Implementation and policy:** Map a surface bell to the existing urgent flag for an unfocused managed toplevel; focused/null-surface bells have no audible policy.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — ring
- [src/tree.c](../../src/tree.c) — shale_tree_set_flag

**Evidence:** implemented; unfocused bell sets urgency in wire contract.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-25.txt: PASS: meson test -C build wayland_bell; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** The wire contract verifies an unfocused managed toplevel becomes urgent. Focused/null-surface no-op policy and application integration remain for broader acceptance.

**Original audit observation:** Terminal bell to urgency.

**Protocol commits:**

- 5624d83 feat(wayland): map background system bells to window urgency

**Specification:** subprojects/wayland-protocols/staging/xdg-system-bell/xdg-system-bell-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xdg-system-bell/xdg-system-bell-v1.xml

## WL-26 — xdg-toplevel-drag-v1

**What:** Dragging a toplevel with a data drag.

**Why:** Browser tab tear-off should move the new window with the ongoing drag.

**Implementation and policy:** Implement the toplevel-drag factory and attachment lifecycle alongside normal serial-validated data-device drags. An attached mapped window floats and follows pointer/touch drag position, is omitted from drag target hit-testing, and keeps normal floating placement at drop; cancellation restores its original tiled/floating geometry when the window still exists. Attach-before-map is supported through map listeners, and unmap/destroy detaches automatically. Reject duplicate/finalized sources, duplicate attachments, ongoing destruction and using a reserved source as clipboard selection. The pinned wlroots 0.20 client-data-source ABI bridge is isolated in this module because that version provides no public source-resource accessor.

**Code surface:**

- [src/toplevel_drag.c](../../src/toplevel_drag.c) — get_drag, attach, started, shale_toplevel_drag_update, stop_move
- [src/dnd.c](../../src/dnd.c) — shale_dnd_scene_at drag visual exclusion
- [src/seat.c](../../src/seat.c) — reserved drag source selection rejection

**Evidence:** implemented; source-owned toplevel movement integrated with data-device drag lifecycle; wire drop evidence.
- .wiki/evidence/wayland/WL-26.txt: PASS: meson test -C build wayland_toplevel-drag; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test attaches an existing toplevel, maps an underlying target, starts from a real button serial, negotiates/transfers/finishes a drop on the target (requiring exclusion of the attached window), then checks the dragged window remains floating through IPC. Remaining: attach-before-map, detach/reattach/unmap, cancellation restoration, invalid request errors and real browser tab-detach workflows; transient-seat drag movement is wired through the generic per-seat drag bridge but needs a dedicated transfer test.

**Original audit observation:** Browser tab tear-off as a live window.

**Protocol commits:**

- 5b8ec10 feat(shell): move attached toplevels during data-device drags

**Specification:** subprojects/wayland-protocols/staging/xdg-toplevel-drag/xdg-toplevel-drag-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/xdg-toplevel-drag/xdg-toplevel-drag-v1.xml

## WL-27 — cursor-shape-v1

**What:** Named cursor shapes.

**Why:** Clients ask for standard text, resize and pointer cursors.

**Implementation and policy:** Resolve requested shape names through XCursor. Pointer requests require the focused seat client and a valid event serial; tablet requests require that tool's focused client and proximity serial. Suppress shape changes under lock, Overview, easymotion or compositor pointer grabs. Transient pointers use their own seat/cursor. Theme and size remain the compositor defaults.

**Code surface:**

- [src/seat.c](../../src/seat.c) — seat_request_set_shape
- [src/transient_seat.c](../../src/transient_seat.c) — shape_requested
- [src/tablet.c](../../src/tablet.c) — tool_cursor for client cursor surfaces

**Evidence:** implemented; pointer and tablet-tool focus-aware cursor shape requests with modal and serial guards.
- .wiki/evidence/wayland/WL-27.txt: PASS: meson test -C build wayland_cursor-shape; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Focused/unfocused requests, serial validation, all advertised shapes and output scaling.

**Original audit observation:** Named cursors work. The theme and size are fixed (NULL, 24).

**Protocol commits:**

- 3175f56 fix(input): validate cursor shapes for pointer and tablet focus

**Specification:** subprojects/wayland-protocols/staging/cursor-shape/cursor-shape-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/cursor-shape/cursor-shape-v1.xml

## WL-28 — tablet-v2

**What:** Tablet tool and pad input.

**Why:** Drawing apps need pressure, tilt, proximity and tablet buttons.

**Implementation and policy:** Bridge pen proximity, all six non-position axes, tip/buttons, native implicit grabs and client cursor requests. Absolute positions move the cursor and retarget native tablet surfaces; non-tablet applications receive pointer fallback and tip/button mapping. Tip-down focuses the hit window. Pads associate by backend attach events or libinput device groups and forward button, mode, ring and strip events to the associated tablet surface. Lock/modal cancellation releases grabs and fallback buttons; device/tool/pad removal detaches focus/listeners. input.tablet_output selects a connected output by name; empty or unavailable names use the whole layout. Mapping is resolved on movement, so output reconnection does not retain a stale output pointer.

**Code surface:**

- [src/tablet.c](../../src/tablet.c) — tool_position; cursor_tablet_tool_*; pad_*; tablet_destroy
- [src/input.c](../../src/input.c) — WLR_INPUT_DEVICE_TABLET and WLR_INPUT_DEVICE_TABLET_PAD admission
- [src/config.c](../../src/config.c) — input.tablet_output

**Evidence:** implemented; pen axes, cursor/focus, pointer fallback and tablet pad routing; synthetic backend tests passed.
- .wiki/evidence/wayland/WL-28.txt: PASS: meson test -C build tablet; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Synthetic backend test checks six axis payloads, lock suppression, pad attachment and tablet/tool/pad hot-removal. Remaining: native application wire/pixel checks for pen and pad events, physical proximity/tip/buttons, fallback, output mapping and multi-device hotplug. Synthetic evidence does not establish physical tablet acceptance.

**Original audit observation:** Pen axes, tip and buttons forwarded. The pen doesn't move the cursor, has no pointer fallback and no focus on tip. No pad support or output mapping.

**Protocol commits:**

- 22b3ce1 feat(input): complete tablet tool and pad event routing

**Specification:** subprojects/wayland-protocols/stable/tablet/tablet-v2.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/stable/tablet/tablet-v2.xml

## WL-29 — pointer-gestures-v1

**What:** Touchpad gesture forwarding.

**Why:** Browsers and document viewers use pinch, swipe and hold events.

**Implementation and policy:** Forward swipe, pinch and hold begin/update/end payloads to the focused seat0 pointer client. Track each active gesture target, cancel on focus/client loss, and suppress or cancel application gestures during compositor modal interactions and session lock. These events do not imply compositor workspace gesture bindings.

**Code surface:**

- [src/gestures.c](../../src/gestures.c) — shale_gestures_init; focus_changed; shale_gestures_cancel
- [src/seat.c](../../src/seat.c) — cursor gesture listeners and modal cancellation

**Evidence:** implemented; swipe pinch hold payload and focus cancellation wire-tested.
- .wiki/evidence/wayland/WL-29.txt: PASS: meson test -C build pointer_gestures; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Swipe/pinch/hold wire events and physical gesture clients, cancellation and no duplicate compositor actions.

**Original audit observation:** No swipe/pinch/hold, either as compositor gestures (planned F-03) or forwarded to apps (browser pinch-zoom, Evince).

**Protocol commits:**

- 807c2ff feat(input): forward pointer gestures with focus-safe cancellation

**Specification:** subprojects/wayland-protocols/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml

## WL-30 — pointer-constraints-v1

**What:** Pointer confinement and locking.

**Why:** Games, VMs and 3D editors need bounded or locked pointer motion.

**Implementation and policy:** wlroots owns protocol validation and committed regions; constraints.c activates only for the focused seat surface within its input region. Locked motion preserves relative events while suppressing cursor movement; relative and absolute input share segment clipping for confinement. Focus changes, modal grabs, lock policy, destruction and Ctrl+Alt+Escape release constraints; escape suppresses persistent reactivation until focus changes. Committed valid cursor hints restore the pointer on explicit release.

**Code surface:**

- [src/constraints.c](../../src/constraints.c) — refresh, shale_constraints_motion, shale_constraints_release
- [src/seat.c](../../src/seat.c) — server_cursor_motion, server_cursor_motion_absolute
- [src/input.c](../../src/input.c) — Ctrl+Alt+Escape emergency release

**Evidence:** implemented; focused pointer lock and confinement; automated wire evidence, physical acceptance pending.
- .wiki/evidence/wayland/WL-30.txt: PASS: meson test -C build pointer_constraints; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test covers locked activation, blocked movement, emergency release, confinement clipping, focus cancellation and one-shot lifetime. Remaining physical acceptance: games/Blender, absolute devices, output reconfiguration and repeated committed cursor hints/region changes.

**Original audit observation:** Games, Blender, VMs.

**Protocol commits:**

- e6fe976 feat(input): enforce focused pointer locking and confinement

**Specification:** subprojects/wayland-protocols/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml

## WL-31 — relative-pointer-v1

**What:** Relative pointer motion.

**Why:** Games and 3D applications need accelerated and raw motion beyond output edges.

**Implementation and policy:** Send cursor relative events in microseconds to seat-focused relative-pointer objects; suppress during lock, Overview and compositor grabs.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_relative_motion
- [src/seat.c](../../src/seat.c) — server_cursor_motion

**Evidence:** implemented; relative motion wire payload and routing tested.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-31-input.txt: PASS: relative_pointer client/server wire test: payload, timestamp, focus, lock, Overview and grab suppression
- .wiki/evidence/wayland/WL-31.txt: PASS: meson test -C build wayland_registry; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire payload/time and focus/modal suppression are tested. Physical mouse/game integration and long-session device churn remain.

**Original audit observation:** Raw mouse motion for games and 3D apps.

**Protocol commits:**

- a48b39a feat(wayland): forward relative pointer motion with focus guards

**Specification:** subprojects/wayland-protocols/unstable/relative-pointer/relative-pointer-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/relative-pointer/relative-pointer-unstable-v1.xml

## WL-32 — primary-selection-v1

**What:** Primary text selection.

**Why:** Selecting text and middle-click paste use a selection separate from Clipboard.

**Implementation and policy:** Create primary manager; accept wlroots-validated selection requests while unlocked and let wlroots deliver focused offers.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — primary_selection
- [src/protocols.c](../../src/protocols.c) — shale_protocols_init

**Evidence:** implemented; byte-exact primary transfer tested.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-32.txt: PASS: meson test -C build wayland_primary; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Byte-exact transfer from ext data-control source to ordinary primary-selection offer tested; cross-process replacement/destroy and serial rejection remain.

**Original audit observation:** Middle-click paste.

**Protocol commits:**

- 51d334e feat(wayland): handle primary selection requests and offers

**Specification:** subprojects/wayland-protocols/unstable/primary-selection/primary-selection-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/primary-selection/primary-selection-unstable-v1.xml

## WL-33 — text-input-v3

**What:** Text input fields.

**Why:** Toolkits expose surrounding text, selection and cursor rectangles to IMEs.

**Implementation and policy:** Own text-input-v3 objects per seat/client; send enter only to the keyboard-focused client surface and leave on focus loss or lock. wlroots commits enable/disable, UTF-8 surrounding text, content hints/purpose and cursor rectangle atomically. Select the most recently committed enabled object and expose a change signal for the input-method relay. Unfocused and locked objects cannot become the relay target.

**Code surface:**

- [src/text_input.c](../../src/text_input.c) — synchronize, shale_text_input_active, changed
- [src/protocols.c](../../src/protocols.c) — text-input manager lifecycle

**Evidence:** implemented; focused text-input lifecycle and committed editor context; IME relay tracked separately.
- .wiki/evidence/wayland/WL-33.txt: PASS: meson test -C build wayland_text-input; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Headless wire test covers focused enter, enable with Unicode surrounding text/content/cursor rectangle, leave when another application gains focus, disable and destruction. Bidirectional composing is covered by the input-method-v2 relay acceptance, not merely by this manager.

**Original audit observation:** IME text fields (fcitx5/ibus).

**Protocol commits:**

- 9c93af2 feat(input): track focused text input editor state

**Specification:** subprojects/wayland-protocols/unstable/text-input/text-input-unstable-v3.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/text-input/text-input-unstable-v3.xml

## WL-34 — input-method-v2

**What:** Input method service.

**Why:** fcitx5/ibus need a privileged server-side connection to text fields and keyboard grabs.

**Implementation and policy:** One trusted input-method-v2 per seat relays the focused enabled text-input-v3 context (surrounding UTF-8, content type, cause) with activate/deactivate and done serials. wlroots rejects stale serials; the compositor rejects inactive/unfocused edits and forwards preedit, commit, delete and text-input done as one batch. Keyboard grabs receive unhandled keys/modifiers/keymaps/repeat information; compositor emergency/VT/modal handling runs first, own virtual-keyboard events bypass the grab, and grabbed releases do not leak after focus loss. Candidate popup scene trees track the editor cursor rectangle, clamp/flip within the output, update on output frames and hide under lock/overview. Duplicate methods receive unavailable and sandbox clients cannot bind the manager.

**Code surface:**

- [src/input_method.c](../../src/input_method.c) — synchronize, committed, keyboard_grab, shale_input_method_update_popups
- [src/text_input.c](../../src/text_input.c) — enabled_for_focus, shale_text_input_active
- [src/input.c](../../src/input.c) — keyboard_handle_key, keyboard_handle_modifiers
- [src/output.c](../../src/output.c) — output_frame candidate popup positioning

**Evidence:** implemented; bidirectional focused IME relay, keyboard grabs and candidate popups; automated separate-client evidence.
- .wiki/evidence/wayland/WL-34.txt: PASS: meson test -C build wayland_input-method; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Separate application/IME wire clients verify Unicode surrounding context, preedit/commit/delete, stale serial rejection, duplicate unavailability, popup rectangle feedback, grabbed press/release without application duplication, focus deactivation, inactive edit rejection and clean client/compositor teardown. Remaining: interactive fcitx5/ibus toolkit sessions, popup edge/output movement visual checks, physical keyboards and IME self-injection/lock stress.

**Original audit observation:** IME server side.

**Protocol commits:**

- 37ea17a feat(input): relay input methods to focused text editors

**Specification:** subprojects/wlroots/protocol/input-method-unstable-v2.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-35 — virtual-keyboard-v1

**What:** Virtual keyboard injection.

**Why:** On-screen keyboards and permitted remote control synthesize keyboard events.

**Implementation and policy:** Admit trusted virtual keyboard devices onto their requested main or transient seat. Preserve the client keymap and route key/modifier events through that seat; advertise accurate capabilities and detach on device destruction. Main-seat shell bindings and lock routing remain enforced. Security-context clients cannot discover or bind the injection manager.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — new_virtual_keyboard
- [src/input.c](../../src/input.c) — server_new_keyboard and device removal
- [src/transient_seat.c](../../src/transient_seat.c) — shale_transient_seats_add_device
- [src/main.c](../../src/main.c) — shale_global_is_privileged

**Evidence:** implemented; client keymap and focused key delivery wire-tested.
- .wiki/evidence/wayland/WL-35.txt: PASS: meson test -C build wayland_virtual-keyboard; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Trusted injection/keymap/modifiers, sandbox denial, removal and lock routing; no ordinary-client bypass.

**Original audit observation:** wtype, on-screen keyboards, wayvnc keyboard input.

**Protocol commits:**

- ce09ad1 feat(input): admit trusted virtual keyboard devices

**Specification:** subprojects/wlroots/protocol/virtual-keyboard-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-36 — wlr-virtual-pointer

**What:** Virtual pointer injection.

**Why:** Permitted remote desktop and accessibility tools synthesize pointer input.

**Implementation and policy:** Admit trusted virtual pointer devices onto the requested main or transient seat, attach their cursor and honor the suggested output. Route relative/absolute motion, buttons, axes and frame events through normal seat policy; remove capabilities when the last device disappears. Security-context clients cannot discover or bind this injection manager.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — new_virtual_pointer
- [src/transient_seat.c](../../src/transient_seat.c) — shale_transient_seats_add_device
- [src/seat.c](../../src/seat.c) — pointer event routing
- [src/main.c](../../src/main.c) — shale_global_is_privileged

**Evidence:** implemented; trusted pointer injection wire events tested.
- .wiki/evidence/wayland/WL-36.txt: PASS: meson test -C build wayland_virtual-pointer; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Motion/absolute/buttons/axis, output mapping, teardown, sandbox denial and lock behavior.

**Original audit observation:** wayvnc, KDE Connect remote mouse, ydotool-like tools. Leaving it out was a recorded earlier decision.

**Protocol commits:**

- 626b330 feat(input): admit trusted virtual pointer devices

**Specification:** subprojects/wlroots/protocol/wlr-virtual-pointer-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-37 — keyboard-shortcuts-inhibit-v1

**What:** Keyboard shortcuts inhibition.

**Why:** VMs and remote desktops need combinations otherwise consumed by compositor bindings.

**Implementation and policy:** Activate an inhibitor only for its focused seat0 surface while ordinary input routing is active. Stop compositor binding repeat on activation, forward inhibited shortcuts to the application, deactivate on focus/modal/lock changes, and release inhibition with Ctrl+Alt+Escape until focus changes. wlroots owns inhibitor object destruction. Transient seats do not run compositor shortcuts.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_shortcuts_inhibited; shale_protocols_release_shortcuts
- [src/input.c](../../src/input.c) — keyboard shortcut admission and emergency release

**Evidence:** implemented; shortcut forwarding and emergency escape wire-tested.
- .wiki/evidence/wayland/WL-37.txt: PASS: meson test -C build wayland_shortcuts; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Active/inactive wire events, real shortcut forwarding, emergency escape, focus and destruction.

**Original audit observation:** VMs and remote desktop can't receive Super combos.

**Protocol commits:**

- fb2498d feat(input): honor focused shortcut inhibitors with emergency escape

**Specification:** subprojects/wayland-protocols/unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml

## WL-38 — idle-inhibit-v1

**What:** Idle inhibition.

**Why:** Visible video or a presentation should prevent automatic idle actions.

**Implementation and policy:** Track inhibitor destruction and logical surface/workspace visibility; update notifier and built-in idle timers together. Explicit lock overrides inhibition.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_update_idle
- [src/idle.c](../../src/idle.c) — idle_timer_cb
- [src/monitor.c](../../src/monitor.c) — shale_desktop_focus

**Evidence:** implemented; fullscreen workspace visibility and inhibitor lifetime tested.
- test/desktop_protocol_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-38.txt: PASS: meson test -C build wayland_idle; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Visible/hidden/restored surface, inhibitor destruction and fresh timer restart; physical playback/lock/DPMS still require acceptance.

**Original audit observation:** Video players can't keep the screen on.

**Protocol commits:**

- 42df02a fix(wayland): use floating workspace ownership for idle inhibition
- eeeb15b feat(wayland): honor visible surface idle inhibitors

**Specification:** subprojects/wayland-protocols/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml

## WL-39 — ext-idle-notify-v1

**What:** Idle notifications.

**Why:** External idle daemons need idle/resume events for a seat.

**Implementation and policy:** wlroots notifier receives activity; new inhibition bridge governs notifications that obey inhibitors.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_idle_notifier_v1_create
- [src/protocols.c](../../src/protocols.c) — shale_protocols_update_idle

**Evidence:** implemented; notification timeout and inhibition transitions wire-tested.
- test/desktop_protocol_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-39.txt: PASS: meson test -C build wayland_idle; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Idle/resumed wire transitions with visibility/inhibitor lifecycle; input activity and input-idle variant remain.

**Original audit observation:** swayidle and hypridle work.

**Protocol commits:**

- 201a92d test(session): record idle notification transitions

**Specification:** subprojects/wayland-protocols/staging/ext-idle-notify/ext-idle-notify-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-idle-notify/ext-idle-notify-v1.xml

## WL-40 — ext-transient-seat-v1

**What:** Temporary remote seats.

**Why:** Remote sessions may request independent temporary seats.

**Implementation and policy:** Create distinct trusted transient wlr_seat objects with independent cursors, keyboard/pointer focus, capabilities, cursor images, clipboard/primary selection and data-device drag contexts. Route virtual keyboard/pointer devices to the requested seat and output, update capabilities on hot removal, forward relative motion to that seat, and preserve seat0 monitor/window focus. Text-input enter/leave tracks each seat; shell bindings and IME service remain seat0 policy. Transient drag contexts also support attached toplevel movement using their own cursor. Lock/modal states suppress transient delivery and clear focus. Destroying the handle removes the seat, cursor, device listeners and grabs; cap concurrent trusted transient seats at 16 and deny creation while locked.

**Code surface:**

- [src/transient_seat.c](../../src/transient_seat.c) — create, shale_transient_seats_add_device, focus_changed, seat_destroyed
- [src/protocols.c](../../src/protocols.c) — virtual device seat routing, shale_protocols_relative_motion_for_seat
- [src/dnd.c](../../src/dnd.c) — shale_dnd_attach_seat, shale_dnd_scene_at_for_seat
- [src/toplevel_drag.c](../../src/toplevel_drag.c) — shale_toplevel_drag_started, per-seat drag positions
- [src/text_input.c](../../src/text_input.c) — per-seat focus synchronization

**Evidence:** implemented; independent trusted transient seats with virtual input, focus, capabilities and lifecycle evidence.
- .wiki/evidence/wayland/WL-40.txt: PASS: meson test -C build wayland_transient-seat; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test creates a new seat, injects pointer and keyboard input, checks independent capability/focus delivery with unchanged seat0 event/capability state and monitor focus, removes devices with capabilities falling to zero, then destroys the seat and observes global removal. Remaining: concurrent multi-client seats, clipboard/drag transfers on transient seats, lock/limit denial, client crash and physical output hotplug. IME service/compositor shortcuts use seat0; transient seat constraints and gesture policy remain compositor controlled.

**Original audit observation:** Remote-desktop extra seats.

**Protocol commits:**

- e0acec9 feat(input): create independent transient seats for remote input

**Specification:** subprojects/wayland-protocols/staging/ext-transient-seat/ext-transient-seat-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-transient-seat/ext-transient-seat-v1.xml

## WL-41 — wlr-foreign-toplevel-mgmt

**What:** Foreign toplevel control.

**Why:** Taskbars and window controllers list and activate/close/fullscreen windows.

**Implementation and policy:** Taskbar requests use shared maximize/minimize/fullscreen state and visible-desktop activation. Fullscreen honors a requested connected output. Publish title/app_id, activation, maximize/minimize/fullscreen and all intersecting visible outputs, refreshing on scene frames so window moves update membership. Close remains a client request, preserving unsaved-change prompts. Lock blocks state changes and exclusive layers retain focus. Rectangle requests are validated advisory hints; Shale does not animate toward taskbar rectangles. The controller global is privileged for security-context clients. Publish native and X11 parent relationships, including immediate changes and clearing when a parent handle disappears.

**Code surface:**

- [src/surface.c](../../src/surface.c) — foreign_request_*; shale_foreign_toplevel_update; foreign_toplevel_update_output
- [src/window_state.c](../../src/window_state.c) — shared window state helpers
- [src/main.c](../../src/main.c) — shale_global_is_privileged

**Evidence:** implemented; taskbar state controls, parent relationships and visible output membership with headless wire evidence.
- .wiki/evidence/wayland/WL-41.txt: PASS: meson test -C build wayland_foreign-controls wayland_foreign-parent (2/2); controller state/configure and parent changes; headless wire behavior only

**Remaining acceptance:** Wire controller test verifies maximize state/configure, minimize, activation restoration and requested-output fullscreen/exit. Security-context registry denies the controller. A second wire case verifies a mapped child publishes its parent and clears that relation immediately when detached. Remaining: multi-window metadata/destruction lifecycle, cross-output intersection pixels and taskbar application integration.

**Original audit observation:** Activate, close and fullscreen work. Maximize and minimize are refused. Output enter/leave goes stale when windows move between monitors.

**Protocol commits:**

- 4f1e2a2 fix(shell): publish foreign toplevel parent relationships
- 883d428 fix(shell): honor foreign toplevel controls and publish state

**Specification:** subprojects/wlroots/protocol/wlr-foreign-toplevel-management-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-42 — ext-foreign-toplevel-list

**What:** Read-only foreign toplevel list.

**Why:** Portals enumerate stable handles, titles and app IDs.

**Implementation and policy:** wlroots handles are maintained per managed toplevel and consumed by isolated window capture.

**Code surface:**

- [src/surface.c](../../src/surface.c) — shale_foreign_toplevel_update

**Evidence:** implemented; foreign list identification and capture source lookup wire-tested.
- test/ext_image_copy_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-42.txt: PASS: meson test -C build ext_image_copy_smoke; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Title/app_id changes, stable identity and closed/destroyed lifecycle independently of capture.

**Original audit observation:** Title and app_id, which is everything the protocol carries.

**Protocol commits:**

- 37d10b6 test(shell): record foreign toplevel list discovery

**Specification:** subprojects/wayland-protocols/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml

## WL-43 — ext-workspace-v1

**What:** Standard workspace enumeration/control.

**Why:** Panels need portable desktop names, groups and activation instead of Shale-specific IPC.

**Implementation and policy:** Publish one protocol workspace group per logical monitor, bind it to its live output, and expose desktop IDs, names, one-dimensional coordinates, active state and urgency. Defer synchronization to event-loop idle after IPC changes/output frames so clients receive coherent done batches. Commit requests create bounded unique desktop names, activate through normal desktop focus, assign through desktop migration, and remove only empty non-singleton desktops; floating windows prevent removal. Resolve queued requests by stable IDs so removed desktops cannot become stale pointers. Ignore changes while locked and deny sandbox access to this desktop controller.

**Code surface:**

- [src/workspace_protocol.c](../../src/workspace_protocol.c) — update, committed, shale_workspaces_schedule
- [src/ipc/subscribe.c](../../src/ipc/subscribe.c) — shale_ipc_emit workspace synchronization
- [src/main.c](../../src/main.c) — shale_global_is_privileged

**Evidence:** implemented; transactional workspace publication and desktop create/activate/assign/remove requests.
- .wiki/evidence/wayland/WL-43.txt: PASS: meson test -C build wayland_workspace; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test verifies initial groups/desktops, create request buffered until manager commit, published group membership, activation observed in IPC and protocol state, assignment across groups, removal event and clean teardown. Remaining: urgency/name/reorder updates, lock denial and physical hotplug/parked monitor transitions.

**Original audit observation:** Standard workspaces for waybar, ironbar and others. Shale has its own IPC/waybar path instead.

**Protocol commits:**

- aa06cbf feat(shell): publish and control desktop workspaces over wayland

**Specification:** subprojects/wayland-protocols/staging/ext-workspace/ext-workspace-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-workspace/ext-workspace-v1.xml

## WL-44 — wlr-data-control

**What:** wlroots data control.

**Why:** Clipboard history and clipboard CLI tools need selection access without focus.

**Implementation and policy:** Existing privileged manager uses seat selection requests. Security-context filtering now hides this global from sandboxed connections.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_data_control_manager_v1_create
- [src/seat.c](../../src/seat.c) — seat_request_set_selection

**Evidence:** implemented via wlroots; legacy data-control clipboard transfer and source destruction wire-tested.
- test/security_context_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-44.txt: PASS: meson test -C build wayland_wlr-clipboard; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Focused-independent clipboard/primary ownership, history replacement and sandbox registry plus bind denial.

**Original audit observation:** cliphist, wl-clipboard. Exposed to sandboxed clients.

**Protocol commits:**

- 6b8ae3c test(input): verify legacy data control clipboard transfers

**Specification:** subprojects/wlroots/protocol/wlr-data-control-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-45 — ext-data-control-v1

**What:** Standard data control.

**Why:** New clipboard tools use the standardized successor to wlr-data-control.

**Implementation and policy:** Create wlroots ext manager, route Clipboard and Primary via existing seat selection handlers; hide from security-context clients.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_init
- [src/main.c](../../src/main.c) — shale_filter_global

**Evidence:** implemented; clipboard payload tested, lifecycle acceptance open.
- test/desktop_protocol_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-45.txt: PASS: meson test -C build wayland_clipboard; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Byte-exact Clipboard/Primary payload through actual offers; sandbox denial and owner destruction.

**Original audit observation:** Newer standard version of data-control.

**Protocol commits:**

- 850aa0e feat(wayland): add ext data control clipboard support

**Specification:** subprojects/wayland-protocols/staging/ext-data-control/ext-data-control-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-data-control/ext-data-control-v1.xml

## WL-46 — security-context-v1

**What:** Security-context sandbox identity.

**Why:** Portals launch identified sandboxed connections whose desktop capabilities must be restricted.

**Implementation and policy:** wlroots assigns context identity; filter hides capture, clipboard controllers, output/gamma/layer/lock controllers and injection/service APIs. The privileged inventory also includes DRM leasing, workspace controllers and foreign-toplevel controllers; the expanded registry denial test passes.

**Code surface:**

- [src/main.c](../../src/main.c) — shale_global_is_privileged
- [src/main.c](../../src/main.c) — shale_filter_global

**Evidence:** implemented policy; all privileged desktop globals filtered from security-context clients, direct bind denial tested.
- test/security_context_client.c: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-46.txt: PASS: meson test -C build security_context_smoke; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Rebuilt client/compositor pass sandbox registry filtering and guessed ext-data-control direct-bind rejection. Unsandboxed services retain access. Audit privileged APIs and denial behavior as each new global is added.

**Original audit observation:** Only the capture globals are hidden from sandboxed (Flatpak) clients. Clipboard data-control, output management, gamma, layer-shell and session-lock stay visible.

**Protocol commits:**

- 531e3e4 test(security): audit workspace lease and taskbar global filtering
- ec0ae89 test(security-context): record rebuilt sandbox isolation evidence
- a5ba6e7 fix(wayland): isolate privileged globals from sandboxed clients

**Specification:** subprojects/wayland-protocols/staging/security-context/security-context-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/security-context/security-context-v1.xml

## WL-47 — wlr-output-management

**What:** Output configuration transactions.

**Why:** kanshi/wlr-randr need test/apply of mode, position, scale and enablement.

**Implementation and policy:** Backend test/commit applies batches; startup now publishes default-profile outputs as heads. The shared test/apply policy rejects fractional/nonfinite/below-one scale. Wire tests cover discovery, fractional failure and integer test/apply/restoration.

**Code surface:**

- [src/output_management.c](../../src/output_management.c) — commit_configuration
- [src/output.c](../../src/output.c) — shale_output_configure_many

**Evidence:** implemented; startup heads and integer scale transactions tested.
- test/contract_multimonitor.sh: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-47.txt: PASS: meson test -C build wayland_output-scale; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Real output-management test/apply scale rejection, advertised EDID selection, transactional failures and physical reconnect.

**Original audit observation:** kanshi, wlr-randr, wdisplays apply and test. Bug: bypasses the integer-scale check, so --scale 1.5 gets through.

**Protocol commits:**

- 54db369 fix(output): validate scale and publish initial management heads

**Specification:** subprojects/wlroots/protocol/wlr-output-management-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-48 — wlr-output-power-mgmt

**What:** Output power control.

**Why:** Idle daemons turn displays off and back on without moving workspaces.

**Implementation and policy:** Commit enabled state directly and retain logical monitor/desktop ownership; refresh lock cover and frames on wake.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — power_mode

**Evidence:** implemented; power feedback and monitor ownership tested.
- test/desktop_protocol_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-48.txt: PASS: meson test -C build wayland_power; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire off/on mode feedback and clean exit tested; verify no workspace migration, failure recovery, lock and physical DPMS.

**Original audit observation:** DPMS off via wlopm or swayidle. There is no built-in DPMS-off idle stage either.

**Protocol commits:**

- 7ab082b feat(wayland): control output power without migrating desktops

**Specification:** subprojects/wlroots/protocol/wlr-output-power-management-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-49 — wlr-gamma-control

**What:** Gamma ramps.

**Why:** Night-light applications adjust display gamma.

**Implementation and policy:** wlroots gamma manager and scene/output rendering path exist; restrict access for sandboxed clients.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_gamma_control_manager_v1_create
- [src/output.c](../../src/output.c) — output_frame

**Evidence:** implemented via wlroots and SceneFX; unsupported headless gamma LUT reports protocol failure, physical LUT acceptance pending.
- .wiki/evidence/wayland/WL-49.txt: PASS: meson test -C build wayland_gamma; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Ramp size/set/failure/restoration and real DRM gamma, screenshot behavior and permissions.

**Original audit observation:** wlsunset, gammastep.

**Protocol commits:**

- 241b817 test(output): verify gamma control backend failure reporting

**Specification:** subprojects/wlroots/protocol/wlr-gamma-control-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-50 — color-management-v1

**What:** Color management.

**Why:** Wide-gamut/HDR clients describe image color and negotiate output intent.

**Implementation and policy:** Advertise an explicit SDR capability set matching the pinned SceneFX renderer: parametric gamma-2.2 transfer, sRGB primaries and perceptual intent. wlroots validates descriptions and double-buffers surface state; the scene consumes that state and supplies preferred/output description feedback. Do not advertise ICC, arbitrary primaries, HDR transfer functions or extended target volumes: the current FX renderer does not implement input/output color transforms, despite its color-management build option being enabled.

**Code surface:**

- [src/main.c](../../src/main.c) — color_options, wlr_scene_set_color_manager_v1
- [subprojects/wlroots/types/scene/surface.c](../../subprojects/wlroots/types/scene/surface.c) — surface description and preferred feedback integration
- [subprojects/scenefx/types/scene/wlr_scene.c](../../subprojects/scenefx/types/scene/wlr_scene.c) — scene_entry_render SDR texture description

**Evidence:** implemented; explicit SDR color description support; HDR and ICC capabilities not advertised.
- .wiki/evidence/wayland/WL-50.txt: PASS: meson test -C build wayland_color-management; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test verifies advertised SDR capabilities, creates a ready parametric descriptor, commits it, resets it and destroys objects. Remaining: output/preferred feedback lifecycle, screenshot color comparison and explicit renderer work before enabling ICC/HDR/wide gamut. This is SDR protocol support, not HDR capability.

**Original audit observation:** HDR / wide gamut. The SceneFX renderer has no color transform support yet.

**Protocol commits:**

- e6d1e4b feat(render): expose accurate sdr color management capabilities

**Specification:** subprojects/wayland-protocols/staging/color-management/color-management-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/color-management/color-management-v1.xml

## WL-51 — tearing-control-v1

**What:** Tearing presentation hints.

**Why:** Low-latency games can request asynchronous presentation where supported.

**Implementation and policy:** wlroots double-buffers per-surface async/vsync hints. A visible fullscreen surface requesting async can use tearing when render.allow_tearing is explicitly enabled globally or through existing desktop/monitor configuration scopes. Lock and compositor modal modes force synchronized composition. DRM commits test the tearing state first and retry synchronously on rejection; nested/headless backends retain synchronized commits. Destroying the hint restores default behavior.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — tearing manager lifecycle
- [src/output.c](../../src/output.c) — wants_tearing, commit_scene
- [src/config.c](../../src/config.c) — render.allow_tearing default

**Evidence:** implemented; opt-in fullscreen asynchronous DRM commits with synchronized fallback; physical evidence pending.
- .wiki/evidence/wayland/WL-51.txt: PASS: meson test -C build wayland_tearing; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Headless client commits async then vsync, destroys the control while fullscreen with opt-in enabled and verifies clean teardown; confirms default opt-out. Remaining physical evidence: async page-flip on capable DRM, rejection fallback, VRR interaction, latency/tearing observations. Headless success does not prove a tearing flip occurred.

**Original audit observation:** Tearing page flips for games.

**Protocol commits:**

- abd548f feat(output): honor opt-in fullscreen tearing hints

**Specification:** subprojects/wayland-protocols/staging/tearing-control/tearing-control-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/tearing-control/tearing-control-v1.xml

## WL-52 — content-type-v1

**What:** Surface content-type hints.

**Why:** Apps identify video, photo and game content for presentation policy.

**Implementation and policy:** Create wlroots manager; it validates/stores double-buffered hints. Current Shale policy treats them as advisory and does not enable VRR/HDR based on them.

**Code surface:**

- [src/protocols.c](../../src/protocols.c) — shale_protocols_init
- [subprojects/wlroots/types/wlr_content_type_v1.c](../../subprojects/wlroots/types/wlr_content_type_v1.c) — surface hint state

**Evidence:** implemented; advisory content hint lifecycle tested.
- .wiki/evidence/wayland/WL-52.txt: PASS: meson test -C build wayland_content-type; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Set/replace/destroy hints and invalid enum rejection; do not claim VRR policy that is not implemented.

**Original audit observation:** Video/game hints for VRR and other policy.

**Protocol commits:**

- 3f73836 feat(wayland): accept advisory surface content type hints

**Specification:** subprojects/wayland-protocols/staging/content-type/content-type-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/content-type/content-type-v1.xml

## WL-53 — drm-lease-v1

**What:** DRM connector leasing.

**Why:** VR runtimes obtain a lease for non-desktop headset connectors.

**Implementation and policy:** Create wlroots lease devices only for actual DRM backends before backend start. Reserve non-desktop connectors for leasing instead of desktop layout. Admit valid nonempty requests containing only non-desktop outputs while unlocked; wlroots transfers DRM FDs and reissues outputs on revoke. Session lock revokes existing leases and denies new requests. Security-context clients cannot bind lease devices.

**Code surface:**

- [src/drm_lease.c](../../src/drm_lease.c) — shale_drm_lease_allowed, requested, shale_drm_lease_lock
- [src/output.c](../../src/output.c) — server_new_output non-desktop routing
- [src/session_lock.c](../../src/session_lock.c) — new_session_lock lease revocation
- [src/main.c](../../src/main.c) — shale_global_is_privileged

**Evidence:** implemented; DRM-backend non-desktop lease policy and lock revocation; hardware acceptance pending.
- .wiki/evidence/wayland/WL-53.txt: PASS: meson test -C build drm_lease; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Automated admission test covers headset, mixed desktop, locked, empty and invalid requests. Remaining required physical acceptance: VR headset lease FD, revocation, competing requests and hot-unplug; no claim of hardware certification.

**Original audit observation:** VR headsets.

**Protocol commits:**

- b6b9542 feat(output): lease non-desktop drm connectors to trusted clients

**Specification:** subprojects/wayland-protocols/staging/drm-lease/drm-lease-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/drm-lease/drm-lease-v1.xml

## WL-54 — wlr-screencopy

**What:** Legacy screencopy.

**Why:** grim, recording tools and older portals capture outputs.

**Implementation and policy:** wlroots manager captures composed outputs; lock covers provide black output frames.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_screencopy_manager_v1_create
- [src/session_lock.c](../../src/session_lock.c) — lock covers

**Evidence:** implemented; sustained composed frame capture through idle gaps wire-tested.
- test/screencopy_smoke.sh: test source; execution evidence, when available, is recorded separately
- test/session_lock_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-54.txt: PASS: meson test -C build screencopy_smoke; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** SHM/DMA-BUF, damage/cursor/scale/transform and real recording; capture stays protected through lock/hotplug.

**Original audit observation:** grim, wf-recorder, older portal backends.

**Protocol commits:**

- d1a9f94 test(capture): record sustained screencopy evidence

**Specification:** subprojects/wlroots/protocol/wlr-screencopy-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-55 — ext-image-copy-capture (output)

**What:** Modern output capture.

**Why:** New portals use image-copy sessions and output capture sources.

**Implementation and policy:** wlroots output source manager plus image-copy manager, with security filtering.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_ext_output_image_capture_source_manager_v1_create

**Evidence:** implemented via wlroots and SceneFX; composed output source and SHM frame capture wire-tested.
- test/ext_image_copy_smoke.sh: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-55.txt: PASS: meson test -C build ext_output_image_copy_smoke; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Multi-frame output capture, cursor, damage, resize/teardown, SHM/DMA-BUF and lock.

**Original audit observation:** Modern capture path.

**Protocol commits:**

- f0a8ec5 test(capture): verify image copy from composed output sources

**Specification:** subprojects/wayland-protocols/staging/ext-image-capture-source/ext-image-capture-source-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-image-capture-source/ext-image-capture-source-v1.xml

**Specification:** subprojects/wayland-protocols/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml

## WL-56 — ext-image-copy-capture (toplevel)

**What:** Modern window capture.

**Why:** Screen sharing needs isolated selected-window capture without exposing neighbors.

**Implementation and policy:** Private scene per toplevel; source requests bind to list handles; lock revokes sessions and unlock recreates sources.

**Code surface:**

- [src/main.c](../../src/main.c) — handle_ext_foreign_toplevel_image_capture_source_request
- [src/surface.c](../../src/surface.c) — toplevel_capture_create

**Evidence:** implemented; isolated toplevel SHM capture with exact content dimensions wire-tested.
- test/ext_image_copy_client.c: test source; execution evidence, when available, is recorded separately
- test/session_lock_contract.py: test source; execution evidence, when available, is recorded separately
- .wiki/evidence/wayland/WL-56.txt: PASS: meson test -C build ext_image_copy_smoke; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Pixel isolation, hidden/obscured window, resize/close, fences and capture revocation; real PipeWire/OBS remains.

**Original audit observation:** Per-window capture via isolated scenes; revoked while locked.

**Protocol commits:**

- 4de0ca9 test(capture): record isolated toplevel image copy evidence

**Specification:** subprojects/wayland-protocols/staging/ext-image-capture-source/ext-image-capture-source-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-image-capture-source/ext-image-capture-source-v1.xml

**Specification:** subprojects/wayland-protocols/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml — https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml

## WL-57 — wlr-export-dmabuf

**What:** Legacy DMA-BUF export capture.

**Why:** Older wlrobs clients consume exported output DMA-BUF frames.

**Implementation and policy:** Trusted-session wlroots output export locks composition and optionally software cursors, schedules a new frame, exports actual committed DMA-BUF plane FDs and timestamps, and returns protocol cancellation if a backend cannot export. It never reuses an old front buffer. The security-context global filter denies sandbox access, and session-lock composition covers the newly exported output.

**Code surface:**

- [src/main.c](../../src/main.c) — wlr_export_dmabuf_manager_v1_create, shale_global_is_privileged
- [src/session_lock.c](../../src/session_lock.c) — shale_session_lock_restack
- [subprojects/wlroots/types/wlr_export_dmabuf_v1.c](../../subprojects/wlroots/types/wlr_export_dmabuf_v1.c) — manager_handle_capture_output, frame_output_handle_commit

**Evidence:** implemented; trusted output DMA-BUF export with backend cancellation and FD lifecycle evidence.
- .wiki/evidence/wayland/WL-57.txt: PASS: meson test -C build wayland_export-dmabuf; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Wire test checks frame termination, valid dimensions/format/plane indices/FDs/timestamp when ready, valid backend cancellation otherwise, and closes every received FD. Remaining: physical capture pixels, hot-unplug and capture across lock acknowledgement; unsupported backend cancellation is not evidence of successful DMA-BUF export.

**Original audit observation:** Only older OBS wlrobs needs it.

**Protocol commits:**

- 1aa6078 feat(capture): export composed output dma-buf frames

**Specification:** subprojects/wlroots/protocol/wlr-export-dmabuf-unstable-v1.xml — https://gitlab.freedesktop.org/wlroots/wlr-protocols

## WL-58 — xdg-desktop-portal (config)

**What:** Desktop portal session integration.

**Why:** File pickers, screen sharing and other desktop services depend on session identity and activation environment.

**Implementation and policy:** Install a Wayland session desktop entry, relocatable shale-session launcher, backend-selection portals.conf and per-desktop wlr capture configuration. The launcher sets Shale/Wayland identity, adds install-prefix XDG search paths, clears stale displays and creates a D-Bus session when absent. After creating its display socket, Shale imports display/session variables before autostart; Xwayland display creation also imports updates. Import is explicitly gated to the packaged session launcher, with a D-Bus-only fallback for non-systemd systems, so nested sessions do not overwrite their enclosing desktop environment. Runtime portal/PipeWire services remain distribution dependencies.

**Code surface:**

- [contrib/shale-session.in](../../contrib/shale-session.in) — packaged Wayland session launcher
- [contrib/wayland-sessions/shale.desktop.in](../../contrib/wayland-sessions/shale.desktop.in) — display-manager session entry
- [src/session_environment.c](../../src/session_environment.c) — shale_session_import_environment
- [meson.build](../../meson.build) — session and portal install rules
- [.wiki/reference/session-integration.md](../../.wiki/reference/session-integration.md) — runtime services, behavior and acceptance instructions

**Evidence:** implemented; installed session/portal integration with isolated package and environment-import evidence.
- .wiki/evidence/wayland/WL-58.txt: PASS: meson test -C build session_packaging; automated headless behavior only, see remaining acceptance

**Remaining acceptance:** Staged-package test verifies installed artifacts, launcher argument/environment handling, nested-session import gating, D-Bus/systemd import arguments and non-systemd fallback through a local stub. Remaining external-service acceptance: fresh packaged login, real portal parenting, PipeWire/OBS/browser screen sharing and chooser UI. No real session bus was changed by the automated test.

**Original audit observation:** Portal configs are shipped in contrib/ but not installed. Real OBS, PipeWire and DMA-BUF use is unproven.

**Protocol commits:**

- bfdb13c feat(session): install portal configuration and wayland login entry

**Specification:** https://github.com/flatpak/xdg-desktop-portal

**Specification:** https://flatpak.github.io/xdg-desktop-portal/docs/system-integration.html

**Specification:** https://github.com/emersion/xdg-desktop-portal-wlr
