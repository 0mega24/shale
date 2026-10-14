> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/project-summary-2026-07-26.md`. Claims below are preserved history.

# Shale Project Summary (as of 2026-07-26)

## What it is

A bspwm-style tiling Wayland compositor (`shale`) plus CLI client
(`shalec`), built on `wlroots 0.20` and `SceneFX 0.5` for GPU-accelerated
blur/rounded-corner effects. Currently mid-way through a full **v2
rebuild** (the v1 tree is being selectively ported/rewritten, not built
from scratch — see `docs/audit.md`).

The roadmap (`docs/roadmap.md`) defines **8 phases (0-7)**, each with a
hard exit test and audit gate recorded in `docs/phase-audit.md`. A phase
isn't "done" until it has automated *and* manual/hardware evidence, and
formally can't advance until its gate closes.

## Phase-by-phase status

| Phase | Scope | Official gate status | Rough completion |
|---|---|---|---|
| 0 - Docs before code | SCOPE/roadmap/architecture/audit/ipc docs, subprojects pinned | implemented, unverified | ~95% - docs are real and filled in; just needs the audit to formally close |
| 1 - Walking skeleton + effects | wlroots/SceneFX wiring, blur/corners, layer-shell, session-lock, protocol globals | partial | ~85% - functionally complete and running on real DRM hardware (not just nested/headless) as of 2026-07-26; missing dedicated visual-blur screenshot evidence (blocked by an unrelated environment issue, not a shale bug), and one real wl_output global-lifecycle bug traced to upstream wlroots |
| 2 - BSP tree & scene translator | Tree ops, receptacles, void spaces, count-split, monocle, focus history | implemented, unverified | ~90% - all deliverables exist in code and pass the full tree/contract test suite; lacks manual "spiral tiling screenshot / 100-cycle RSS" smoke evidence to formally promote |
| 3 - IPC & shalec | Full protocol from docs/ipc.md: parser, dispatcher, query, subscribe, wm --dump/load-state, shalerc, CI verb-coverage gate | partial | ~90% - parser/dispatcher feature-complete against spec; every IPC event now has a real emit site (a whole class of "documented but never emitted" events was found and fixed this week); remaining gaps are narrow: pointer_action/monitor-hotplug aren't contract-testable yet (no virtual-pointer/hotplug harness), and there's no persistent monitor-identity/profile store |
| 4 - Lua config core (init.lua) | LuaJIT VM, bind()/rule()/config(), atomic reload, profiles, monitor identity, autostart{}, idle{} | planned | ~5% - PRD + implementation plan fully written (prd-lua-config-core.md, plan-lua-config-core.md), roadmap/SCOPE officially updated to include it, but no Lua runtime code exists yet. Deliberately gated to start only after the Phase 1-3 baseline is stable. |
| 5 - Multi-monitor, rules, scratchpad, Xwayland | Per-output monitors, hotplug, monitor identity/profiles, rule engine, scratchpad, Xwayland | not yet formally audited | Ahead of schedule in practice - multi-monitor contract tests (contract_multimonitor, contract_three_monitor), scratchpad, rules, and Xwayland (contract_xwayland) already exist and pass, just not yet promoted through a formal Phase 5 audit entry. Monitor identity persistence (EDID-based pending profiles) is the one clearly-missing piece. |
| 6 - Session protocols & ecosystem polish | session-lock, screencopy, portal support, cursor themes | not formally audited | Also ahead of schedule - session-lock, screencopy, xdg-decoration, data-control, idle-notify, xdg-activation, cursor-shape already wired (added this week during a "desktop-integration protocol audit") |
| 7 - Packaging & 0.1 release | PKGBUILD, service units, man pages, migration guide | not started | 0% |

## How to read the overall number

Because phases 5/6 groundwork is already partially done out of order, a
single linear "% complete" understates things - but roughly:

- **Core compositor + IPC (Phases 0-3):** ~85-90% - this is the bulk of
  the hard engineering and it's in good shape, passing 20/20 automated
  tests plus first real-hardware smoke evidence.
- **Daily-driver layer (Phase 4, Lua config):** ~5% - fully speced, zero
  runtime code.
- **Ecosystem/polish/packaging (Phases 5-7):** partially pre-built but
  formally unaudited; packaging (7) hasn't started at all.

**Overall: roughly 55-60% of the full v2 roadmap**, weighted toward "the
compositor itself basically works and is IPC-controllable," with the
config-language layer and shippable packaging still ahead.

## What's actively in flight (this dirty worktree)

- A same-day (2026-07-25/26) audit found and fixed several real gaps: IPC
  framing enforcement, `query -T`/`-M` JSON schema conformance, `wm
  --dump-state`/`--load-state`, a missing `shalerc` example plus CI
  verb-coverage gate, and a batch of IPC events (`node_add`,
  `node_remove`, `node_stack`, `node_geometry`, `pointer_action`,
  `monitor_connect`/`monitor_disconnect`) that were documented and
  parseable but never actually emitted.
- First real (non-nested, non-headless) DRM smoke test ran successfully
  on real Intel Iris Xe hardware, surfacing two real bugs: an upstream
  wlroots `wl_output` lifecycle issue (not fixable from shale) and a
  transient/dialog auto-float gap (fixed, contract-tested).
- Two other feature drafts exist as planning-only:
  `docs/prd-overview-mission-control.md` (compositor-native "mission control"
  overview mode) and `prd-native-zoom.md` (native cursor magnifier) -
  neither implemented, neither promoted into `SCOPE.md` yet.
- Easymotion (a compositor-native window-jump-to-label feature) landed
  complete this session, including direct `.ttf`/`.otf` font-file
  support.

## Suggested near-term order (per PROJECT_STATUS.md)

1. Backfill `docs/phase-audit.md` Phase 2/3 sections to formally close
   those gates.
2. Decide scope for the still-open Phase 3 items (monitor-identity
   persistence).
3. Only then start Stage 4a (Lua VM core) - explicitly gated on the above
   being stable first.
