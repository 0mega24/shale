# Idle GPU investigation, 2026-10-16

The new session still used about 40% of the i915 render engine while the
Graphics dashboard was open. Live `shalec query --perf` deltas showed about
60 frame events, 75 blur-cache hits and 44 misses per second. A privileged
read-only GDB trace identified repeated Ghostty buffer commits with damage
covering its entire 1908×1148 surface. These commits invalidate the live shell
blur above the terminal. The shell itself also submits whole-window damage.
The earlier static-backdrop benchmark did not model this workload.

A GPU min/max-alpha reduction prototype was tested and discarded because its
cost exceeded its savings. No alpha-reduction code remains in SceneFX; a fresh
application of the complete wrap patch series reproduces the compiled sources.

The applied fix is in the user's Quickshell configuration:

- Put dashboard content on a separate bounded overlay with blur disabled.
- Put its backdrop on a bounded layer surface, retaining live blur and the
  existing background shape and animation.
- Restrict the main shell's allocated height to its visible content when the
  optional full-screen frame is disabled. Keep screen-sized layout coordinates.
- Use a separate unblurred input surface to retain outside-click dismissal.
- Keep keyboard handling on the existing shell surface and bound dashboard
  content to the animated drawer dimensions.

`quickshell-gpu.patch` records the changes relative to `/data/omega24/.config`.
Quickshell loaded the changes live; Shale's rules were reloaded with SIGUSR1.
A compositor restart is not required for these configuration changes.

An isolated GLES headless compositor ran the actual shell modules at
1920×1200, with the Graphics tab open and default graph animations unchanged.
The same process measured 30.3% render-engine utilization before the change and
10.1% after, at about 57 FPS in both cases, using deduplicated DRM fdinfo engine
counters over four-second windows. This is an isolated comparison, not a live
session measurement. Dashboard tabs 0–4 and switching back to Controls loaded
successfully; screenshots were inspected for layout and clipping.

The live session auto-locked during investigation. Post-change live-session
GPU validation remains pending user unlock. Measurements made while locked
are not evidence of dashboard improvement.

Both blur pixel-comparison tests passed. Their shell fixture now includes
translucent borders, an opaque card and a single barely visible alpha pixel.
The optional benchmark now updates the terminal backdrop as well as the shell;
it measured 2.11 GPU ms/frame cached versus 2.57 uncached over 120 updates.
