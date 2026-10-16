# User-reported bugs — 2026-10-15

Reported during daily use. Source fixes and automated regressions are implemented
below; physical-session acceptance is still pending.

- **Steam window effects:** Steam does not get rounded corners and other
  expected window styling. Confirm which effects are missing and investigate
  how Steam's windows interact with the current decoration/effect policy.
- **Floating window cannot move to another workspace:** With the current
  configuration, `Super+Shift+3` moves a BSP-tiled window to workspace 3 as
  expected. After making that window floating, the same binding no longer
  moves it. Reproduce the tiled-to-floating transition and investigate
  workspace-move handling for floating windows.
- **Workspace does not follow window focus:** Changing window focus does not
  make the workspace follow the focused window. Reproduce the focus change
  and check workspace activation and reported workspace state.
- **Quickshell workspace selection:** The Quickshell workspace integration
  does not allow jumping to a specific workspace. Reproduce selecting a
  workspace and check the integration's command and destination handling.

## Repair and verification

- **Steam effects:** The X11 no-border hint also disabled default rounding and
  shadows. Keep borders disabled while honoring configured effects. The tree
  unit test models a Steam-class X11 surface with that hint and checks actual
  scene-buffer clipping, shadow creation, fullscreen suppression and overrides.
- **Floating transfers:** The transfer function rejected nodes outside the BSP
  tree. Transfer floating-entry ownership directly and preserve floating state;
  translate/clamp geometry across monitors. Cover both same-monitor visibility
  and cross-monitor geometry in the tree unit, and the original tiled-to-floating
  transition plus IPC transfer event source IDs in the headless contract.
- **Workspace follows focus:** Activate the owning desktop for both managed
  window paths and publish focus changes from the common focus function, including
  non-IPC callers. The headless contract focuses tiled and floating windows on an
  inactive desktop and checks activation, visibility and subscription events.
  Reports now also account for floating occupancy and urgency.
- **Quickshell selection:** The installed integration sends
  `desktop MONITOR/WORKSPACE -f`. The parser discarded that command target when
  no selector followed `-f`. Inherit the target for focus/activate actions, and
  retain explicit post-flag overrides. Parser units and the real IPC contract
  cover this command form. No Quickshell config change is required.

Automated checks: unit suite, main headless contract and multi-monitor contract.
The Steam application itself and physical bar clicks still need verification
with the rebuilt compositor running in the user's desktop session.

### Quickshell window picker follow-up

The window picker uses foreign-toplevel activation while its layer panel can
still hold exclusive keyboard focus. Closing the QML drawer and requesting
activation can reach Shale before the panel's keyboard-interactivity commit.
The activation was discarded, then layer focus restoration returned to the old
window. The existing IPC-only regression did not exercise this protocol order.

Remember the latest accepted activation on the exclusive layer and apply it
when that layer releases keyboard focus. This activates the target's workspace
and restores keyboard focus there. Unmapping the target clears the queued
reference through the existing layer/toplevel cleanup path. Session lock checks
remain in effect.

The `wayland_foreign-controls` wire test reproduced the failure before this fix.
It now tests both tiled and floating targets on inactive desktops, retains
exclusive panel focus until release, and checks target visibility, focus and
workspace activation afterward. `wayland_layer-focus` also verifies ordinary
exclusive-layer behavior.

Follow-up verification: all 18 unit tests and the main headless contract passed,
as did `wayland_foreign-controls`, `wayland_layer-focus` and
`wayland_activation`. The optional `wayland_urgency` check could not run because
the system Python lacks Pillow. The first parallel integration run also hit
setup/timing failures; the final sequential run passed. The active desktop
process still holds the older executable and needs a session restart before
physical picker acceptance.
