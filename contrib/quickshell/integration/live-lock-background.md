# Live blurred desktop behind the lock screen

Implementation handoff, 2026-10-15. This is a design proposal, not an implemented feature. The current blurred screenshot locker should keep working until the live path is complete and tested.

## Desired behavior

Each monitor shows its current windows updating behind a strong, full-screen blur and dim tint, with the existing Quickshell clock and password controls above it. Keyboard, pointer, touch, tablet, and shortcuts remain locked. Successful PAM authentication remains the only normal unlock path.

## Why this needs compositor work

The session lock uses `ext-session-lock-v1`, not a layer-shell overlay. The protocol requires ordinary desktop content to be hidden while locked. Shale currently creates opaque per-output covers and restricts window capture during locking. Making the QML background transparent would expose the cover, not live windows. Repeatedly running `grim` after locking would capture the presented lock output rather than provide an independent desktop feed; feeding that back into the locker would also cause visual recursion.

The proposed approach is an explicit, privileged stream of **already blurred desktop imagery** from Shale to the active locker. The desktop stays hidden on the physical output, and the locker draws the supplied imagery as part of its lock surface. This is a custom extension requiring review against the lock protocol; it is not functionality supplied by that protocol.

Reference: https://wayland.app/protocols/ext-session-lock-v1

## Existing code to inspect

Shale repository: `~/projects/shale` (physical path on this machine: `/data/omega24/projects/shale`).

- `src/session_lock.c`: `new_session_lock`, `shale_session_lock_output_update`, `shale_session_lock_restack`, `session_lock_destroy`, and lock acknowledgement after presentation. These establish the cover, input policy, and crash behavior that must be preserved.
- `src/output.c`: output rendering, scheduling, and presentation acknowledgement.
- `src/fx.c`: existing SceneFX blur integration. Investigate whether it can render a separate desktop subtree into an offscreen target; do not assume the current layer blur helpers provide this API.
- `src/main.c`: screencopy/image-capture manager setup and capture-source request policy.
- `src/surface.c`: `shale_toplevel_capture_set_locked`; retain existing restrictions for ordinary capture clients.
- `src/shale.h`, `src/meson.build`: state declarations and any new renderer/protocol files.

Quickshell workspace: `~/.config/quickshell`.

- `scripts/shellctl`: lock, suspend, and preview entry points.
- `scripts/lock-session`: temporary-directory lifetime and current `grim`/ImageMagick capture helper.
- `lock/LockBackdrop.qml`: bounded per-output snapshot capture before acquiring the lock.
- `lock/shell.qml`: `WlSessionLock`, secure acknowledgement, PAM startup, and suspend sequencing.
- `lock/LockSurface.qml`: background images, dimming, clock, and password form.
- `lock/LockContext.qml`: existing PAM authentication; no changes needed for the background itself.
- `lock/qmldir`: keep new QML types local to the lock configuration root. Cross-root QML imports previously caused `qs-blackhole` startup failures.

## Proposed Shale implementation

1. Add a capability-gated, opt-in lock-background feature, disabled by default. Define the frame transport and authentication before changing rendering.
2. Render the visible desktop for each output into a separate offscreen target, excluding lock surfaces, lock covers, cursors, and other outputs. Define which shell layers are included; exclude notifications and authentication dialogs by default. Ordinary client content must never become directly visible on the physical output while locked.
3. Downsample and apply an enforced blur in the compositor before exporting a frame. Keep the final frame fully opaque and cover the entire output, including edges. The locker can add its dim tint, but cannot request an unblurred feed. Blur strength is a visual/privacy preference, not a guarantee that sensitive content cannot be inferred.
4. Continue frame callbacks for included visible clients as needed so videos and animated windows actually update. Prefer damage-driven updates with a modest frame-rate cap, initially around 10–15 fps, rather than rendering continuously at display refresh rate.
5. Export only the filtered frames through a narrowly scoped custom Wayland interface. Bind authorization to the exact `wl_client` holding the accepted session lock, not an application name, PID alone, or a world-readable IPC path. Deny requests before lock acceptance; release streams on unlock, client death, output removal, and compositor shutdown. Do not relax ordinary screencopy or toplevel-capture policy.
6. Define per-output identity, dimensions, scale/transform, pixel format, buffer ownership/release, damage, frame pacing, and error/disconnect behavior. Prototype with bounded shared-memory buffers if simpler; evaluate DMA-BUF only after the behavior is correct. Never queue unbounded frames or wait on the locker from the compositor render loop.
7. Retain opaque lock covers throughout setup, transport failures, renderer resets, missing outputs, and locker crashes. Preserve the existing rule that lock acknowledgement follows presentation of a covered frame on every enabled output. The live feed must not delay or become a prerequisite for securing the session.

Do not implement this by removing the opaque covers, disabling session-lock input restrictions, allowing arbitrary clients to capture the hidden desktop, or replacing the session lock with an ordinary overlay window.

## Proposed Quickshell implementation

The custom Wayland stream needs a client implementation. QML `Image` cannot consume an arbitrary Wayland buffer stream by itself. Plan for a small Qt/Quickshell C++ plugin or a supported upstream integration that exposes capability/state and a per-output video item. Check the installed Quickshell and Qt APIs before selecting the import path and build method.

- Add a persisted background mode, such as `snapshot` or `live`, with the current snapshot behavior as the fallback. These names and settings are proposals, not existing commands.
- Acquire the real session lock independently of live-feed availability. After acceptance, request the authorized stream for each output and show it inside that output's lock surface. Keep an opaque wallpaper/snapshot visible until a valid filtered frame arrives; switch without a transparent or sharp-frame flash.
- Keep all clock/password controls above the video item. Keep the overall lock surface opaque; full-screen imagery does not need rounded corners or panel blur rules.
- Fall back on unsupported compositors, missing plugins, stream loss, invalid buffers, output changes, or renderer failures. Preserve password entry/focus and ongoing authentication when the background changes.
- Keep existing PAM behavior and suspend-after-`secure` sequencing. Do not restart the locker or temporarily unlock to change background modes.
- Adapt preview deliberately: an ordinary preview window is not the active session-lock client and must not gain the privileged feed. Use synthetic frames or explicitly authorized unlocked capture for development previews, and label this distinction.
- Preserve temporary screenshot cleanup while the snapshot path remains supported. Avoid continuous image-file writes for the live mode.

## Suggested order of work

1. Validate offscreen desktop rendering and GPU blur in an isolated/nested Shale instance, without changing lock policy.
2. Implement and test the private transport with synthetic frames and authorization checks.
3. Add the Qt client/video item and test buffer lifecycle and fallback with synthetic frames.
4. Connect the real filtered desktop source and test complete lock/unlock flows in a disposable session.
5. Enable the mode on the main desktop only after failure and input-isolation tests pass. Keep snapshot mode available.

## Acceptance tests

- A video or moving test window continues updating behind the blur on each monitor; the locker itself never appears recursively in the feed.
- No sharp desktop frame or uncovered edge appears during lock acquisition, unlock, suspend/resume, output hotplug, resolution/scale/rotation changes, or background failure.
- Test extended and mirrored outputs, mixed scaling, and monitors at negative desktop coordinates. Each surface gets the correct output's content.
- Successful and failed PAM attempts, Escape/cancel, repeated lock requests, and lock-before-suspend retain their existing behavior.
- Keyboard shortcuts, pointer input, touch, tablet, drag-and-drop, and injected/virtual input cannot reach ordinary windows while locked.
- A separate client cannot obtain the privileged stream, including one spoofing the locker app name or reusing an old stream after unlock. Ordinary capture paths never reveal the hidden desktop.
- Kill the locker, disconnect its feed, stop producing frames, and simulate buffer allocation/render failures: the session stays locked with an opaque fallback. Never use the main desktop session for initial crash testing.
- Newly attached outputs are covered immediately, before their feed is ready. Lock acknowledgement still follows covered presentation on every enabled output.
- Measure CPU/GPU load, memory, and idle damage behavior. Verify bounded buffers and no leftover screenshots, descriptors, or streams after unlock.

## Current limitations and scope

No live compositor feed or Qt plugin has been implemented. This Quickshell workspace can be edited, but Shale source is outside its writable area. Resume implementation from the Shale repository with the relevant workspace access. Renderer/protocol changes require a rebuilt compositor and testing in a separate session; a Quickshell reload alone cannot enable the feature.
