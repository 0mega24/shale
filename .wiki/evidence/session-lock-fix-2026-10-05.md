# Session-lock remediation evidence — 2026-10-05

[Master record](../MASTER.md#td-01--enforce-a-fail-closed-session-lock-boundary)
owns TD-01 status. These results apply to the current uncommitted remediation
over baseline `4da24f3`, using the existing Meson dependency build.

## Implemented boundary

- Locked state survives locker disconnect. Only the explicit protocol unlock
  restores desktop focus/input and window capture; a replacement locker can
  recover the orphaned lock.
- Every enabled output gets an opaque compositor-owned cover. Acknowledgment
  waits for successful presentation on every enabled output. Stale and failed
  presentation events do not count. Output geometry, enable/disable and new
  outputs update coverage, including while the locker is absent.
- Keyboard bindings, repeat/chord timers, desktop activation, layer keyboard
  focus and interactive movement are suppressed; active modes, grabs and touch
  contacts are canceled. Pointer hit-testing is restricted to the lock tree.
  Keyboard/pointer/touch target lock surfaces; tablet input is deliberately
  suspended throughout the lock. VT switching remains available.
- Private XDG window capture scenes are destroyed at lock entry, stopping
  already-bound sessions. New window capture sources are refused while locked.
  Output capture sees the compositor cover or lock UI. Unlock recreates window
  capture scenes; old stopped sessions must be recreated by their clients.
- Lock-surface configure requests are sent only when dimensions change, avoiding
  the old configure-on-every-commit loop. Unmapping clears lock keyboard focus.

## Validation

`meson compile -C build`: passed, including production compositor and clients.

`WLR_RENDERER_FORCE_SOFTWARE=1 meson test -C build --suite unit --suite contract
--print-errorlogs`: **18/19 passed: 9/9 unit, 9/10 contract**. The existing main
contract still expects repeat delay `600` while the source default is `0`
(TD-09). No change to that policy was made in this fix.

After the final focus-cleanup and sustained-capture assertions,
`WLR_RENDERER_FORCE_SOFTWARE=1 meson test -C build session_lock
session_lock_contract --print-errorlogs`: **2/2 passed**.

- [Lifecycle unit fixture](../../test/test_session_lock.c): simulated presentation
  ordering, cover geometry/rotation/scale, orphaned lock/new output, recovery,
  real keyboard dispatch suppressing a binding, modal/focus guard and input
  restoration. It does not render pixels or model real KMS presentation.
- [Binding tests](../../test/test_bindings.c): scheduled repeat stops when locked;
  direct bindings and an interrupted chord cannot execute.
- [Real protocol contract](../../test/session_lock_contract.py): two headless
  outputs and production SceneFX software GLES; nonblack desktop baseline,
  unmapped-lock black pixel assertions, duplicate-lock rejection, scale/rotation,
  disable/re-enable, locker crash, sustained black output capture across those
  changes, existing window capture stopped/new sources refused, mapped recovery,
  explicit unlock/capture restoration and clean compositor exit while locked.
  [Locker client](../../test/session_lock_client.c) uses ext-session-lock-v1.

The tests require ordinary local Wayland peer credentials and renderer device
access. The restricted sandbox denies those operations; the successful runs
used approved execution outside that sandbox with software GLES. Initial
restricted renderer/client failures are environment setup failures, not passing
evidence. Raw Meson logs include inherited environment; they are not archived.

## Still required before closing TD-01

Real swaylock/hyprlock; physical keyboard/pointer/touch/tablet and existing drag
transitions; foreign activation and keyboard-interactive layers during a lock;
DRM hotplug/modeset/VT resume; DMA-BUF/portal/OBS capture and in-flight capture at
lock entry; sanitizer/fault-injection checks. The headless contract exercises
disable/re-enable, while the unit fixture models addition of a new output;
neither is physical monitor hotplug evidence. Hardware release acceptance is
still open. The broader P1/P2 backlog remains in the master record.
