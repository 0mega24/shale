# Effects and desktop integration audit

Audited the working tree on 2026-11-03, including its existing uncommitted
SceneFX migration. The audit now includes measured surface damage, repeated
renderer benchmarks, and a direct isolated comparison with installed SwayFX
0.6 (based on Sway 1.12.0). These workloads do not establish an interactive
desktop performance score.

## Costs found and changes made

* `src/surface.c`: every effects refresh restored native content geometry and
  reapplied cropping, even for unchanged buffers. Source/destination setters
  damage the entire buffer when values change. A per-buffer transform cache
  now skips unchanged work, invalidated by client commits. This also avoids
  recropping unchanged siblings after a child commit. The tree test observes
  actual scene damage and checks that repeated refreshes produce none.
* `src/scene_effects.c`: a fully contained buffer no longer gets an explicit
  source crop. Its native source representation remains intact. Corner
  selection still excludes internal subsurface seams.
* `src/fx.c`: opacity used to multiply blur strength. SceneFX's
  `fx_render_pass_add_blur()` reruns its kernel whenever strength is below
  one, even for xray blur. Window opacity now fades blur alpha independently
  of configured kernel strength. This changes the fade's appearance from a
  shrinking kernel to a fading blurred result.
* `src/scratchpad.c`: a newly mapped scratchpad used a hide animation, exposing
  its initial content before hiding. It now starts disabled; a pending toggle
  shows and focuses it directly. Existing entries get their destination box
  before the show animation captures it. Refocusing an already shown entry
  no longer restarts its show animation.
* `contrib/quickshell/services/Shale.qml`: mirror outputs have null monitor
  IDs; attempting `id.slice()` broke report parsing. Skip those IDs. Added
  array-based helpers for overview modes and window focus/close actions.

## Significant costs still present

1. **Client commits can still damage whole translucent windows.** The wlroots
   scene-surface helper sets buffer opacity to client alpha on commit; Shale's
   listener subsequently restores client alpha times compositor opacity.
   At compositor opacity below one these two public setters invalidate the
   whole buffer. The current blur render fixture's terminal case calls
   Shale's opacity wrapper directly, so its small-damage result does not
   establish efficient real client commits. An upstream independent opacity
   multiplier, or a Shale-owned scene-surface implementation, is needed to
   eliminate this reset without bypassing damage bookkeeping.
2. **CSD crops and animated scaling are overwritten by the scene helper on
   commits.** The transform cache prevents redundant refreshes, but cannot
   prevent the helper restoring native geometry first. A shared window clip
   and transform in the renderer would avoid these source/destination flips.
3. **Content synchronization searches the surface hierarchy for each scene
   buffer.** This is quadratic in the number of surfaces. Each child commit
   also revisits the whole toplevel. Map buffers to their surface offsets and
   update only affected branches before optimizing individual config lookups.
4. **Live blur costs more than cached wallpaper blur.** `blur.xray=false`
   samples intervening windows. Xray changes those visuals. Even with xray,
   `blur.strength=7` recomputes blur; full/default strength (`10` or `-1`)
   permits reuse. Tune global passes/radius to change cached kernel size.
   These settings are tradeoffs, not equivalent-quality benchmark results.
5. **Large transparent shell surfaces still have large damage footprints.**
   Shale sizes layer blur to the layer surface rectangle. A transparency mask
   controls visible blur, but does not promise a smaller kernel workload.
   Keep frequently updating widgets on bounded native surfaces. The existing
   detached dashboard follows this approach; measure the remaining drawers,
   notifications and shell shadows separately.
6. **Scratchpad pending requests are FIFO, not launch-identity matched.**
   Concurrent scratch launches can consume the wrong profile. Profile-specific
   app IDs or activation tokens are needed for reliable matching. The changes
   above fix initial visibility/order, not all resize and interruption cases.

## Existing features and integration gaps

Expose, workspace miniatures, activities and a window switcher are implemented
in `src/overview.c`, with layout/configuration in `src/overview_layout.c` and
`overview.*`. The reference bindings use Super+Tab for the default
overview. Try:

```sh
shalec overview toggle --mode expose
shalec overview toggle --mode workspaces
shalec overview toggle --mode activities
shalec overview toggle --mode switch
```

The bundled shell can call `Shale.overview("workspaces")`,
`Shale.overview("expose", "current-desktop", "grid")`,
`Shale.closeOverview()`, `Shale.focusWindow(id)` and `Shale.closeWindow(id)`.
This exposes actions, not a new custom overview UI. For custom layouts,
`query -T`, `query --windows`, monitor JSON and subscriptions supply metadata;
foreign-toplevel image capture supplies individual window content.

There is no workspace image-capture source or shell-facing retained workspace
thumbnail API. A shell must compose window captures itself, including stacking,
geometry, scaling and wallpaper, or invoke the native workspace overview.
Scratchpads are absent from `query --windows` because they have no managed
node; external switchers cannot enumerate them through that query. Activities
also lacks keyboard navigation of its workspace strip. These are integration
gaps despite the native overview implementations.

## Measured surface damage

`test/test_effects_damage.c` drives the real wlroots scene-surface helper and
Shale's root/per-buffer effects listeners. It uses synthetic protocol-free
surfaces and an output damage ring, so it isolates damage bookkeeping without
requiring GPU rendering. The input damage is an 8×16 cursor rectangle in a
1000×700 window. Each case runs 200 commits.

| Window configuration | Damaged pixels per commit | Multiple of input damage |
| --- | ---: | ---: |
| Opacity 1, no CSD margin | 128 | 1× |
| Opacity 0.8, no CSD margin | 700,000 | 5,469× |
| Opacity 1, 8px CSD margin | 741,248 | 5,791× |
| Opacity 0.8, 8px CSD margin | 741,248 | 5,791× |

All cases finish with the correct opacity, source crop and destination size.
Repeated unchanged refreshes produce **zero** additional damage. CSD damage
exceeds the visible window because native bounds are temporarily restored.
This is damage amplification before the renderer adds blur padding; it is not
an equivalent multiplier of GPU time.

## Measured renderer workload

The optimized `test_blur_render` fixture now reports CPU thread time, DRM
render-engine busy time, output damage and asynchronous scene latency. Median
of three serial runs, 120 frames per case after eight warm-up frames, at
1920×1080 on Intel Raptor Lake-P Iris Xe (8086:a7a1):

| Shell workload | CPU ms/frame | GPU busy ms/frame | Output damaged |
| --- | ---: | ---: | ---: |
| Blur off, full update | 0.804 | 0.812 | 100% |
| Live blur, full update | 0.892 | 1.562 | 100% |
| Full-strength xray, full update | 0.743 | 0.895 | 100% |
| Strength-7 xray, full update | 0.941 | 1.545 | 100% |
| Blur off, local update | 0.526 | 0.302 | 0.006% |
| Live blur, local update | 0.600 | 0.469 | 1.426% |
| Full-strength xray, local update | 0.510 | 0.362 | 0.006% |

Raw runs and metadata: [performance-results.json](performance-results.json).
The workload is a CPU-backed RGBA shell buffer over a static backdrop, with a
transparency mask and one active shell blur. It includes buffer upload cost;
it is not Qt/Quickshell rendering. One readback at each batch end synchronizes
GPU work and is included in timing. GPU clocks and other desktop activity are
uncontrolled. Noise is disabled to make pixel comparisons reproducible.

Local damage reduces live-blur GPU busy time by about 3.3× in this workload.
Full-strength xray is about 1.7× cheaper than strength-7 xray for full updates,
because the latter reruns the kernel. Those blur settings sample different
content or use different kernels; they are not equal-quality alternatives.
Scene latency includes queuing in an unpaced render loop and is **not** display
presentation latency. A missing GPU counter is reported as unavailable.

## Direct Shale–SwayFX workload

`test/performance_compare.py` runs fresh, isolated compositor instances
serially. It uses the same SHM client, 1920×1080 output at 60 Hz/scale 1,
three blur passes, radius five, zero noise, no borders, corners, shadows or
startup animations, and matched compositor opacity. The native client buffer
has alpha 128/255 and declares no opaque region. It repeatedly damages either
8×16 pixels or the complete buffer; pixels remain constant, so this measures
commit/render work rather than application drawing or scrolling.

Both window rectangles are checked. Twelve callback-paced warm-up frames and
one second of idle precede each 120-frame measurement. Three repetitions
alternate compositor order. CPU time comes from process ticks (10ms sampling
resolution); GPU time comes from that compositor's DRM render-engine counters,
deduplicated by device/client. The 50ms final drain is excluded from FPS, but
included in process/GPU counter deltas. Idle CPU is a separate one-second
sample and can include periodic housekeeping. No actual user compositor is
reconfigured or sampled.

Median CPU / GPU busy time in ms per callback-paced frame:

| Configuration | Shale CPU | SwayFX CPU | Shale GPU | SwayFX GPU |
| --- | ---: | ---: | ---: | ---: |
| Blur off, opacity 1, local damage | 1.000 | 0.750 | 0.138 | 0.136 |
| Configured live blur, opacity 1, local damage | 1.333 | 0.833 | 0.505 | 0.138 |
| Configured live blur, opacity 0.8, local damage | 1.250 | 0.833 | 3.775 | 3.830 |
| Xray, opacity 1, local damage | 1.167 | 0.833 | 0.137 | 0.138 |
| Xray, opacity 0.8, local damage | 1.167 | 1.083 | 1.392 | 3.891 |
| Configured live blur, opacity 0.8, full damage | 3.417 | 3.083 | 4.601 | 3.570 |

All cases ran near 60 callback frames/sec (59.5–61.4 across individual runs).
Median idle process CPU was zero in every case at 10ms tick resolution; this
is not evidence of literally zero work. The full-damage cases are substantially
more expensive than local damage. Shale also uses more CPU in the no-blur
baseline, so the CPU gap is not entirely blur-kernel work.

**The live-blur gap is a policy difference, not an equal-algorithm test.**
SwayFX 0.6's `could_container_overlap()` rejects automatic optimization for
floating or animating containers; otherwise `output_configure_scene()` uses
its background blur cache even with `blur_xray` disabled. Shale's
`shale_fx_blur_toplevel_update_box()` uses the configured xray flag directly.
Thus the single static tiled window gets background reuse in SwayFX but
repeated live blur in Shale. This explains why the 3.7× GPU gap at opacity one
vanishes with explicit xray. SwayFX also passes container opacity as blur
strength, which forces a kernel recomputation below one, unlike Shale's new
independent blur-alpha fade. Source:
[SwayFX 0.6 output configuration](https://github.com/wlrfx/swayfx/blob/0.6/sway/desktop/output.c).

The installed SwayFX package is `0.6-2`, using `scenefx0.5 0.5-1` and
`wlroots0.20 0.20.2-1`. Shale uses its pinned upstream SceneFX fallback and the
same wlroots package. These are different SceneFX builds, not an isolated
comparison of compositor glue against one identical renderer. Mesa is
`mesa-git 27.0.0_devel.232438.f7dd61f78f8-1`. Other desktop activity and GPU
frequency remain uncontrolled; no universal speedup claim follows from this
small workload.

Raw measurements: [performance-comparison.json](performance-comparison.json).

## Follow-up: verified live blur with overlapping windows

The [overlapping-window measurement](performance-live-blur.md) now tests
actual changing pixels underneath a floating foreground, with screenshot
checks for blur spilling beyond the damaged patch. At opacity one, GPU
medians are **1.003ms Shale vs 0.998ms SwayFX** for local updates and
**3.220ms vs 3.340ms** for full-backdrop updates. Actual live-blur GPU work is
effectively at parity in this test; the earlier static-tiled gap reflects
cache-selection policy. Shale's live-blur CPU time remains about 13–15% higher.
The opacity-0.8 cases are not equal rendered kernels and are recorded separately.

## Priorities after this audit

1. Add conservative overlap-aware automatic cache selection for static tiled
   windows, retaining live sampling while windows overlap or animate. SwayFX
   already has this policy; Shale's absence reproduces the measured gap. This
   needs overlap, animation and pixel-correctness coverage before adoption.
2. Eliminate the helper's commit-time opacity and CSD transform resets, with
   regression coverage requiring local damage for small real client updates.
   The current damage fixture makes those costs reproducible, but does not
   assert that already-known whole-window damage is acceptable performance.
3. Keep frequently updating shell content on bounded surfaces and preserve
   local client damage. A stencil mask alone does not eliminate a large blur
   region's sampling or full-buffer upload costs.
4. Keep blur alpha independent of kernel strength. Investigate sharing cached
   kernels for explicitly configured strengths instead of recomputing each
   window's backdrop. Do not silently change live blur to xray.
5. Remove repeated surface-hierarchy searches and whole-toplevel effects
   traversal after each child commit. Profile complex subsurface applications
   before choosing a replacement mapping/index; the single-window fixture does
   not quantify that scaling cost.
6. Move global shell/window-state/workspace reconciliation out of every output
   frame where practical. The animation tick only deduplicates updates within
   the same millisecond; outputs whose callbacks arrive later can revisit all
   windows. Existing stable setters/restacking return early, so repeated calls
   alone do not imply repeated GPU redraws.
7. Improve telemetry before using it as a GPU benchmark: `query --perf` counts
   output-frame handler/commit calls, including no-op scene commits, and its
   blur-node count checks a node's own enabled flag, not ancestor visibility.
   Commit wall time excludes much CPU work before the commit and does not
   measure GPU execution. The measurements above use independent counters.

Scratchpad pending-launch matching, hide/show interruption continuity,
workspace image-capture sources and shell-facing thumbnail metadata remain
separate correctness/integration work. They were not completed by this audit.

## Reproduction and validation

`build` is debug/-O0; use `build-release` (debugoptimized/-O2) for timing.
Both retain assertions. GCC 16.2.1, wlroots 0.20.2 and pinned SceneFX
b96cb6c923b8bf721ad11fa2136fe070d9adc2dd were used.

```sh
meson setup --reconfigure build-release --buildtype=debugoptimized
meson compile -C build-release
meson test -C build-release --print-errorlogs --num-processes 2
meson test -C build-release effects_damage -v
meson test -C build-release blur_render --test-args '1920 1080 --benchmark' --repeat 3 --num-processes 1 -v
python3 test/performance_compare.py --repeat 3 --output docs/performance-comparison.json
```

Run benchmarks serially with GPU-device access. The comparison additionally
requires the installed SwayFX executable (`sway`), `swaymsg`, and the built
`headless_client`. Image checks require Pillow. On this machine it is already
available in the existing `~/.cache/shale-video/venv` Python environment; the
full test run used that environment's site-packages via `PYTHONPATH`.

The full debug suite passed **96/96** checks: 21 unit, 73 contract and two GPU
pixel fixtures, with zero skips. This includes screenshot/overlay/urgency
image checks, scratchpad launch/promotion, overview modes, content crops,
mirroring, lock, capture and protocol contracts. Pixel fixtures run at 640×480
and 1920×1080 with a per-channel tolerance of 24/255 near upstream blur edges;
they are not strict byte-equality tests. Qt 6 QML lint passes with existing
unqualified parent-property warnings. The comparison client also has an opt-in damage workload. A release contract
run exposed a shared parent/child configure-ready flag in that client. It
now tracks readiness per surface so a late parent configure cannot authorize
a child buffer before its own initial configure. The corrected client passed three consecutive release IPC contracts, followed
by a complete optimized-build run: **96 passed, zero failed, zero skipped**.
The final run also validates the opt-in workload additions compile alongside
all existing client uses. Raw validation summary is retained in
[performance-results.json](performance-results.json).

## Automatic tiled-backdrop cache follow-up

The previously identified tiled-window cache-policy gap now has a conservative implementation: static tiled windows reuse the existing upstream cache only when no intervening content intersects their blur sampling area. Floating/animating windows, cross-output windows, and intersecting shadows or other backdrop content keep live blur. [Implementation, measurements, and remaining limits](performance-cache-optimization.md) record 73% less GPU time for local updates and 52% less for full-window updates in the single-window fixture, plus the final 97-test regression result. Opacity/CSD damage amplification and client full-buffer damage remain unresolved.
