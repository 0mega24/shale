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

The source tree is intentionally between phases. The v1 `src/render.c` and
hand-written shader path were dropped according to `docs/audit.md`, but the
Phase 1 `fx_scene` rewrite has not fully replaced every `wlr_scene` call site.
Build/link failures in this window are expected until Phase 1 lands the
scenefx scene creation, output frame path, and effect setter migration.

## Phase 0 - Documents before code

Status: `partial`.

Implemented:
- v2 planning documents exist: `SCOPE.md`, `docs/roadmap.md`,
  `docs/architecture.md`, `docs/audit.md`, `docs/ipc.md`, and
  `docs/testing.md`.
- v1 historical phase audit and Phase 5 design were archived under
  `docs/archive/`.
- `.gitignore` and GitHub CI workflow are present as project metadata to
  track with the v2 reset.

Partial / remaining:
- `scenefx` is pinned as a Meson wrap at `0.4.1`, matching the v2
  architecture note's 0.4.x baseline.
- `meson setup build --reconfigure` fetched the pinned scenefx subproject
  when run with network access, then stopped because scenefx 0.4.1 requires
  `wlroots-0.19` and no `subprojects/wlroots.wrap` is present. The local
  top-level Meson dependency still pins `wlroots-0.18`. Phase 0/1 must
  resolve that version contract before configure can be considered meaningful.
- `docs/testing.md` and `.github/workflows/ci.yml` still describe the old
  wlroots0.18 build lane. They need to be updated once the wlroots/scenefx
  version pair is finalized.

Exit evidence:
- Not complete. No fresh v2 configure/build evidence yet.

## Phase 1 - Walking skeleton, with effects

Status: `planned`.

Implemented:
- No complete Phase 1 scenefx walking skeleton yet.

Partial / remaining:
- Replace top-level scene creation and output binding with scenefx.
- Replace the dropped `shale_render_output_frame` path with scenefx output
  commit/frame handling.
- Convert toplevel scene buffers and effect application from old render
  metadata/instrumentation to scenefx setters. Initial work changed Shale's
  scene includes to `<scenefx/types/wlr_scene.h>`, switched shadows to
  `wlr_scene_shadow`, and applies opacity/corner/blur via SceneFX buffer
  setters. SceneFX 0.4.1 intentionally keeps the public `wlr_scene_*` symbol
  names; the migration is ownership/API-backed, not a literal `fx_scene_*`
  rename.
- Remove stale render instrumentation from `query --effects` or redefine it
  around scenefx-backed state.

Exit evidence:
- Not run.
