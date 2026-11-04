# Live blur with overlapping, changing windows

At compositor opacity **1**, actual live-blur GPU time is effectively matched
between Shale and SwayFX in this workload. This extends the earlier static
single-window comparison, where SwayFX automatically selected its background
cache. No compositor rendering code was changed for these measurements.

Median of three serial samples, 120 callback-paced frames per sample:

| Workload (opacity 1) | Shale GPU ms/frame | SwayFX GPU ms/frame | Shale CPU ms/frame | SwayFX CPU ms/frame |
| --- | ---: | ---: | ---: | ---: |
| Blur off, local | 0.160 | 0.158 | 0.917 | 0.833 |
| Live blur, local | 1.003 | 0.998 | 1.250 | 1.083 |
| Live blur, full backdrop | 3.220 | 3.340 | 2.167 | 1.917 |
| Xray, local | 0.172 | 0.169 | 1.083 | 0.833 |

The 0.005ms difference on local live blur is about 0.5%. For full backdrop
updates Shale is about 3.6% lower on the median; the observed GPU ranges overlap
(Shale 3.124–3.313ms, SwayFX 3.207–3.345ms), so this is not evidence of a stable
speed advantage. CPU time is still roughly 13–15% higher in Shale's live-blur
cases; process ticks limit its measurement precision.

## Workload and verification

* Headless 1920×1080 at 60Hz, scale 1, Intel Raptor Lake-P Iris Xe.
* Opaque pixels in a 1920×1080 tiled lower window; blur disabled on that window.
* A stationary, floating 1000×700 foreground window centered at (460,190),
  native alpha 128/255. Both IPC trees must report those exact rectangles and
  the foreground must be floating, excluding SwayFX's nonoverlapping-tile
  optimization.
* Three blur passes, radius five, zero noise, full strength, no borders,
  corners, shadows or animations. Shale uses the optimized/-O2 build.
* Only the lower window submits frames. Its pixels really alternate between
  differently coloured 8×8 checkerboard cells. Local updates change a 128×128
  central patch; full updates change the entire lower window. The client
  alternates two SHM buffers and waits for release before modifying them.
* Screenshots before measurement verify changes both inside the patch and
  outside its boundary under the foreground. In opacity-one live mode both
  compositors produce a maximum 76-level RGB change in the center and a
  34-level change in the strip just outside the patch. The blur-off control
  changes in the center but has zero spill. The opacity-one xray control has
  zero center change and zero spill. This checks that live mode incorporates
  the newly changed background rather than showing a stale background cache.
* Screenshot capture, allocations, warm-up and idle sampling occur before
  measurement. GPU numbers are per-compositor DRM render-engine busy time,
  including upload/render work, not wall time around an asynchronous commit.

All **42** samples passed layout and screenshot checks. These include blur-off,
live and xray controls and compositor opacity 0.8. The opacity-0.8 results are
retained in the raw data but excluded from the equivalence table: SwayFX
changes kernel strength with opacity while Shale fades blur alpha. Their
screenshot changes differ, so treating those configurations as identical
rendered work would be misleading.

The lower window declares no opaque region despite having opaque pixels;
that choice is matched across both compositors. Background SHM rendering is
not an application/Quickshell benchmark. The installed SwayFX and Shale also
use different SceneFX revisions, GPU clocks are uncontrolled, and the results
do not establish equal performance for every window count or effect mix.

## Interpretation

This does **not** demonstrate that all Shale performance issues were fixed.
The verified live-blur GPU workload is at parity. The missing automatic cache
selection for safe tiled cases, commit-time opacity/CSD damage amplification,
and extra CPU traversal documented in the [main audit](performance-and-polish.md)
remain. Neither this measurement nor its client extensions change those paths.

## Reproduction

```sh
meson compile -C build-release src/shale shalec/shalec test/headless_client
python3 test/performance_compare.py --overlap --frames 120 --repeat 3 --output docs/performance-overlap-comparison.json
```

Requires GPU access, SwayFX (`sway`), `swaymsg`, `grim` and Pillow. The run used
the already cached Pillow installation via `PYTHONPATH`; exact command,
versions, ranges and medians are in
[performance-overlap-summary.json](performance-overlap-summary.json).
[performance-overlap-comparison.json](performance-overlap-comparison.json)
contains all individual measurements and pixel-verification results.

After the workload extensions, the full optimized-build suite passed all
**96** tests with zero failures or skips. `git diff --check` also passed.
