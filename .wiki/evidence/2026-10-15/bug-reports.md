# User-reported bugs — 2026-10-15

Reported during daily use; reproduction and fixes are pending.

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
