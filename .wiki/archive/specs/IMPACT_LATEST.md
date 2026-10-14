> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `specs/IMPACT_LATEST.md`. Claims below are preserved history.

# Impact Latest

## Target

SceneFX blur/rendering integration in Shale: `src/output.c`, `src/surface.c`, `src/tree.c`, and `src/shale.h`.

## Dependents

- `src/output.c`: output frame loop and scene-output lifecycle.
- `src/surface.c`: per-toplevel blur node creation/update.
- `src/tree.c`: root scene stacking order.
- `src/layer.c`: background/bottom layer restacking that optimized blur depends on.

## Affected Stories

- No release-plan story mapping found in this pass; this is a renderer performance/quality improvement.

## Test Coverage

- `test/effects_gles_smoke.sh`: likely covers SceneFX/GLES effects startup.
- `test/effects_visual_screencopy_smoke.sh`: likely covers visible effects output.
- Gap: no direct unit test for optimized blur node order or dirty-cache reuse.

## Risk: High

Touches shared scene graph ordering and output render lifecycle; incorrect ordering can change blur visuals or overlay/session-lock stacking.

## Recommended action

Proceed with a small integration change: keep SceneFX-owned offscreen buffers, add persistent per-output optimized blur nodes, place them between background/bottom layers and client layers, and opt eligible toplevel blur nodes into SceneFX's optimized bottom-layer blur path.
