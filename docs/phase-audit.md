# Phase Audit (v2)

Live implementation audit for the scenefx-based rebuild. The v1 audit and
manual evidence remain archived in `docs/archive/phase-audit-v1.md`; this
file tracks only the v2 phase gates from `docs/roadmap.md`.

Status words:
- `complete`: implemented and backed by automated plus required manual evidence.
- `implemented, unverified`: code exists but required smoke/manual evidence is missing.
- `partial`: some code exists but key behavior is missing, stubbed, or intentionally deferred.
- `planned`: only docs/placeholders exist.
- `blocked`: exact blocker and prerequisite are recorded.

## Current State

The v1 `src/render.c` and hand-written shader path were dropped according to
`docs/audit.md`. The tree now configures, compiles, and passes the headless IPC
contract against SceneFX 0.5 and wlroots 0.20. The source is still
intentionally between phases: it is not link-complete until Phase 1 finishes
the remaining SceneFX effect-node rewrite and manual smoke evidence.

## Phase 0 - Documents before code

Status: `implemented, unverified`.

Implemented:
- v2 planning documents exist: `SCOPE.md`, `docs/roadmap.md`,
  `docs/architecture.md`, `docs/audit.md`, `docs/ipc.md`, and
  `docs/testing.md`.
- v1 historical phase audit and Phase 5 design were archived under
  `docs/archive/`.
- `.gitignore` and GitHub CI workflow are present as project metadata to
  track with the v2 reset.

Partial / remaining:
- `scenefx` is pinned as a Meson wrap at `0.5`, the latest stable SceneFX
  release as of 2026-07-14.
- `wlroots` is pinned to the `0.20.x` dependency family because SceneFX 0.5
  moved to wlroots 0.20.
- `.github/workflows/ci.yml` now targets the `wlroots0.20` package lane.
- `subprojects/wlroots.wrap` provides a wlroots 0.20.0 fallback when the
  distro does not ship `wlroots-0.20`.

Exit evidence:
- `meson setup build --wipe`: pass with subproject fallbacks for
  `wlroots-0.20` and `scenefx-0.5`.
- `meson compile -C build`: pass.
- `meson test -C build shale:parser shale:selector shale:tree shale:bindings
  --print-errorlogs`: pass.
- `meson test -C build --suite shale-hkd --print-errorlogs`: pass.

## Phase 1 - Walking skeleton, with effects

Status: `partial`.

Implemented:
- Top-level build uses SceneFX 0.5 and wlroots 0.20.
- Runtime renderer creation now uses SceneFX's `fx_renderer_create()`; the
  headless contract path runs with `WLR_RENDERER=gles2`.
- Scene includes use `<scenefx/types/wlr_scene.h>`.
- Output frame handling commits through `wlr_scene_output_commit()` and sends
  frame-done through `wlr_scene_output_send_frame_done()`.
- Toplevel opacity and corner radius apply through SceneFX buffer setters.
- Shadow nodes use `wlr_scene_shadow`.
- Blur rules/config now create and maintain `wlr_scene_blur` nodes under each
  toplevel scene tree, with SceneFX strength, corner radius, sizing, and
  visibility updates driven by Shale's existing effect resolution.
- Blur nodes use the toplevel's main scene buffer as their SceneFX
  transparency mask source, so transparent clients expose blurred background
  instead of an opaque blur rectangle.
- Window blur uses SceneFX's regular per-node blur path. Shale deliberately
  does not enable `should_only_blur_bottom_layer` until it also owns an
  optimized blur layer sized per output.
- `query --effects` now returns the v2 SceneFX-backed object from
  `docs/ipc.md`: renderer, pinned SceneFX version, configured opacity,
  blur/corner/shadow/animation state, and current blur-excluded window count.
- Wayland protocol globals needed by modern shell clients are advertised:
  viewporter, presentation-time, fractional-scale, alpha-modifier,
  linux-dmabuf feedback, screencopy, single-pixel-buffer, gamma-control,
  xdg-decoration, and wlr-layer-shell.
- Layer-shell surfaces are wired into the SceneFX scene with
  `wlr_scene_layer_surface_v1`, ordered as background/bottom below managed
  windows and top/overlay above scratchpads. Mapped exclusive zones update
  monitor usable rectangles before BSP relayout, so panels can reserve space.
- Layer-shell keyboard-interactive surfaces take keyboard focus on map,
  layer-shell popups attach to their parent layer scene tree, and the
  layer-shell smoke covers single-output and multi-output exclusive zones.
- Session-lock manager support is wired with output-sized lock surfaces,
  topmost scene stacking, and keyboard focus for mapped lock surfaces.
- `ext-image-copy-capture-v1` is advertised with wlroots' output capture
  source manager. Foreign-toplevel image capture is not wired yet because
  Shale does not yet publish foreign-toplevel handles.

Partial / remaining:
- Blur is wired through SceneFX and headless-contract verified, but visual
  blur output still needs nested/DRM manual evidence.
- Nested headless IPC smoke passes with a real client; nested visual and DRM
  smoke have not been run.
- `shale:effects_gles_smoke` replaces the old v1 Pixman/counter smoke with a
  headless GLES client smoke for effective effect metadata and the v2
  SceneFX-backed `query --effects` object.
- Session-lock has no dedicated protocol-client smoke yet; current evidence
  is compile/startup/full-suite coverage.
- Ext image copy capture is output-source only; foreign-toplevel capture is
  still follow-up work.

Exit evidence:
- `meson compile -C build`: pass.
- `meson test -C build shale:parser shale:selector shale:tree shale:bindings
  --print-errorlogs`: pass.
- `meson test -C build shale:contract --print-errorlogs`: pass with
  `WLR_BACKENDS=headless WLR_RENDERER=gles2`.
- `meson test -C build shale:parser shale:selector shale:tree shale:bindings
  shale:contract shale:contract_multimonitor shale:contract_three_monitor
  shale:contract_restart_cleanup shale:contract_floating_close
  shale:contract_xwayland --print-errorlogs`: pass.
- `meson test -C build shale:contract --print-errorlogs`: pass after the
  `query --effects` v2 contract rewrite.
- `meson test -C build shale:layer_shell_smoke --print-errorlogs`: pass.
- `meson test -C build shale:effects_gles_smoke --print-errorlogs`: pass.
- `meson test -C build --suite shale-hkd --print-errorlogs`: pass.
- Runtime smoke: headless IPC/client contract passed; nested visual and DRM
  manual smoke not run.

Blocked / decisions:
- `WLR_RENDERER=pixman` is not a valid Phase 1 contract for SceneFX 0.5. It
  reaches SceneFX's render-pass assertion because the SceneFX renderer owns
  that path. Use GLES/llvmpipe for headless software coverage.
