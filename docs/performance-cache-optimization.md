# Avoid repeated blur computation for unchanged tiled backdrops

Shale now selects the existing upstream backdrop cache automatically when a static tiled window has no additional scene content beneath its blur sampling area. This closes the cache-policy gap previously measured against SwayFX. It preserves explicit xray configuration and requires no SceneFX patches.

Before rendering each output, Shale checks visible windows against actual scene stacking and geometry. It includes the blur kernel's sampling margin, converted from output pixels to logical coordinates. Intersecting content below a window, including shadows and content inside its own tree before the blur node, keeps live blur. Floating windows, active animations, missing/disabled caches, and windows spanning outputs also keep live blur. Content above the window does not affect its backdrop.

Cache selection persists across client commits, so committing an unchanged transform does not toggle the blur mode off and back on. The geometry check is conservative: adjacent windows inside the sampling margin can prevent cache reuse even if the result might look similar. This favors correctness over assuming that every tiled window can use background-only blur.

## Measurements

[Raw samples](performance-cache-comparison.json) · [Summary and ranges](performance-cache-summary.json)

Serial isolated headless instances at 1920 × 1080, scale 1, three blur passes, radius 5, noise 0, compositor opacity 1, no shadows, borders, corners or animations. Each sample measures 120 frame-callback-paced SHM updates after warmup. The prior executable was launched through the existing session's `/proc/16492/exe`; the changed executable and SwayFX ran the same workload. Order alternated between repetitions.

| Single tiled window | Previous Shale GPU ms/frame | Changed Shale | SwayFX | Reduction |
|---|---:|---:|---:|---:|
| Local 8 × 16 damage | 0.497 | **0.133** | 0.136 | **73%** |
| Full-window damage | 3.446 | **1.644** | 1.681 | **52%** |

Values are medians of three samples. CPU time remained higher than SwayFX: 0.750 versus 0.500 ms/frame for local damage, and 2.667 versus 1.833 ms/frame for full damage. The optimization does not resolve the remaining scene traversal and reconciliation overhead.

At compositor opacity .8, Shale's local-damage GPU median dropped from 3.458 to 1.398 ms/frame. That comparison also retains the known opacity-related full-buffer damage amplification. SwayFX changes blur strength with opacity, so its .8-opacity result is not an equal-kernel comparison.

The benchmark candidate was measured before adding the final disabled-cache and own-shadow safeguards. Those paths are absent from the benchmark fixtures; the safeguards are covered by separate unit tests. GPU frequency and the outer desktop were not controlled, and renderer builds differ. These are busy-time measurements for specific workloads, not whole-desktop power or universal compositor rankings.

## Live blur remains live

Eight further samples used a floating 1000 × 700 translucent foreground centered over a changing 1920 × 1080 backdrop. All screenshot checks detected both a center change of 76 RGB levels and a blur spill of 34 levels outside the updated patch, confirming actual live backdrop sampling. Local-update GPU medians were 0.973 ms/frame for changed Shale and 0.976 for SwayFX. Full-backdrop samples varied substantially; no stable performance advantage is claimed for that case.

## Remaining work

This change reduces redundant blur computation while retaining existing region-based rendering. It does not infer changed pixels when a client reports its entire buffer damaged. Ghostty's full-buffer updates, opacity/CSD damage amplification in the scene helper/effects interaction, and shell redraw frequency remain separate costs. The new selection also scans scene geometry; many overlapping windows may warrant a spatial index or cached dependency tracking in future.

The running desktop was not restarted or reconfigured by this task. The rebuilt executable must be loaded in a new session to measure the full-desktop effect.

## Validation

The final regression suite passed all **97 tests**, with zero failures or skips. Added unit coverage exercises local backdrop overlap, kernel margins, scaled outputs, native buffers, neighboring and own-window shadows, stacking above the target, animation, floating state, explicit xray, cross-output bounds, and unchanged refresh damage.
