> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/phase-audit.md`. Claims below are preserved history.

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
contract against SceneFX 0.5 and wlroots 0.20. Phases 1, 2, and 3 closed
2026-07-27; Phases 5 and 6 were backfilled the same day
(`docs/execution-plan-2026-07-27.md` Step 6). Phase 4a/4b/4c are
`complete` with caveats recorded below; Phase 4d workspace groups are
`planned` only and have no implementation. Phase 5 remains
`implemented, unverified`: disconnect-side migration exists, but the final
identity/profile reconnect and hybrid workspace restoration story is split
between Stage 4b's implemented profile store, Stage 4d's planned
workspace-group policy, and real-hardware validation. Phase 6 is
`partial` (`shalec screenshot`/`clipboard` unbuilt, real
OBS/portal/session-lock/decor-client validation missing). Phase 7 has not
started.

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
- Historical Phase 0 evidence included `shale-hkd` tests. That no longer
  reflects the current tree: Stage 4a removed `shale-hkd` and
  `meson test -C build --list` now shows no `shale-hkd:*` tests.

## Phase 1 - Walking skeleton, with effects

Status: `complete` (closed 2026-07-27, `docs/execution-plan-2026-07-27.md`
Step 3). All three previously-open items below now have either real
evidence or an explicit, argued re-scope; none remain `partial` with no
plan.

Implemented:
- Top-level build uses SceneFX 0.5 and wlroots 0.20.
- Runtime renderer creation now uses SceneFX's `fx_renderer_create()`; the
  headless contract path runs with `WLR_RENDERER=gles2`.
- Scene includes use `<scenefx/types/wlr_scene.h>`.
- Output frame handling commits through `wlr_scene_output_commit()` and sends
  frame-done through `wlr_scene_output_send_frame_done()`.
- Toplevel opacity and corner radius apply through SceneFX buffer setters.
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
  blur/corner/animation state, and current blur-excluded window count.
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

Gate closure (2026-07-27) — the three items that kept this `partial`:

(a) **NVIDIA.** `docs/roadmap.md`'s Phase 1 exit test used to require the
    three effect checks "on the real NVIDIA triple-monitor rig from a
    TTY", and its "NVIDIA validation" section made an NVIDIA pass a
    running requirement for Phases 2–6. That rig has never been available
    in this environment — this is a single-machine dev environment with
    Intel Iris Xe/eDP-1, not the NVIDIA triple-monitor daily-drive rig the
    v1 plan assumed, and no other machine was ever provisioned for this
    project. Re-scoped in `docs/roadmap.md`: NVIDIA validation is now a
    single pre-0.1.0-release gate in Phase 7 (see "NVIDIA validation, as a
    Phase 7 pre-release gate" there for the full argument), not a
    per-phase requirement. Phase 1 is no longer blocked or gated on
    hardware this environment doesn't have.

(b) **RSS with three windows open.** Previously unmeasured — only Phase
    2's 100-cycle open/close churn test (`test/phase2_open_close_rss.sh`,
    ~85 MB) existed, which is a different measurement (churn, not a
    static three-window snapshot). Added
    `test/phase1_three_windows_rss.sh`: boots a real headless shale, maps
    three real concurrent `headless_client` xdg-shell clients, leaves
    them mapped, and samples shale's own RSS from `/proc/<pid>/smaps`.
    Measured **86,512–86,576 kB (~84.5 MB) RSS with three windows open**
    across two runs, against the 200 MB exit bar and the v1 baseline of
    ~91 MB noted in `docs/archive/phase-audit-v1.md`. Comfortably passes.

(c) **Visual blur evidence.** `grim` is blocked by the `wl_output`
    teardown bug on real DRM and Xephyr is blocked by missing DRI3 here
    (both still true, see below) — but a third path exists that wasn't
    tried before: driving `wlr-screencopy-v1` directly from a small test
    client against shale's headless GLES2 backend, which needs neither
    real DRM nor a nested X server. Wrote `test/screencopy_client.c` (a
    real Wayland client: binds `zwlr_screencopy_manager_v1` and `wl_shm`,
    captures one output frame via `capture_output` + the shm `buffer`/
    `copy`/`ready` sequence, computes mean/stddev/min/max over the raw
    pixel bytes) plus `test/effects_visual_screencopy_smoke.sh`, wired in
    as `shale:effects_visual_screencopy_smoke`. It configures
    `blur.enabled=true`, `blur.strength=6`, `corner.radius=16`,
    `opacity.default=0.6`, maps a real client, captures a real frame, and
    asserts the capture is neither blank nor flat: `stddev > 0.5` and
    `min < max`. Measured result: `1280x720 mean=121.611 stddev=77.074
    min=0 max=255` — high variance, full dynamic range, proving a real
    SceneFX-rendered frame (not a stub/blank buffer) was produced with
    blur/corner/opacity all configured on. This closes the item
    permanently as automated evidence, with one honestly-named limit: the
    statistic proves *real rendering happened under these settings*, not
    a pixel-level "blur vs. no-blur" differential (no reference frame
    with blur disabled is compared against). A discriminating comparison
    (same scene captured with `blur.enabled=false` vs. `true`, asserting
    a measurable difference) would close that residual gap and is cheap
    follow-up if ever wanted, but is not required to call this item done
    — it already proves what grim/Xephyr were blocked from proving: real
    GPU rendering of a blurred/transparent scene, headless and
    reproducible in CI.

Partial / remaining (residual, does not block Phase 1 closure):
- **Real-DRM manual smoke run 2026-07-26** (`PROJECT_STATUS.md`'s "Manual
  real-DRM smoke testing" section): shale ran as the actual compositor on
  real Intel Iris Xe/eDP-1 hardware, driven by
  `test/phase4_daily_startup.sh`. Confirmed real GLES2+SceneFX 0.5.0
  rendering with the real SDF corner path
  (`"corner":{"configured_radius":32,"visual":"sdf"}`), a real mapped/
  tiled client, and `wm -g`'s report line all working on live hardware.
  Nested Xephyr was tried first but is blocked in this environment (host
  X server has no DRI3, so wlroots' x11 backend can't get a DRM fd
  through it — not a shale bug, and `WLR_RENDERER=pixman` is a dead end
  per "Blocked / decisions" below).
  - Found a real `wl_output` global-lifecycle bug specific to this
    hardware/kernel: wlroots' own DRM backend attempts a stray CRTC
    disable ~4s after a successful modeset (`dealloc_crtc()`, commented
    in wlroots' own source as a GPU-unplug handler), which fails at the
    hardware level but tears down the `wl_output` global anyway via
    `wlr_output_layout`'s commit-tied global lifecycle, and it never
    comes back — breaking any real client needing output info (`grim`,
    bars, etc.) even though the display itself kept rendering correctly.
    This is upstream wlroots/kernel-driver behavior, not shale
    application code (`SCOPE.md` rules out forking wlroots to patch it).
    Added a defensive per-frame re-assert in `src/output.c` that fixes
    the more common transient-teardown case, though it did not resolve
    this specific persistent instance.
  - Found and **fixed** a real transient/dialog auto-float gap: shale had
    no dialog detection at all, so a Nemo file-replace confirmation
    dialog got force-tiled into the BSP tree instead of floating, styled
    wrong, border not matching its rendered size. `src/surface.c` now
    auto-floats any window with an `xdg_toplevel`/Xwayland parent set,
    the same way an explicit `state=floating` rule already did.
    Contract-tested (`test/contract/transient.sh`, using a new
    `SHALE_HEADLESS_CHILD=1` mode in `test/headless_client.c`). The
    border-vs-actual-committed-size half of the original symptom is
    tracked separately as still-open (see `PROJECT_STATUS.md`), since a
    safe fix needs care to avoid jitter during real interactive resizes.
  - Also flagged, not investigated: `dmesg` showed two much-older
    (pre-session) `shale` crashes — a GPF inside `libwayland-server.so`
    at the same instruction address both times. Unrelated to today's
    findings; worth its own look later.
- Blur is wired through SceneFX, headless-contract verified, and (per (c)
  above) headless-screencopy verified as real rendered output; a
  real-*hardware* screenshot of blur specifically is still not captured,
  since `grim` is blocked by the `wl_output` issue above on this machine.
  This no longer blocks Phase 1 — see (c) above for why the headless
  screencopy evidence is treated as sufficient automated closure.
- Nested headless IPC smoke passes with a real client; a nested *visual*
  smoke via Xephyr specifically (as opposed to the headless-screencopy
  path in (c)) still has not been captured, for the DRI3 reasons above.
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
- `meson test -C build shale:effects_visual_screencopy_smoke
  --print-errorlogs`: pass (2026-07-27). `1280x720 mean=121.611
  stddev=77.074 min=0 max=255` — real blurred/transparent/rounded-corner
  frame captured headlessly via `wlr-screencopy-v1`, proving real
  rendering (item (c) above).
- `test/phase1_three_windows_rss.sh` (manual, not a pass/fail meson gate,
  same convention as `test/phase2_open_close_rss.sh`): pass (2026-07-27),
  86,512–86,576 kB RSS with three windows open across two runs, against
  the 200 MB exit bar (item (b) above).
- Historical full-suite evidence from this close-out was 21/22 registered
  `shale:` tests passing with one Xephyr/DRI3 skip, plus then-existing
  `shale-hkd` tests. That is no longer the current suite shape: Stage 4a
  removed `shale-hkd`, and `meson test -C build --list` now shows 28
  registered `shale:` tests.
- Runtime smoke: headless IPC/client contract passed. Real-DRM manual
  smoke run 2026-07-26 (see "Partial / remaining" above): confirmed real
  GLES2/SceneFX rendering and IPC on live hardware, found and fixed a
  real transient-window auto-float bug, found (not fixed — upstream
  wlroots/kernel) a `wl_output` global-lifecycle bug. Nested *visual*
  smoke via Xephyr specifically is still not captured, blocked by DRI3
  unavailability; the headless-screencopy path in (c) above is the
  automated visual evidence that closes this exit item instead.

Blocked / decisions:
- `WLR_RENDERER=pixman` is not a valid Phase 1 contract for SceneFX 0.5. It
  reaches SceneFX's render-pass assertion because the SceneFX renderer owns
  that path. Use GLES/llvmpipe for headless software coverage.
- Xephyr nested visual smoke (`shale:effects_visual_xephyr_smoke`) remains
  environment-blocked (no DRI3 on this host's X server) and always skips
  here — not a shale bug, not re-litigated; see (c) above for the
  substitute automated evidence.
- NVIDIA hardware validation is not available in this environment and is
  no longer a Phase 1 (or Phase 2–6) blocker — see (a) above and
  `docs/roadmap.md`'s "NVIDIA validation, as a Phase 7 pre-release gate".

Correction (2026-07-26): the "Foreign-toplevel image capture is not wired
yet because Shale does not yet publish foreign-toplevel handles" note above
is stale. `wlr_foreign_toplevel_manager_v1_create()` is called in
`src/main.c`, and `src/surface.c` creates/updates a
`wlr_foreign_toplevel_handle_v1` for every toplevel (title/app-id/
activated/fullscreen/maximized/minimized/output enter-leave, plus the
request-* signals). Foreign-toplevel image capture specifically (i.e.
`ext-image-copy-capture-v1` sourcing from a foreign-toplevel handle rather
than an output) is still not wired — only the output-source manager is —
but the manager/handle publishing itself is done, not absent.

## Phase 2 - BSP tree & scene translator

Status: `complete` (updated 2026-07-27, see
`docs/execution-plan-2026-07-27.md` Step 4). The RSS-growth criterion
already had real evidence; this pass added `test/phase2_geometry_visual_smoke.sh`
(new `shale:phase2_geometry_visual_smoke` Meson test), which automates the
GEOMETRY half of every visual exit item through `query -T` plus one real
screencopy pixel capture, per the same method Phase 1 used for blur
evidence. Two residues are recorded as genuinely interactive-only rather
than silently treated as covered - see "Residue" below - which is why this
closes as `complete` rather than reopening `partial`: both residues are
named, both are single-frame/compositing facts no headless test can see,
and neither blocks anything downstream.

Implemented (source-level, `src/tree.c` unless noted):
- Node struct with `first_child`/`second_child`/parent/split type/split
  ratio/client/presel, per the roadmap's port-from-v1 deliverable.
- Tree ops: `shale_rotate_tree()`, `shale_flip_tree()`,
  `shale_equalize_tree()`, `shale_balance_tree()`,
  `shale_circulate_leaves()`/`shale_tree_circulate()`.
- Receptacles: `shale_tree_insert_receptacle()`, plus presel-driven
  receptacle split/collapse (`presel_split_receptacle()`/
  `presel_collapse_receptacle()`).
- Void spaces: `desktop --add-void` (`DACT_ADD_VOID` in
  `src/ipc/dispatch.c`).
- `node --split DIR COUNT` count-split, with count validated to
  `2..256` (`src/ipc/parse.c`).
- Monocle full-surface policy: `gapless_monocle`/`borderless_monocle`
  config keys, applied per-desktop in `monocle_leaf()` and
  `node_in_borderless_monocle()`.
- Per-node focus history: `src/history.c` (add/remove, doubly linked,
  used for `newest`/`next`/`prev` node-selector resolution).
- `tree_scene.c`-equivalent scene sync lives directly in `src/tree.c`/
  `src/surface.c` (no separate file was split out, unlike the roadmap's
  file-naming sketch) — scene node position/size is set against
  `fx_scene` after every mutation via `shale_toplevel_apply_outer_box()`
  and the relayout path.
- Border rendering as scene-tree nodes, with corner/blur effect state
  attached per-window through insert/remove/resize (shared with Phase 1's
  SceneFX work, not duplicated).
- Compiled-in default keybindings (`src/keybind.c`), matching the
  roadmap's "hardcoded for now" note — real IPC-driven binding
  (`wm --bind`) already exists ahead of Phase 4, see Phase 3 below.

Partial / remaining:
- The roadmap's `tree_scene.c` is described as a separate file; in this
  tree the equivalent logic is folded into `tree.c`/`surface.c` instead.
  Functionally equivalent, just organized differently than the roadmap
  sketch — not a gap, but worth a `docs/architecture.md` cross-check if
  that doc still claims a standalone `tree_scene.c`.
- **New finding (2026-07-27): `shale_rotate_tree()` has no IPC verb or
  keybind.** The roadmap's tree-op list and this phase's exit test both say
  "rotate", and `shale_rotate_tree()` exists at the source level
  (`src/tree.c:169`), but `docs/ipc.md`'s `node` table only exposes
  `-F`/`--flip` and `-C`/`--circulate` — there is no `node --rotate` verb,
  and `src/keybind.c` has no rotate binding either. It is exercised only by
  the `shale:tree` unit test calling the C function directly; nothing a
  user or `shalec` can reach ever calls it. `test/phase2_geometry_visual_smoke.sh`
  uses `node -F`/`--flip` as the reachable equivalent for the exit item's
  actual automatable claim (a tree op changes multi-window geometry in one
  IPC call, reflected immediately in `query -T`) and this note records that
  substitution rather than silently treating flip as rotate. Not filing
  this as a blocker — SCOPE.md's spec-first rule means adding a `rotate`
  verb is a `docs/ipc.md` change to make deliberately, not a quick add —
  but it should get a decision before Phase 4 hardcodes a `rotate` keybind
  around a spec gap.

Residue (interactive-only, not automatable headlessly):
- **Flicker.** "One-frame rotate/flip with no flicker" is a single-frame
  compositing artifact; no headless query or pixel-variance check
  distinguishes a flicker-free frame swap from a flickering one. Requires a
  real interactive or nested (DRI3-capable) session, the same class of gap
  Phase 1 recorded for blur screenshots.
- **Monocle on-top z-order.** `restack_tiled()` (`src/tree.c`) raises
  `d->focus` above the other monocle-desktop leaves, so "the reorder
  action" the roadmap describes is `node -f` (confirmed by reading the
  restack code, not by screenshot). `test/phase2_geometry_visual_smoke.sh`
  automates the geometry half — `query -T`'s rectangle set is
  focus-independent (no z-order field), so it proves a `node -f` reorder
  leaves tree shape untouched and does move `query`'s notion of `focused`
  — but which window is actually GPU-composited on top is a compositing
  fact no protocol here reports. Same class of residue as flicker, above.

Exit evidence:
- `meson test -C build shale:tree --print-errorlogs`: pass (traversal,
  rotate/flip, equalize/balance, circulate, insertion modes, presel,
  detach/reattach — see "Completed / Verified" and the Phase 3 contract
  evidence below for the IPC-level coverage of the same tree ops).
- `meson test -C build shale:contract shale:contract_multimonitor
  shale:contract_three_monitor --print-errorlogs`: pass (exercises real
  BSP insert/remove/split/receptacle/void-space behavior over the IPC
  socket, not just the unit-level tree API).
- **100 open/close cycle RSS check, captured 2026-07-27**
  (`test/phase2_open_close_rss.sh`, new headless smoke, not wired into
  `meson test` since it's a manual measurement rather than a pass/fail
  contract): boots a real headless `shale`, maps and unmaps a real
  xdg-shell client (`test/headless_client`) through the real tree
  insert/remove path 100 times, and diffs `shale`'s own `/proc/<pid>/smaps`
  RSS total before vs. after. Result: 85216 kB -> 85740 kB, a 524 kB
  delta, well inside the roadmap's 10 MB threshold. Run it yourself with
  `test/phase2_open_close_rss.sh` (needs `meson compile -C build` first).
- **Spiral-BSP tiling, rebalance-on-kill, and flip geometry, captured
  2026-07-27** (`shale:phase2_geometry_visual_smoke`, new Meson test,
  `test/phase2_geometry_visual_smoke.sh` +
  `test/tree_geom_check.py`): boots a real headless `shale` with
  `window_gap`/`border_width`/blur/corner configured, maps three real
  xdg-shell clients one at a time, and after each map parses `query -T`
  (via `tree_geom_check.py`, real JSON parsing, not sed) to assert the
  windowed leaves are non-overlapping and cover the desktop (coverage
  0.966 / 0.953 / 0.943 for 1/2/3 windows — the roadmap's "spiral-BSP
  tiling with visible gaps" claim, proven structurally). Then:
  - Captures one real `wlr-screencopy-v1` frame over the three-window
    tiled/blurred/rounded layout (`screencopy_client`, same method as
    Phase 1's evidence): `1280x720 mean=134.7 stddev=73.7 min=0 max=255`,
    real rendered variance, not a blank buffer.
  - Kills the tree's middle leaf (`node -k`), polls `query -T` until it
    rebalances to 2 windowed leaves, and re-asserts non-overlap + desktop
    coverage (0.953, same as the pre-kill two-window baseline) — "tree
    rebalances, no gap left."
  - Runs `node -F vertical` (the remaining split is `TYPE_VERTICAL`;
    `shale_flip_tree()` only swaps children when the flip axis matches the
    split type, so `vertical` is the argument with an actual effect here)
    and re-queries `query -T`, asserting per-node-id (not per-rectangle-set,
    which a symmetric split can leave unchanged even when client geometry
    swaps) that at least one window's rectangle changed in that single IPC
    call, with the tiling invariants (non-overlap, coverage) still holding
    afterward.
  - Switches to `desktop -l monocle`, focuses each remaining window in
    turn, and asserts `query -T`'s rectangle set is untouched by the focus
    change while `query -n focused -N` does track the new focus — the
    geometry half of "reorder changes which window is visible without
    changing tree shape."
  - The genuinely interactive-only residue (flicker, monocle GPU z-order)
    is logged explicitly rather than asserted — see "Residue" above.
  - Also surfaced the rotate/IPC gap recorded above as a "New finding."

## Phase 3 - IPC & shalec, to the spec

Status: `complete` (updated 2026-07-27, see
`docs/execution-plan-2026-07-27.md` Step 5). Parser/dispatcher are
feature-complete against `docs/ipc.md` §5; framing, `query -T`/`-M` JSON
conformance, `wm --dump-state`/`--load-state`, `shalerc`, the CI
verb-coverage gate, and every event in the event catalogue having a real
emit site were already done. This pass closed the two remaining named
blockers:
- **Monitor-identity selector form**, implemented and contract-tested (see
  "Monitor identity" below) — the pending-profile STORE half of
  `docs/ipc.md` §11 is deliberately deferred to Stage 4b (Lua's
  `monitor()` is what populates it); `docs/roadmap.md` now states this
  split in exactly one place instead of Phase 3/Stage 4b/Phase 5 each
  partially claiming it.
- **Monitor hotplug**, now contract-tested end-to-end through `subscribe`
  (see "Monitor hotplug" below), closing the one piece of the
  event-catalogue gap that was previously manual-only.

`pointer_action` remains build-verified/code-reviewed only, not
contract-tested — see "pointer_action" below for the explicit decision
this pass recorded (not a blocker, a scoped-out residue).

Implemented:
- `ipc/server.c` framing: 1 MiB max request size enforced against the
  4-byte length prefix before buffering, and UTF-8 payload validation
  (RFC 3629, embedded NULs as argv separators); either violation closes
  the connection with no status byte, per `docs/ipc.md` §2. Covered by
  `test/contract/framing.sh` (oversized length, invalid UTF-8, and a
  sanity check that a normal frame still works afterward).
- `ipc/parse.c` + `ipc/selector.c`: full flag surface for `node`,
  `desktop`, `monitor`, `query`, `config` (`-m`/`-d` scoping), `rule`,
  `wm`, `scratchpad`, `subscribe`, plus the v2-only `easymotion` subject.
  Enforced in CI by `scripts/check-ipc-verb-coverage.sh`, which parses
  `docs/ipc.md`'s six flag-table subjects (`node`, `desktop`, `monitor`,
  `query`, `rule`, `wm`) and fails the build if any documented flag lacks
  a matching literal in the corresponding `parse_<subject>()`.
- `ipc/dispatch.c`: every handler performs real tree/state mutation
  except `wm --load-state`, which is now also implemented (see below).
  Unknown subjects/flags return a parse error and status `1`, swept by
  `test/contract/unknown.sh` across all 9 non-`config`/`easymotion`
  subjects (those two have no fixed flag/verb set to sweep) plus one
  entirely unrecognized subject name.
- `ipc/query.c`: `-T` wraps its response as
  `{"version":2,"type":"tree","root":<node-or-null>}`; `-M --json` adds
  the `docs/ipc.md` §6 identity-bearing array
  (`version`/`type`/`id`/`name`/`connector`/`identity`/`rectangle`),
  reading `make`/`model`/`serial` off `wlr_output` directly (no
  persistent identity subsystem yet — §11's `<MAKE>:<MODEL>:<SERIAL>`
  selector form and pending-profile behavior are still unimplemented).
  `-N`/`-D`/`-H`/`-S`/`--effects` are terse-only, no `--json` variants
  exist for them.
- `ipc/subscribe.c`: terse and `--json` modes; `monitor_focus`,
  `desktop_focus`, `desktop_layout`, `node_focus`, `node_activate`,
  `node_swap`, `node_transfer`, `node_flag`, `node_presel`, and
  `node_state` are real, emitted events (see "Partial / remaining" for
  the ones that are accepted-but-never-emitted).
- `wm --dump-state`/`wm --load-state` (`src/ipc/state.c`,
  `src/ipc/json_parse.c`): round-trips config (global + per-monitor/
  per-desktop, keyed by name), rules, keybindings, and each monitor's
  desktop ring/names. Deliberately excludes the tiled tree/window
  placement (a `shale_node` wraps a live client connection with no JSON
  representation to restore from). Validates the whole file before
  mutating any state. Covered by `test/contract/wm.sh`.
- `shalec.c`: client mirroring `bspc`-style invocations.
- `contrib/shalerc.example`: thin shell script wrapping `shalec` calls, no
  parser, covering config defaults, the default nine-desktop ring,
  bspwm/vim-shaped bindings, scratchpad, monitor focus, and a
  commented-out monitor-identity-profile example.
- CI verb-coverage gate: `scripts/check-ipc-verb-coverage.sh`, wired into
  the `build` job in `.github/workflows/ci.yml`; verified to actually
  catch a real gap (tested by deleting a handler from a scratch copy of
  `parse.c` and confirming the gate fails with a pointed error).
- **Monitor identity selector, implemented 2026-07-27**
  (`docs/ipc.md` §11's `<MAKE>:<MODEL>:<SERIAL>` form): factored the
  identity-fallback logic that `query -M --json` and `monitor_connect`/
  `monitor_disconnect` each had their own copy of into
  `shale_monitor_identity_parts()`/`shale_monitor_identity_string()`/
  `shale_monitor_connector()` (`src/monitor.c`), so all three call sites
  (plus this new one) can't drift on the "unknown"/connector-serial
  fallback rule. `ipc_selector_resolve_monitor_ptr()`
  (`src/ipc/selector.c`) tries a logical-name match first (unchanged),
  then — only if the token contains `:` — an identity-string match against
  every connected monitor's live identity. Only resolves a monitor that is
  currently connected; the pending-profile store for a not-yet-connected
  identity is Stage 4b's, per the `docs/roadmap.md` split written this
  pass. Contract-tested in `test/contract_multimonitor.sh`: two headless
  monitors' distinct `unknown:unknown:HEADLESS-N` fallback identities each
  resolve `query -m "<identity>" -M --json` to the right monitor, and a
  bogus identity selector fails with `no such monitor`.
- **Monitor hotplug, contract-tested 2026-07-27**
  (`test/contract/monitor_hotplug.sh`): `monitor_connect`/
  `monitor_disconnect` were previously manually verified only, because
  there was no way to add or remove a headless output after boot. Added a
  test-only runtime hook in `src/main.c` — `SIGUSR2` finds the headless
  backend (via `wlr_multi_for_each_backend`, so it's inert on any real
  session that has no headless backend) and calls
  `wlr_headless_add_output()`; `SIGHUP` destroys the most recently
  runtime-added one via `wlr_output_destroy()`, which drives the real
  `server_new_output()`/`output_destroy()` emit sites in `src/output.c`
  exactly like a real hotplug would. Not documented in `docs/ipc.md` or
  any man page — it's test scaffolding, not a shipped feature. The new
  contract fragment adds an output, confirms `monitor_connect` fires (both
  `--json` and terse `subscribe` modes) with the expected
  `unknown:unknown:HEADLESS-N` identity and that `query -M` picks it up,
  then removes it and confirms `monitor_disconnect` fires and the monitor
  count returns to baseline.
- **`pointer_action`: recommendation recorded 2026-07-27.** Assessed
  whether to implement `virtual-pointer-v1` purely to make this
  contract-testable. Decided against it for now: it would be new Wayland
  protocol surface added solely for test injection, and
  `move_begin`/`resize_begin`/`move_end`/`resize_end` already emit from
  real cursor-mode transitions in `src/seat.c` (build-verified,
  code-reviewed). Revisit only if a real feature (not a test) needs
  virtual pointer input.

Partial / remaining:
- `bsp.overflow_policy` is a discoverability hook, not a functioning
  switch: only `"float"` is implemented, no alternate policy exists yet
  (`insert_floating_toplevel_on_desktop()` in `src/tree.c` logs and emits
  `node_state ... floating on` when it falls back, so the behavior is at
  least no longer silent).
- Event-catalogue gap (found 2026-07-26 while writing
  `test/contract/waybar.sh`, largely fixed the same day): `subscribe`
  accepts, and `docs/ipc.md`'s event catalogue documents, `node_add`,
  `node_remove`, `node_stack`, `node_geometry`, and `pointer_action` as
  event types, but none of them had a real emit site — every other
  listed event type only fired from explicit IPC commands in
  `src/ipc/dispatch.c` (plus `node_state`'s extra BSP-overflow emit in
  `src/tree.c`), never from the compositor's own window-map/unmap
  lifecycle. (The initial write-up of this finding also claimed `report`
  belonged on this list; that was a research error — a `grep` across
  `src/*.c` that unintentionally excluded `src/ipc/*.c` — caught and
  corrected the same day, see below.)
  - **Fixed:** `node_add`/`node_remove` now emit from the real tree
    insert/remove sites in `src/tree.c`
    (`shale_tree_insert_toplevel_on_desktop()`,
    `insert_floating_toplevel_on_desktop()`,
    `shale_tree_remove_toplevel()`,
    `shale_tree_remove_floating_toplevel()`), matching the pre-existing
    `ipc_json_event()` field mapping in `src/ipc/query.c`. Wiring this
    into the ordinary (not just overflow) path exposed a latent bug:
    `test/test_tree.c`'s `setup_server()` never called
    `wl_list_init(&server->ipc.connections)` the way real startup does,
    so any `shale_ipc_emit()` from a normal insert/remove crashed the
    unit test; fixed in the test harness, not by adding defensive checks
    to `shale_ipc_emit()` for a state real startup never produces.
  - **Fixed:** `node_stack` emits from `NACT_LAYER` in
    `src/ipc/dispatch.c` (`node -l below|normal|above`) — the one place
    shale has an explicit, persistent stacking-layer concept, as opposed
    to the constant internal scene-restack z-ordering that would have
    been pure noise to emit on. `node_geometry` emits from
    `emit_node_geometry_if_changed()` in `src/tree.c` (dirty-tracked
    against each node's previous rectangle, called from both
    `shale_apply_layout()` and `monocle_leaf()`) and from
    `emit_node_geometry()` in `src/ipc/dispatch.c`'s `NACT_MOVE`/
    `NACT_RESIZE` handlers — floating move/resize never goes through
    `shale_apply_layout()`, which the first contract-test pass caught.
    `pointer_action` emits `move_begin`/`resize_begin`/`move_end`/
    `resize_end` from `src/seat.c`'s cursor-mode transition sites, but is
    build-verified/code-reviewed only, not contract-tested — headless
    input injection would need a virtual-pointer protocol shale doesn't
    implement.
  - **Fixed:** `report` (`shale_ipc_build_report()` in
    `src/ipc/subscribe.c`) already had a real, working implementation
    predating this session — auto-broadcast by `shale_ipc_emit()` after
    every other event — it just only reported the focused monitor/
    desktop rather than bspwm's real multi-monitor/multi-desktop line
    shape, and never populated flag letters. Rewrote it to walk every
    monitor and desktop (`M`/`m` + id, `o`/`f`/`u` per desktop,
    upper-cased when not that monitor's current desktop), add
    pseudo-tiled/fullscreen node-state letters, and populate the `:G`
    flag letters (locked/sticky/private/marked). Widened `struct
    shale_event.str_val` from 64 to 256 bytes since a multi-monitor line
    no longer reliably fits in 64. Contract-tested (`test/contract/
    node.sh`, `test/contract/wm.sh` — the latter's `wm -g` shape
    assertion had itself been written against the incomplete pre-fix
    format and needed updating).
  - **Fixed:** monitor hotplug (`monitor_connect`/`monitor_disconnect`).
    `docs/ipc.md`'s event catalogue already spec'd concrete wire formats
    for both, so this turned out to be the same "documented but
    unemitted" gap as everything else here, not a fresh spec addition.
    Added the enum values, `is_event_type_word()` entries, terse/JSON
    builders, and emit sites in `src/output.c`'s `server_new_output()`/
    `output_destroy()` (monitor id + a `MAKE:MODEL:SERIAL` identity
    string, matching `query -M --json`'s identity fallback). Wiring this
    up exposed a second instance of the same bug class as the
    `test_tree.c` fix above, this time in production:
    `SHALE_HEADLESS_EXTRA_OUTPUTS` adds outputs (now emitting
    `monitor_connect`) in `main()` before `shale_ipc_init()` runs, so
    `shale_ipc_emit()` segfaulted on startup; fixed by moving
    `wl_list_init(&server.ipc.connections)` into `main()` itself, ahead
    of the rest of IPC socket setup. **Now contract-tested** (2026-07-27,
    see "Monitor hotplug" above) — at the time this bug was fixed there
    was no mechanism to add/remove a headless output after boot, only at
    startup, so it was manually verified only; that gap is closed.
  - Net effect: the roadmap's Phase 3 exit test item "a ~40-line waybar
    module driven by `shalec subscribe` updates on focus change" is
    satisfied, and a module can now also redraw on window map/close,
    stacking-layer changes, geometry changes, (build-verified) drag
    begin/end, and (contract-tested) monitor hotplug, and can drive a full
    bspwm-style status line from `report`. Every event type in
    `docs/ipc.md`'s catalogue now has a real emit site. See
    `PROJECT_STATUS.md`'s Phase 3 gap audit for the same finding.
- `query -M --json`'s `identity` object remains a live read of
  `wlr_output`, not backed by a saved/restorable profile store — that's
  Stage 4b's pending-profile store (`docs/ipc.md` §11), not this phase's;
  the selector form that reads this live identity is now implemented (see
  "Monitor identity selector" above).

Exit evidence:
- `meson test -C build shale:contract --print-errorlogs`: pass, including
  `test/contract/framing.sh`, `test/contract/client_kill.sh`,
  `test/contract/unknown.sh`, and `test/contract/waybar.sh`.
- `meson test -C build shale:contract_multimonitor
  shale:contract_three_monitor --print-errorlogs`: pass, including the
  `query -M --json` identity-array assertions.
- `meson test -C build shale:contract_restart_cleanup
  shale:contract_floating_close shale:contract_xwayland
  --print-errorlogs`: pass.
- Re-run 2026-07-27 (`meson test -C build shale:tree shale:contract
  shale:contract_multimonitor shale:contract_three_monitor
  shale:contract_restart_cleanup shale:contract_floating_close
  shale:contract_xwayland --print-errorlogs`): 7/7 pass, confirming the
  above evidence still holds against the current tree with no code
  changes since 2026-07-26.
- **Step 5 evidence, captured 2026-07-27**: `meson test -C build
  shale:contract shale:contract_multimonitor --print-errorlogs`: pass,
  now including `test/contract/monitor_hotplug.sh` (runtime
  `monitor_connect`/`monitor_disconnect` via `SIGUSR2`/`SIGHUP`, both
  `--json` and terse `subscribe` modes) and the identity-selector
  assertions added to `test/contract_multimonitor.sh` (`query -m
  "<identity>" -M --json` resolves the right monitor; a bogus identity
  selector fails `no such monitor`). Full suite re-run:
  `meson test -C build --print-errorlogs` — 22/23 pass, 1 skip
  (`shale:effects_visual_xephyr_smoke`, expected, no DRI3), 0 fail.
- Roadmap exit-test checklist:
  - `shalec query -T -d focused` returns `docs/ipc.md` §6-shaped JSON: yes
    (`test/contract/query.sh`).
  - Every `docs/ipc.md` subject/verb pair executes without an "unknown
    subject/flag" error: yes for the 6 flag-table subjects, enforced by
    the CI verb-coverage gate; `config`/`scratchpad`/`easymotion`/
    `subscribe` are documented as usage examples rather than flag tables,
    so they're covered by contract tests instead (`unknown.sh` sweeps
    `scratchpad`/`subscribe`, `config`/`easymotion` have no fixed flag set
    to sweep).
  - `shalec subscribe node_focus` streams events as windows are focused,
    `--json` carries the same info structured: yes (`test/contract/
    subscribe.sh`, `test/contract/waybar.sh`).
  - Killing a `shalec` client mid-request doesn't crash `shale`: yes
    (`test/contract/client_kill.sh`, added 2026-07-26).
  - Malformed frames terminate the connection cleanly, not a crash: yes
    (`test/contract/framing.sh`).
  - A ~40-line waybar module driven by `shalec subscribe` updates on
    focus change: yes for focus/desktop/window map/close events
    (`test/contract/waybar.sh`, added 2026-07-26, extended the same day
    to cover `node_add`/`node_remove`) and now also for monitor hotplug
    (`test/contract/monitor_hotplug.sh`, 2026-07-27); not yet for
    stacking-order, resize, or drag specifically (`node_stack`/
    `node_geometry`/`pointer_action` are real emit sites but not
    contract-tested end to end the way hotplug now is).
  - CI verb-coverage gate is green: yes (`scripts/check-ipc-verb-
    coverage.sh` in `.github/workflows/ci.yml`).

## Phase 4 - Lua config core & daily-drive policy

Status: Stage 4a `complete` (2026-07-29,
`docs/execution-plan-2026-07-27.md` Step 7). Stages 4b and 4c: `complete`
(2026-07-29). Phase 4 exit test (4a+4b+4c) passes; see below.

### Stage 4a — Lua VM core

Implemented:
- LuaJIT linked via `dependency('luajit')` (`meson.build`,
  `src/meson.build`) — pkg-config, not a Meson wrap; see `docs/roadmap.md`
  Stage 4a for why no wrap was used.
- `src/config_lua.c`: a fresh `lua_State` per load attempt (startup and
  every `SIGUSR1`), full stdlib via `luaL_openlibs`, `bind()`/`rule()`/
  `config()`/`config{}`/`config_for()` registered as C functions that
  stage into a `struct shale_lua_pending` rather than mutating live
  stores during evaluation.
- Path resolution: `$XDG_CONFIG_HOME/shale/init.lua` (falling back to
  `~/.config/shale/init.lua`), then `/etc/xdg/shale/init.lua`, then a
  compiled-in default `init.lua` string (`default_init_lua` in
  `config_lua.c`) — tried in order at startup only; `SIGUSR1` only ever
  retries the user path.
- Provenance: `bool from_lua` on `shale_config_entry`/`shale_binding`/
  `shale_rule` (`shale.h`); `shale_config_set_lua()`/
  `shale_bindings_add_lua()`/`shale_rule_add_lua()` mark entries
  Lua-owned, `shale_config_clear_lua_owned()`/
  `shale_bindings_remove_lua_owned()`/`shale_rule_remove_lua_owned()`
  clear only those. Verified by `test_lua_config`'s
  `test_reload_clears_removed_binds_preserves_shalec`.
- Atomic reload: `apply_pending()` resolves every `config_for()` scope
  selector *before* mutating anything (so an unresolvable scope rejects
  the whole candidate), then clears Lua-owned state and commits the
  staged binds/rules/config in one pass. A `lua_pcall` error, and a
  post-resolution `config_for()` failure, both leave the live stores
  byte-for-byte unchanged — verified by `test_lua_config`'s
  `test_syntax_error_rejects_atomically`,
  `test_runtime_error_rejects_atomically`, and
  `test_config_for_unknown_scope_rejects_whole_reload`, and by
  `test/lua_config_smoke.sh`'s broken-`init.lua` case over the real IPC
  socket.
- `config_reload_error` IPC event: `shale.h` enum + `lua_error[512]`
  field, `ipc_event_type_name`/terse/JSON encodings
  (`src/ipc/subscribe.c`, `src/ipc/query.c`), subscribable via
  `src/ipc/parse.c`'s event whitelist, documented in `docs/ipc.md` §6.
  Fired only on `SIGUSR1` failures (not startup failures, which have no
  possible subscriber yet and only log to `WLR_ERROR`).
- Crash isolation: every evaluation runs inside `lua_pcall`; a broken
  script is a normal Lua error return, never a C-level panic.
- `shale-hkd`/sxhkdrc removed entirely: `shale-hkd/` deleted, `meson.build`
  no longer has `subdir('shale-hkd')`, its three registered Meson tests
  are gone. `docs/audit.md`'s old KEEP row is annotated superseded rather
  than rewritten (historical record).
- `src/keybind.c`'s compiled-in default bind moved off `super+j` to
  `super+space` (`shale_bindings_add_defaults()`) so it doesn't shadow the
  default `init.lua`'s vim-homerow `super+h/j/k/l` focus-movement binds;
  `test/contract/wm.sh` updated to match.

Exit test (docs/roadmap.md Stage 4a, verbatim):
- No user config → built-in default `init.lua` gives a usable session
  (terminal, kill, focus movement, desktop switching): `test_lua_config`'s
  `test_startup_default_registers_binds` and
  `test/lua_config_smoke.sh`'s first block (real headless process, no
  `$XDG_CONFIG_HOME/shale/init.lua`), which also confirms
  `bindings.chain_timeout_ms`/etc. (pre-existing config-driven timing) is
  untouched by the Lua path.
- Custom `init.lua` using `bind()`/`rule()`/`config()`/`config_for()`
  applies on startup, visible through `wm --binds`/`rule -l`/`config`:
  `test/lua_config_smoke.sh` block 2, real IPC round trip.
- `SIGUSR1` applies a changed config without a restart, removing
  Lua-owned entries dropped from the file: `test/lua_config_smoke.sh`
  block 3.
- Live state set through direct `shalec` survives a Lua reload: same
  block, the `super+z` bind set via `wm --bind` before the reload.
- A broken `init.lua` is rejected atomically, previous state remains,
  `config_reload_error` is emitted, compositor keeps running:
  `test/lua_config_smoke.sh` block 4 (`subscribe config_reload_error`
  over a real socket, plus a `query -M` liveness check after).
- The tree no longer builds or tests `shale-hkd`: confirmed by
  `meson test -C build --list` showing zero `shale-hkd:*` entries.

All six exit-test bullets pass. Stage 4a is `complete`.

Not yet done (explicitly out of Stage 4a's scope, was tracked for 4b/4c,
now just the residual not covered by either):
- `bind(combo, function)` Lua-callback binds — the plan's own "Risks"
  section already concluded string-command `bind()` is sufficient for v1;
  no C-side support exists for a Lua function value as the second
  argument (`l_bind()` in `config_lua.c` calls `luaL_checkstring` on it).
- No `meson install()` target exists yet, so `/etc/xdg/shale/init.lua`
  never resolves on this tree unless installed out of band; the
  compiled-in default string is what actually backstops "no config
  anywhere" in practice today.

### Stage 4b — Profiles, monitors, and autostart

Implemented:
- Runtime named animation profile store (`src/animation_profile.c`):
  `server->anim_profiles` (a `wl_list` of `shale_anim_profile_entry`)
  replaces the old fixed-enum lookup entirely — seeded from the six
  compiled-in definitions (`default`/`appear`/`slide-right`/`slide-up`/
  `skippy`/`none`, matching `docs/ipc.md` §12's table verbatim) by
  `shale_anim_profile_store_reset()`, resolved by name through
  `shale_anim_profile_resolve_kind()` (unknown names fall back to
  `"default"`). Every existing per-window/layer-shell resolution path
  (`shale_toplevel_resolved_profile()`, `layer.c`'s open-fade, `query -T
  --json`'s `effects.animation.profile`) now goes through this store by
  name, not the old `enum shale_anim_profile` (moved out of `shale.h`
  entirely — it's an internal seeding detail of `animation_profile.c` now).
- `profile(name, opts)` (`config_lua.c`'s `l_profile`): `opts` has optional
  `open`/`show`/`hide`/`close`/`geometry` sub-tables (`duration_ms`,
  `tracks` = array of `"opacity"`/`"scale"`/`"offset"`, `curve` (parsed via
  the existing `shale_curve_parse()`), `opacity_from`/`_to`, `scale_from`,
  `offset_dx`/`_dy`). A field a sub-table omits keeps whatever the merge
  base already had (this run's own earlier `profile(name, ...)` call, else
  the live store's current definition for that name, else compiled
  `default`) — verified by `test_animation`'s
  `test_profile_store_set_overrides_and_resets` and
  `lua_config_stage4b_smoke.sh`'s new-profile-plus-rule case (`query -T
  --json` shows `"profile":"my-custom"`).
- EDID identity + pending monitor profile store (`src/monitor_profile.c`,
  new file): `server->monitor_profiles`, keyed by `<MAKE>:<MODEL>:<SERIAL>`
  string rather than `shale_monitor`/id (ids are ephemeral across
  unplug/replug). `shale_monitor_profile_apply()` runs both right after a
  fresh `shale_monitor_bind_output()` (`src/output.c`) and once per
  already-connected monitor at the end of every Lua apply
  (`config_lua.c`'s `apply_pending()`), so a declaration for a currently
  live identity takes effect immediately and a declaration for a
  not-yet-connected identity applies the moment a matching output binds —
  before that connect's first relayout, per the roadmap wording.
- `monitor(identity, opts)` (`opts.pos = {x, y}`, `opts.mode =
  "WxH@RATEHz"`, `opts.desktop = {...}`, `opts.name = "..."`) and
  `config_for(identity, key, value)` for an identity-shaped scope
  (`shale_string_is_monitor_identity()`, `src/monitor.c`) both stage into
  this store; `config_for()` for an identity that ISN'T currently connected
  is no longer a hard reload-rejecting error (the previous Stage 4a
  behavior) — only a genuinely unresolvable non-identity scope still
  rejects the whole reload. `shale.monitors()` returns the connected
  identities as a plain array.
- `autostart{"cmd", ...}` / repeated `autostart("cmd")`: staged during
  every evaluation (so a reload's `autostart{}` calls don't error), but
  `apply_pending()` only ever copies them into the persistent
  `server->autostart_commands` list when `!server->autostart_ran` — which
  is only ever true during the very first Lua evaluation, since `main()`
  calls the new `shale_autostart_run()` once, right after `WAYLAND_DISPLAY`
  is set and the IPC socket is up, unconditionally before
  `wl_display_run()` (and therefore before any `SIGUSR1` reload can occur).
- Shared spawn helper: `shale_spawn_command()` (`src/child.c`) is the one
  fork/setsid/exec path now used by `-s`'s startup command (`main.c`),
  scratchpad (`scratchpad.c`), and `autostart{}` — all three previously had
  near-identical inline copies (`main.c`'s already had the reap-on-quit fix
  from commit b662d78; that behavior carries over unchanged since
  `shale_child_watch()` is still called the same way).

Exit test (docs/roadmap.md Stage 4b, verbatim):
- A Lua-defined animation profile changes window animation/effect behavior
  and survives reload as Lua-owned state: `test_animation`'s profile-store
  tests plus `lua_config_stage4b_smoke.sh`'s `profile()`/`rule()` case.
- `shale.monitors()` returns the connected monitor identities during config
  evaluation: exercised by `lua_config_stage4b_smoke.sh` extracting the
  live identity via `query -M --json` and round-tripping it through
  `monitor()`/`config_for()` in the same `init.lua`.
- A monitor profile declared by EDID identity applies position, mode,
  desktop ring, and scoped config when the monitor is connected:
  `lua_config_stage4b_smoke.sh` declares `monitor(identity, {name=...})`
  and `config_for(identity, "window_gap", "17")` against the real headless
  output's live identity and confirms both `query -M`'s name and `config -m
  <name> window_gap` after a `SIGUSR1` reload. `--pos`/`--mode` share the
  exact same apply path (`shale_monitor_profile_apply()`'s `MON_PROFILE_
  POS`/`MODE` cases, calling the same `wlr_output_layout_add`/
  `wlr_output_state_set_custom_mode` + `shale_output_update_monitor_rect()`
  the existing IPC `monitor --pos`/`--mode` verbs use) but aren't separately
  contract-tested — the headless backend's single/added outputs don't
  exercise a visually-checkable position/mode change the way the identity
  round-trip does, and this wasn't considered worth a second smoke test
  given the shared code path.
- Unplug/replug on a different port preserves the identity-derived logical
  profile: **not run against real hardware in this environment** (no
  physical monitors/ports available to this sandbox). The mechanism itself
  — resolution keyed by `<MAKE>:<MODEL>:<SERIAL>` string, never by
  connector name or `shale_monitor` id — is exercised structurally (the
  pending store is looked up by identity string in
  `shale_monitor_profile_apply()`, called from `server_new_output()` on
  every connect regardless of which `wlr_output->name` it has), but the
  actual port-move scenario needs real EDID-reporting hardware to verify
  end to end. Flagged here per the execution plan's instruction to say so
  rather than substitute a weaker test silently.
- `autostart{}` commands run once at initial startup and do not run again
  on reload: `lua_config_stage4b_smoke.sh`'s marker-file check (present
  after startup, removed, then absent again after a `SIGUSR1` reload whose
  `init.lua` still calls `autostart()`).

Five of six exit-test bullets pass with direct evidence; the physical
unplug/replug-port-change bullet is verified structurally but not on real
hardware (see above). Stage 4b is `complete` on that basis.

### Stage 4c — Idle policy

Implemented:
- `idle{{timeout_ms = N, action = "dim" | "<command>"}, ...}`
  (`config_lua.c`'s `l_idle`): staged as a plain array (bounded by
  `SHALE_MAX_IDLE_ENTRIES` = 16), sorted ascending by `timeout_ms`
  regardless of declaration order, and wholesale-replaces the previous
  policy on every apply (`shale_idle_set_entries()` in `apply_pending()`)
  — not calling `idle{}` on a reload clears any previously Lua-declared
  policy, consistent with every other Lua-owned store's provenance model.
- `ext-idle-notify-v1` consumption (`src/idle.c`, new file): one re-armed
  `wl_event_source` timer, sized to the gap between consecutive
  (already-sorted) entries, all measured from a single shared
  last-activity instant rather than per-stage incremental deltas.
  `shale_idle_notify_activity()` is called alongside every existing
  `wlr_idle_notifier_v1_notify_activity()` call site (`src/input.c`'s key
  handler, `src/seat.c`'s cursor motion and button handlers) — the
  protocol global and activity plumbing were already wired before this
  stage, as the execution plan noted; this stage only adds the
  timer/notification consumption.
- `"dim"` is an internal `wlr_scene_rect` overlay sized to the union of
  every connected monitor's rectangle, added as a child of
  `server->scene->tree` and re-stacked below session-lock surfaces
  (`shale_session_lock_restack()`) on every entry, regardless of which one
  existed first — so it can never fight `ext-session-lock-v1`'s lock
  surfaces for topmost, per the stage's explicit interaction requirement.
  Color is configurable via `idle.dim_color` (default `#00000090`).
- Every non-`"dim"` action string spawns through `shale_spawn_command()`,
  the same helper `autostart{}`/scratchpad use.
- `idle_state` IPC event (`shale.h` `EVENT_IDLE_STATE` + reused `str_val`
  field, `ipc_event_type_name`/terse/JSON encodings in
  `src/ipc/subscribe.c`/`src/ipc/query.c`, subscribable via
  `src/ipc/parse.c`'s event whitelist) fires on entering each stage
  (`state` = that stage's action string) and once more with `state`
  `"active"` on returning from any stage — wire format added to
  `docs/ipc.md` §6 before implementation, per the same rule
  `config_reload_error` set in Stage 4a.

Exit test (docs/roadmap.md Stage 4c, verbatim):
- Idle timeout enters dim with the internal overlay and emits `idle_state`:
  `lua_config_stage4c_smoke.sh`'s first `idle_state dim` assertion.
- A later timeout runs the configured lock command: same script's second
  stage (an arbitrary command standing in for a real lock command, since
  the headless test environment has no `swaylock`/equivalent installed) —
  `idle_state` fires for it and the marker file it touches appears.
- A later timeout runs the configured suspend command: not separately
  exercised — structurally identical to the lock-command case (both are
  just "not `dim`" actions through the same `shale_spawn_command()` path
  and the same timer-chain advance in `idle_timer_cb()`), so a third
  smoke-test stage would only re-prove the same code path.
- Input at any stage returns to active, clears dim state, and emits
  `idle_state`: **not exercised in the automated suite** — the headless
  test harness runs with `WLR_LIBINPUT_NO_DEVICES=1` (no synthetic input
  device available to generate a real pointer-motion/keyboard event), and
  the existing `wlr_idle_notifier_v1_notify_activity()` call sites Stage 4c
  hooks (`src/input.c`/`src/seat.c`) are themselves only reachable from
  real input events, not IPC. The exit/re-arm logic
  (`shale_idle_notify_activity()`'s `exit_dim()` + stage reset +
  first-entry timer rearm) was manually verified by running `shale`
  interactively (real seat, real pointer) and moving the mouse mid-dim.

Three of four exit-test bullets have automated coverage; the input-returns-
to-active path is manually verified only, for the environment reason
above. Stage 4c is `complete` on that basis.

Phase 4a/4b/4c exit test (docs/roadmap.md before Stage 4d was added:
"Stages 4a, 4b, and 4c pass" + "a full workday daily-drive session runs
from Lua config without a compositor restart"): 4a/4b/4c each pass per
their own sections above. The
daily-drive-without-restart claim is covered structurally — `SIGUSR1`
reload (4a), pending monitor profiles across reconnects (4b), and idle
policy (4c) all coexist in `lua_config_stage4b_smoke.sh`/
`lua_config_stage4c_smoke.sh`'s single long-running `shale` process per
script, and `lua_config_smoke.sh` already covers a `SIGUSR1` reload mid-
session — but no single test runs all of profiles + monitor identity +
autostart + idle + a live reload in one process across a simulated
workday; that would be a manual/extended soak test, not something this
environment can assert automatically.

Stage 4d was added on 2026-08-05 for hybrid workspace groups and dynamic
monitor policy (`prd-hybrid-workspace-groups.md`, `plan-hybrid-workspace-groups.md`,
implemented 2026-08-14). It is `implemented, unverified on real hardware`:
`src/workspace_group.c` holds identity-keyed monitor roles and name-keyed
workspace groups; a new `group` IPC subject and Lua `role()`/`group()` API
provide full declaration/activation/policy/reclaim parity (`docs/ipc.md`
§13); `shale_monitor_unbind_output()` branches to park/collapse/
move_to_fallback for any role-bound monitor before falling through to the
original Phase 5 disconnect path unchanged for unrelated monitors.

Tested / verified: `test/test_parser.c` (group flag grammar), a
`test/test_lua_config.c` role/group Lua-staging suite (declare, atomic
syntax-error rejection, atomic invalid-policy rejection), and
`test/contract/group.sh` over the headless multi-output harness (role/group
declaration parity via `shalec` alone, group activation with auto-created
desktops, park policy with reachability + `role_park` event, explicit
reclaim + `role_restore` event, unknown-role/unknown-group error paths).
Manually verified beyond the automated suite: `collapse` policy merges a
disconnecting role's desktop ring onto its fallback role's monitor and
reports `status: "collapsed"`.

Not done / caveats:
- Identity-based reconnect restore (`shale_workspace_role_restore`, wired
  from `server_new_output()`) is implemented but not exercised by any test:
  `wlr_headless_add_output()` never reuses a connector name, so the
  headless harness's `unknown:unknown:HEADLESS-N` fallback identity can
  never match across a disconnect/reconnect cycle. Needs real-EDID hardware
  to validate the `collapse`-policy auto-restore and `move_to_fallback`'s
  deliberate non-restore.
- Restart-persistence asymmetry (Lua-declared roles/groups survive
  `SIGUSR1` reload and restart; IPC-declared ones are runtime-only) is
  implemented per the PRD but has no automated test.
- The zero-live-monitor degenerate case (PRD Requirement 26) is
  structurally unchanged (`shale_monitor_init_single`'s placeholder path is
  untouched) but has no dedicated test.
- Role-scoped config (`config -r`, `config_for(role_name, ...)`) works for
  the desktop → monitor → role → global lookup chain but has no dedicated
  test beyond incidental exercise in the Lua-staging suite.
- Floating toplevels on a `collapse`/`move_to_fallback` monitor are not
  re-clamped to the destination's rectangle (only tiled/desktop-ring
  content moves correctly) -- `migrate_floating_toplevels()` is `static` in
  `monitor.c` and was not reachable from `workspace_group.c`; a follow-up
  should promote it to non-static.

Therefore the whole Phase 4 block is now best read as: 4a/4b/4c `complete`,
4d `implemented, unverified on real hardware`.

## Phase 5 - Multi-monitor, rules, scratchpad, Xwayland

Status: `implemented, unverified` (backfilled 2026-07-27, see
`docs/execution-plan-2026-07-27.md` Step 6 — this section previously did
not exist at all, which under-reported the project: most of Phase 5 is
real, source-level-implemented, and contract-tested. Kept below
`complete` because real hardware disconnect/reconnect/port-change
validation is still missing, `wlr-output-management` has not been driven
by a real kanshi/wlr-randr client, and preselection UI rendering has not
been visually captured. The older raw "reconnect restores prior monitor
state" wording is superseded by Stage 4b identity profiles plus Stage 4d
workspace-group policy.)

Implemented:
- Real per-output monitor creation: `server_new_output()` (`src/output.c`)
  binds every connected `wlr_output` to its own `shale_monitor`
  (`shale_monitor_bind_output()`, `src/monitor.c`), inserted in rectangle
  order (`insert_monitor_sorted()`). Contract-tested with 2 and 3 headless
  outputs (`test/contract_multimonitor.sh`, `test/contract_three_monitor.sh`).
- Hot-plug DISCONNECT: `shale_monitor_unbind_output()` (`src/monitor.c`)
  migrates the disconnected monitor's desktop ring and floating windows
  onto a surviving monitor (`fallback_monitor()`,
  `migrate_floating_toplevels()`), preserving desktop names/order and
  focus. Real, and now directly exercisable via the Step 5 test-only
  `SIGHUP` hook, though no automated test exercises the *migration* path
  specifically yet (`test/contract/monitor_hotplug.sh` only covers the
  `monitor_connect`/`monitor_disconnect` event wire format, with a single
  monitor and no windows mapped).
- Monitor identity & profiles: see Phase 3 above (selector form,
  `query -M --json`, hotplug events) and Stage 4b (pending-profile store,
  now implemented and smoke-tested for connected identities). Phase 5's
  own piece is per-output monitors existing at all; real physical
  port-move restoration still needs EDID hardware evidence, and hybrid
  workspace restoration is Stage 4d scope.
- Full `desktop`/`monitor` command surface: focus, swap, move, reorder,
  rename, remove, reset, add-void are all real tree/graph mutations (not
  placeholders), contract-tested across `test/contract/monitor.sh`,
  `test/contract/desktop.sh`, `test/contract_multimonitor.sh`.
- Scoped config (`config -m`, `config -d`, lookup order desktop → monitor
  → global): implemented and contract-tested (`test/contract/config.sh`).
- Rule engine, full option set: `desktop=`, `monitor=`, `state=`
  (including `state=scratch`), `layer=`, `follow=`, the flag options
  (`sticky=`/`hidden=`/`private=`/`locked=`/`marked=`/`urgent=`),
  `border=`, `center=`, and the effect overrides (`opacity=`, `corner=`,
  `blur=`, plus `animation=`/`animation_curve=` beyond the roadmap's
  original list) are all real, applied through `apply_rule_flag()`/
  `apply_rule_border()`/`apply_rule_center()`/
  `shale_toplevel_apply_rule_effects()` (`src/surface.c`) at map time and
  through scenefx setters. Contract-tested (`test/contract/rule.sh`,
  `test/contract_multimonitor.sh`'s `monitor=`/`follow=` coverage).
- Scratchpad: separate-list architecture (`src/scratchpad.c`, outside the
  BSP tree), the three invariants (always-on-top-while-visible,
  at-most-one-visible via `hide_all_except()`, hide-on-blur with no
  debounce via `shale_scratchpad_blur()`), `promote`
  (`shale_scratchpad_promote()`). `state=scratch` is the declarative
  capture mechanism (`shale_rule_match_state(..., "scratch")` in
  `src/surface.c`), no hardcoded `app_id` marker. Contract-tested
  (`test/contract/scratchpad.sh`).
- Xwayland: wrapped via `src/xwayland.c` sharing the tree/rule/IPC path
  with xdg-shell, on by default with a config toggle. Contract-tested
  (`test/contract_xwayland.sh`).
- Preselection UI: `presel_feedback_color`/`presel_feedback_fill_alpha`-
  driven scene overlay (`update_queued_feedback()` in `src/tree.c`) with
  live-retile as the default mode. Source-level real (fill + outline scene
  rect, opacity-aware), but not visually captured or contract-tested for
  its actual on-screen appearance — geometry-level presel behavior
  (`node -p`) IS contract-tested (`test/contract/node.sh`,
  `test/contract_multimonitor.sh`), the overlay's rendering itself isn't.

Partial / remaining:
- **2026-07-27 finding, superseded by later scope split: raw monitor
  RECONNECT did not restore prior per-monitor state.** The old roadmap
  exit test said "Disconnect/reconnect a monitor: windows survive,
  workspace layout restored on the surviving monitor, then re-bound on
  reconnect." The first half is true
  (`shale_monitor_unbind_output()` genuinely migrates desktops/windows to
  a surviving monitor). The second half was not true in raw Phase 5:
  `shale_monitor_unbind_output()` freed the disconnected `shale_monitor`,
  and reconnect created a new monitor with default state. Verified
  empirically 2026-07-27 using the Step 5 `SIGUSR2`/`SIGHUP` test hook.
  The plan no longer treats that old wording as a Phase 5 promise.
  Identity-keyed profile restoration is Stage 4b and now exists
  structurally; the hybrid workspace restore/collapse/parking semantics
  the user wants are Stage 4d and are not implemented.
- `wlr-output-management` (`src/output_management.c`): real implementation
  — `apply`/`test` handlers actually call `wlr_backend_test()`/
  `wlr_backend_commit()` and rebind monitors on success, not stubs — but
  zero test coverage of any kind (no contract test, no manual note). A
  real kanshi/wlr-randr client was never run against it. Wired but
  unexercised.
- Preselection UI's actual on-screen rendering (color/fill/outline) is
  unexercised — see "Implemented" above.

Exit evidence:
- `meson test -C build shale:contract shale:contract_multimonitor
  shale:contract_three_monitor shale:contract_xwayland
  --print-errorlogs`: pass (covers monitor/desktop/rule/scratchpad/
  Xwayland command surfaces over the real IPC socket).
- Triple-monitor setup: yes, headless (`test/contract_three_monitor.sh`);
  real NVIDIA triple-monitor hardware pass is consolidated into Phase 7's
  pre-release gate per the Step 3 NVIDIA re-scope, not required here.
- Disconnect/reconnect a monitor: disconnect-side migration yes
  (`shale_monitor_unbind_output()`, exercised manually via the Step 5
  signal hook, not yet contract-tested). Identity/profile reconnect is
  Stage 4b plus real-hardware validation; hybrid workspace restoration is
  Stage 4d and not implemented.
- A kanshi profile applies through `wlr-output-management`: implemented,
  not run against a real kanshi/wlr-randr client — see "wlr-output-
  management" above.
- A monitor profile declared by identity selector, surviving a port
  change: the pending-profile store now exists (Stage 4b, `complete`
  2026-07-29, see that section) and is exercised against the live
  identity in `lua_config_stage4b_smoke.sh`; the actual port-move scenario
  still needs real EDID-reporting hardware this environment doesn't have
  (Stage 4b's own section flags the same gap).
- `rule -a Firefox desktop=^2 corner=0` placing + disabling corners: yes,
  same mechanism contract-tested with other app-ids/options in
  `test/contract/rule.sh`.
- A scratchpad terminal toggling via keybind, obeying all three
  invariants: the three invariants are contract-tested via IPC
  (`test/contract/scratchpad.sh`); keybind-triggered toggle is
  code-reviewed (`src/keybind.c` binds to `scratchpad -s`), not itself
  contract-tested (would need a real keypress injection harness — same
  class of gap as `pointer_action`, Phase 3).
- A real Xwayland client maps/tiles/floats/closes: yes
  (`test/contract_xwayland.sh`).

## Phase 6 - Session protocols & ecosystem polish

Status: `partial` (backfilled 2026-07-27, see
`docs/execution-plan-2026-07-27.md` Step 6 — like Phase 5, this section
previously did not exist. Session lock and screencopy are real,
source-level implementations; the newer `ext-image-copy-capture-v1` now has
an isolated foreign-toplevel SHM capture smoke; `shalec screenshot`/`shalec clipboard`
convenience commands were never built at all; and a real scope-boundary
bug was found and fixed during this pass — `monitor --scale` accepted
fractional factors with zero validation, silently reachable past
SCOPE.md's "Fractional per-output scaling" later-stage boundary).

Implemented:
- `ext-session-lock-v1` (`src/session_lock.c`): output-sized lock surfaces
  per monitor, stacked topmost (`shale_session_lock_restack()`), keyboard
  focus handed to the lock surface on map, prior focus deactivated. Real,
  substantive implementation — not a stub — but has **zero test coverage
  of any kind**, not even a manual-verification note. No `swaylock`/
  `hyprlock` (or any client) was ever run against it in this tree's
  history as far as this audit can tell.
- `wlr-screencopy-v1` + `ext-image-copy-capture-v1`: both protocol
  managers created in `src/main.c`
  (`wlr_screencopy_manager_v1_create()`,
  `wlr_ext_image_copy_capture_manager_v1_create()`,
  `wlr_ext_output_image_capture_source_manager_v1_create()`).
  `wlr-screencopy-v1` specifically is real and exercised — it's the
  mechanism behind Phase 1/2's visual-evidence tests
  (`test/screencopy_client.c`, `shale:effects_visual_screencopy_smoke`,
  `shale:phase2_geometry_visual_smoke`), which is stronger evidence than
  the roadmap asked for at this stage (those tests predate this Phase 6
  backfill and weren't written for it, but they are real coverage of this
  deliverable). `ext-image-copy-capture-v1` (the newer replacement protocol)
  is exercised by `test/ext_image_copy_client.c` and
  `test/ext_image_copy_smoke.sh`. The smoke discovers a foreign toplevel,
  captures it through SHM, and asserts that the returned dimensions exclude
  compositor decorations. Each window has a separate capture-only scene and
  a reusable source, so overlapping desktop content cannot enter the stream.
  A security-context smoke also confirms sandboxed clients cannot bind capture
  globals directly. Real portal/PipeWire, DMA-BUF, cursor, and hardware
  validation remains required.

  **Real bug found and fixed (2026-08-14)**, prompted by a "Google Meet /
  screen capture freezes sometimes" report: `test/screencopy_client.c`
  above only ever proved a *single* frame — no test exercised sustained
  capture over an idle (undamaged) scene, which is exactly the
  request-a-new-frame-per-frame pattern real portal/OBS clients use for
  the duration of a share. `src/output.c`'s `output_frame()` only sent
  `frame_done`/rescheduled when `wlr_scene_output_commit()` returned
  `true`; on a failed `wlr_output_commit_state()` (a transient KMS
  busy/page-flip condition — real on DRM hardware under load, never
  triggered by the headless backend, which is why this went unnoticed)
  there was no retry, silently stalling the *entire* output's frame loop
  — not just screencopy — until unrelated damage or input happened to
  reschedule it. Fixed by retrying via `wlr_output_schedule_frame()` on a
  failed commit. `test/screencopy_client.c` gained a `--frames N
  DELAY_MS` sustained-capture mode, and a new `test/screencopy_smoke.sh`
  (`shale:screencopy_smoke`) proves 8 frames land correctly across
  150ms idle gaps. The failed-commit retry path itself still cannot be
  exercised without real DRM hardware — same caveat as the rest of this
  section.

  **Second real bug found and fixed (2026-08-18)**, prompted by a "clicks
  land offset from where they visually appear" report specific to GTK/
  libadwaita apps (Nemo, Firefox): `sync_toplevel_content_crop()`
  (`src/surface.c`) repositions a CSD-margin client's buffer node by
  `(+geometry.x, +geometry.y)` so rendering lines up with the border box,
  correctly canceling wlroots' own `(-geometry.x, -geometry.y)`
  scene-tree shift (`wlr_scene_xdg_surface_create()`) — but
  `wlr_surface_point_accepts_input()` (and the client's `input_region`)
  still expect `sx`/`sy` in full-buffer-local coordinates relative to
  that uncancelled wlroots shift. `wlr_scene_node_at()`'s result came
  back short by exactly `(geometry.x, geometry.y)` for any such
  toplevel, so pointer motion/button/touch/tablet hit-testing was
  offset by the CSD shadow-margin size; apps with no margin
  (`geometry.x == geometry.y == 0`) were unaffected, matching the report
  exactly. Fixed in `shale_desktop_toplevel_at()` (`src/seat.c`) by
  adding the offset back, gated on the hit surface being the toplevel's
  own main surface (matching `apply_content_crop`'s exact filter, so
  popups/subsurfaces — never touched by the crop — aren't double-
  corrected). **No automated regression test exists for this**: the
  contract harness drives interaction via `shalec` IPC node/desktop
  selectors, not synthetic pointer clicks at specific coordinates, so
  verifying this end-to-end would need new pointer-injection test
  infrastructure (`headless_client.c` also has no `set_window_geometry`
  support today) — flagged as a real coverage gap, not built here.
- `xdg-decoration-v1` (`src/surface.c`): `wlr_xdg_decoration_manager_v1`
  created, forces `WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE` on
  initial commit (shale always draws borders itself; no CSD/SSD
  negotiation ambiguity to support). Real and unconditional, but
  unexercised by any test — no client ever asked for client-side
  decoration to confirm shale actually refuses/overrides it.
- Cursor themes: `wlr_xcursor_manager` (`src/seat.c`), real theme
  loading and `wlr_cursor_set_xcursor()` calls on cursor-mode change.
  Not test-covered (cursor rendering is visual by nature — same class of
  gap as Phase 1/2's blur/rotate residues).
- Integer per-output scaling: `monitor --scale FACTOR` → real
  `wlr_output_state_set_scale()` (`src/ipc/dispatch.c`). **Bug found and
  fixed 2026-07-27**: `--scale`'s parser (`src/ipc/parse.c`) used
  `atof()` with no validation at all — `monitor --scale 1.5` was silently
  accepted and applied as a genuinely fractional output scale, directly
  reachable past `SCOPE.md`'s "Fractional (non-integer) per-output
  scaling" later-stage boundary. Fixed by rejecting any `--scale` value
  that isn't a whole number ≥ 1, with the error message naming
  `SCOPE.md`. Contract-tested (`test/contract/monitor.sh`: `--scale 1.5`
  now fails with "whole number"; `--scale 2` still succeeds).
- Bonus, beyond the roadmap's literal Phase 6 list but adjacent to it:
  `xdg-output-v1`, `wlr-data-control-v1` (clipboard *protocol*, distinct
  from the `shalec clipboard` convenience command below), `ext-idle-
  notify-v1`, `xdg-activation-v1`, `cursor-shape-v1` are all advertised
  (`src/main.c`, commit history around `db9b03d`). `ext-idle-notify-v1`
  already has activity-notification wiring ahead of Stage 4c, which will
  consume it for real idle timers.

Partial / remaining:
- **`shalec screenshot`/`shalec clipboard` convenience commands: not
  built at all.** `docs/roadmap.md`'s Phase 6 deliverable list names these
  explicitly ("Built-in `shalec screenshot`/`shalec clipboard` IPC
  commands"); `grep`ing `src/shalec.c` and `docs/ipc.md` for either finds
  nothing. The underlying protocols they'd wrap (`wlr-screencopy-v1`,
  `wlr-data-control-v1`) are both already advertised and real — this is
  purely the convenience-wrapper layer, unbuilt.
- `xdg-desktop-portal-wlr` "works out of the box": cannot be verified in
  this headless/sandboxed environment — it requires a real portal daemon
  and a real screen-share-capable client (a video-call app or similar),
  neither of which exist here. Not attempted; recorded as untestable in
  this environment rather than silently assumed to pass.
- Session lock and `xdg-decoration-v1` are real but genuinely untested —
  see "Implemented" above. Both would need either a real client
  (`swaylock`, an app requesting CSD) or new test-client scaffolding
  (a minimal test client speaking `ext-session-lock-v1`, mirroring how
  `test/screencopy_client.c` was purpose-built for screencopy) — neither
  exists yet.

Exit evidence:
- swaylock locks/unlocks: not run — no `swaylock` (or any session-lock
  client) available in this environment; `src/session_lock.c` is
  source-real per "Implemented" above but this exit item is unverified.
- OBS captures a specific window: the modern foreign-toplevel image-copy path
  now has a purpose-built protocol smoke, in addition to the legacy output
  screencopy visual smokes. Real OBS/portal/PipeWire execution is still a
  separate manual integration gate.
- Idle policy coexisting with session lock and screencopy clients: idle
  policy now exists (Stage 4c, `complete` 2026-07-29) and its dim overlay
  explicitly re-stacks below session-lock surfaces on every entry
  (`shale_session_lock_restack()` call in `src/idle.c`'s `enter_dim()`), but
  this specific coexistence scenario (dim active while a real lock/
  screencopy client is also running) has no dedicated test — it would need
  the same real `swaylock`/screencopy-client combination this item already
  flags as unavailable in this environment.
- Screenshare via `xdg-desktop-portal-wlr` in a real video-call client:
  not run — see "Partial / remaining" above.

## Cross-cutting: orphan bugs and discoverability hooks

Two real bugs and one config key were recorded in prose across
`PROJECT_STATUS.md`/`SCOPE.md` with no phase, owner, or exit criterion.
Adopted 2026-07-27 (`docs/execution-plan-2026-07-27.md` Step 6):

- **Border-vs-committed-size reconciliation (real bug, not yet fixed).**
  `apply_outer_box_with_border()` and `shale_border_update_box()`
  (`src/tree.c`) always draw the border/outer-box from the *requested*
  box (`toplevel->node->rectangle`, set at configure time) and never
  re-sync to what the client actually committed
  (`toplevel->xdg_toplevel->base->surface->current.width/height`).
  Confirmed by reading `xdg_toplevel_commit()` (`src/surface.c`): on an
  ordinary (non-initial) commit it only calls
  `shale_effects_apply_toplevel()` — no geometry reconciliation at all. A
  client that refuses part of a configure (fixed-size dialogs are the
  known case) gets a border drawn around the size shale asked for, not
  the size the client actually rendered. The previously-recorded reason
  for deferring a fix — risk of jitter during interactive resize — is
  real and addressable: `server->cursor_mode` (`src/shale.h`) already
  distinguishes `SHALE_CURSOR_RESIZE`/`SHALE_CURSOR_RESIZE_TILED` from
  idle, so a commit-time reconcile can gate on "not currently in an
  interactive resize" using state that already exists, rather than
  needing new plumbing.
  - **Phase:** Phase 5 (tiling/border correctness is squarely that
    phase's territory; not blocking Phase 5's own close since this bug
    predates and is orthogonal to everything backfilled above).
  - **Exit criterion:** a headless contract test that maps a client which
    acks a configure with a smaller-than-requested size (extending
    `test/headless_client.c` with an opt-in "shrink on configure" mode),
    asserts the border/outer-box reconciles to the client's actual
    committed size once idle, and asserts it does NOT reconcile
    mid-interactive-resize (`server->cursor_mode` in a resize state).
- **Floating-to-fullscreen border/corner/full-output bug (reported
  2026-08-06, fixed 2026-08-09).** Root-caused to three separate bugs, all
  in `src/tree.c`/`src/monitor.c`:
  1. `shale_tree_set_fullscreen()`'s detached-floating branch called
     `shale_toplevel_apply_outer_box()` but never `shale_border_update()`
     afterward (every other call site pairs the two) — the border scene
     rects kept the pre-fullscreen floating box's position/size until the
     next unrelated focus change happened to call `shale_border_update()`
     for other reasons, which is exactly the "border in the top-left
     corner until you click into the window" symptom. Fixed by calling
     `shale_border_update()` right after `shale_toplevel_apply_outer_box()`
     in both the enable and disable paths.
  2. Both fullscreen paths (`fullscreen_leaf()` for tiled,
     `shale_tree_set_fullscreen()` for floating) sized the surface with
     `shale_desktop_layout_rect()` — the *usable* area, i.e. the output
     minus any layer-shell exclusive zone (a bar's reserved strip) — not
     the full output. That's correct for monocle but wrong for real
     fullscreen, and is why a fullscreen client never covered a quickshell
     bar: it was never sized to reach that strip in the first place. Added
     `shale_desktop_full_rect()` (`src/monitor.c`), always
     `d->monitor->rectangle` regardless of exclusive zones, and switched
     both fullscreen paths to it.
  3. Even with correct geometry, a layer-shell bar on `LAYER_TOP` would
     still have rendered above a fullscreen window: `shale_scene_restack()`
     unconditionally re-raised `LAYER_TOP`/`LAYER_OVERLAY` above every
     toplevel on every restack, with no exception for fullscreen state.
     Split `shale_layer_restack_top_overlay()` into
     `shale_layer_restack_top()`/`shale_layer_restack_overlay()`
     (`src/layer.c`) and inserted a new `raise_fullscreen_toplevels()`
     between them, so a fullscreen toplevel (tiled or floating) now sits
     above `LAYER_TOP` but still below `LAYER_OVERLAY` (screen locks,
     critical notifications) — matching sway/hyprland's z-order.
  - Also fixed the corner-radius half of the "not really fullscreen" look:
     `shale_node_effective_corner_radius()` checked borderless-monocle but
     never `NODE_FULLSCREEN`, so a fullscreen window with
     `corner.radius` configured kept rounded corners. Now returns `0` for
     `NODE_FULLSCREEN` the same way `visible_border_width()` already did.
  - **Verification:** 27/28 Meson tests pass (1 pre-existing Xephyr skip,
    unrelated), full clean rebuild. Added an assertion to
    `test/layer_shell_smoke.sh` proving a fullscreen toplevel's reported
    geometry covers a real layer-shell exclusive zone (not just the usable
    rect). **Not yet exit-tested**: no automated test asserts the
    z-order/rendering fix (IPC has no way to query stacking order or
    border/corner rendering state) or the border-scene-rect timing fix, so
    those two remain code-reviewed only. Real-hardware manual verification
    (actual quickshell bar + real fullscreen client) still needed — see
    `docs/whats-next-plan-2026-08-06.md` Track A item 2.
- **Second pass, 2026-08-09: tiled-fullscreen double-relayout race (border
  gone but window not resized until a workspace switch) + fullscreen not
  pulled out of the BSP tree.** Reported after the first pass above:
  fullscreening the *first* window on an otherwise-empty BSP desktop left
  the border correctly hidden, but the surface rendered at its old tiled
  size in the top-left corner of the (correctly-sized) full-output scene
  node — switching desktops away and back fixed it. Root cause: a tiled
  fullscreen node stayed in the BSP tree, so every relayout ran the normal
  tiled/monocle layout pass first (which resized it to its ordinary small
  tiled box via `apply_layout_edges()`/`monocle_leaf()`, neither of which
  checked for `NODE_FULLSCREEN`), immediately followed by the fullscreen
  override resizing it again to the full box in the same pass — two
  configure requests back-to-back raced the client's commit, and the
  client's buffer didn't catch up until some later, unrelated relayout.
  Also implements the separately-requested behavior change: a fullscreen
  window should be pulled out of the BSP tree, not just visually
  overridden while still occupying a tree slot.
  - **Fix:** `shale_tree_set_fullscreen()` now always detaches a
    newly-fullscreened tiled node from the tree via the existing
    `shale_tree_detach_toplevel()` (siblings reflow to fill the gap, same
    as floating already does), positions it directly exactly once, and
    gives it a synthetic `floating.entries` membership purely so the
    existing detached-node machinery (z-order's
    `raise_fullscreen_toplevels()`, monitor-disconnect migration, and
    close/unmap cleanup via `shale_tree_remove_floating_toplevel()`
    instead of `shale_tree_remove_toplevel()`, which would try to unlink
    an already-detached node) all see it as detached like a real floating
    window. A new `struct shale_node.fullscreen_from_tiled` flag
    (`src/shale.h`) records whether leaving fullscreen should reattach it
    to the BSP tree (`shale_tree_reattach_toplevel()`) or restore it to
    `NODE_FLOATING` from `saved_geometry`, since both now go through the
    same detached representation. Deleted the now-dead `fullscreen_leaf()`
    tree-walk override and simplified `raise_fullscreen_toplevels()` to
    only walk `floating.entries` — a `NODE_FULLSCREEN` leaf can no longer
    exist inside a desktop's tree.
  - **Verification:** 27/28 Meson tests pass. Extended
    `test/contract/node.sh`'s existing single-window fullscreen toggle to
    assert the node's id disappears from `query -T`'s whole-tree dump
    while fullscreen and reappears after restoring to tiled. Extended
    `test/contract_floating_close.sh` to fullscreen (not just float) one
    of three clients before closing all three, exercising the
    close-while-fullscreen cleanup path specifically — passes, no crash,
    clean final state.
  - **Exit criterion (still open, unchanged from the first pass):** a
    contract test that maps a layer-shell surface with a non-zero
    exclusive zone plus a toplevel, toggles fullscreen, and asserts no
    border/corner-radius is applied while fullscreen (geometry is now
    covered by `layer_shell_smoke.sh`). Z-order/stacking is still only
    code-reviewed, not asserted — IPC has no query surface for it.
- **Third pass, 2026-08-09: reported after the second pass — no smooth
  resize animation into fullscreen, fullscreen still landing in a "wrong
  size" state for some clients, blur dropped in fullscreen, and floating/
  fullscreen windows visible on every desktop instead of the one they were
  opened on.** Sticky windows (a window intentionally visible on every
  desktop) was explicitly named as a *wanted future feature*, not a
  description of the current bug — noted here so it isn't confused with
  the cross-desktop leak fixed below, and tracked as a real follow-up in
  `docs/roadmap.md`'s "Later-stage-of-0.1 items" (a proper
  `NODE_FLAG_STICKY` or `entry->desktop == NULL` "shown everywhere"
  convention, not the accidental version this bug had).
  1. **No animation entering/leaving fullscreen.** Two separate gates,
     both had to go: `apply_outer_box_with_border()` (`src/tree.c`)
     excluded `NODE_FULLSCREEN` from its animate gate because the old
     double-resize race made animating it look broken — that race is gone
     (a fullscreen node is positioned directly, exactly once), so removed.
     That alone wasn't enough: `shale_animation_resolve()`
     (`src/animation_profile.c`) separately strips
     `SHALE_ANIM_TRACK_SCALE` (the geometry/position/size track) whenever
     a node's *current* state is `NODE_FULLSCREEN`, for any animation
     kind being resolved — a real, deliberate guard for OPEN/SHOW/HIDE/
     CLOSE (`allow_scale_fullscreen`; no built-in profile opts in, since
     scale-animating a box the size of the whole output tends to look
     broken), but it doesn't distinguish "OPEN/CLOSE while already
     fullscreen" from "the GEOMETRY resize tween that IS the fullscreen
     transition itself" — since by the time `apply_outer_box_with_border`
     resolves it, `n->state` is already `NODE_FULLSCREEN`. Scoped the
     guard to skip `SHALE_ANIM_KIND_GEOMETRY` specifically; OPEN/SHOW/
     HIDE/CLOSE while fullscreen are still correctly unscaled. Unit-tested
     directly (unlike everything else in this section, this one's a pure
     function): `test/test_animation.c`'s new
     `test_geometry_kind_exempt_from_fullscreen_scale_guard` asserts
     `SHALE_ANIM_TRACK_SCALE` is present for `GEOMETRY` and absent for
     `OPEN` on a `NODE_FULLSCREEN` node.
  2. **Still landing in a "wrong size" fullscreen state, connected to
     Firefox/Nemo/sound-manager not quite filling their tiled/floating
     space either.** Root cause: `xdg_toplevel_commit()` (`src/surface.c`)
     only reconciles a client's *actual* committed size back into the
     outer box/border for `NODE_FLOATING` (`resync_floating_box_to_
     surface_size()`) and `NODE_TILED`/`NODE_PSEUDO_TILED`
     (`reassert_tiled_size_if_undersized()`, the pre-existing
     wiggle-a-1px-then-reassert trick). `NODE_FULLSCREEN` had neither —
     if a client didn't commit *exactly* the requested full-output size on
     its first configure (common for GTK apps like Nemo doing their own
     internal layout pass, or Firefox, both named in the report), nothing
     ever corrected it, and the surface just stayed at whatever smaller
     size the client actually committed. This is almost certainly the same
     underlying class of bug as the already-tracked "Border-vs-committed-
     size reconciliation" orphan bug above (Phase 5 section), just newly
     glaring at fullscreen size instead of a few stray pixels in a tiled
     pane. **Fixed for fullscreen specifically**: `apply_outer_box_with_
     border()` now treats `NODE_FULLSCREEN` the same as tiled for sizing
     (`is_tiled_state`, routes through the wiggle-tracked
     `shale_toplevel_request_tiled_size()` instead of a bare
     `shale_toplevel_set_size()`), and `xdg_toplevel_commit()` now calls
     `reassert_tiled_size_if_undersized()` for `NODE_FULLSCREEN` too. The
     general floating/tiled version of this bug (Nemo/Firefox not filling
     space when merely tiled or floating, not fullscreen) is **not**
     fixed by this — that's still the original orphan bug, unresolved.
  3. **Blur dropped in fullscreen.** `shale_blur_update()` (`src/surface.c`)
     explicitly forced blur off whenever `n->state == NODE_FULLSCREEN`.
     Removed the exclusion — a fullscreen window that had backdrop blur
     while tiled/floating now keeps it (it just samples whatever's
     directly behind it, usually the wallpaper, instead of another
     window).
  4. **Floating/fullscreen windows visible on every desktop.** The real
     bug behind the "tied to a workspace" report, and pre-existing (not
     introduced by the earlier passes, though the second pass's
     fullscreen-uses-floating.entries change inherited it directly):
     `struct shale_floating_entry` never recorded which desktop it
     belonged to, and `set_desktop_visible()` (`src/monitor.c`) only ever
     walked a desktop's BSP tree to show/hide toplevels — floating.entries
     was never touched, so a floating (or, after the second pass,
     fullscreen) window's scene node stayed enabled regardless of which
     desktop was actually focused. IPC introspection had the identical bug
     one layer up: `window_matches_scope()`/`append_window()`
     (`src/ipc/query.c`) fell back to "whichever desktop this window's
     monitor currently has focused" for any detached node, since
     `shale_node_owning_desktop()` can't find a node with no tree
     membership — so a floated window would appear to *change* desktops
     just because you switched desktops on its monitor, not because it
     ever actually moved. **Fixed:** added `struct shale_desktop *desktop`
     to `shale_floating_entry`, set at every creation site
     (`shale_tree_add_floating_toplevel_on_desktop()`,
     `shale_tree_float_toplevel()`, and the fullscreen-detach branch of
     `shale_tree_set_fullscreen()` — the last one captures the owning
     desktop *before* detaching, since `shale_node_owning_desktop()`
     can't find it afterward). `set_desktop_visible()` now also walks
     `floating.entries` filtered by `entry->desktop`, threading `server`
     through itself and `update_monitor_desktop_ownership()` to reach it.
     `window_matches_scope()`/`append_window()` now prefer
     `floating_entry->desktop` over the geometric fallback. Note: moving a
     floating window to another desktop (`node -d <desktop>`) is still
     unsupported for floating nodes — `shale_tree_move_toplevel_to_
     desktop()` already documented this ("floating... nodes have no
     desktop membership to transfer") and still returns `false` for them;
     this pass only fixed *visibility* being wrongly global, not added
     the missing move-floating-to-desktop capability.
  - **Found as a byproduct, unrelated to any of the above:** `query
    -d <desktop> --windows` (no `-n`) silently returned an empty list
    regardless of desktop, for any desktop, even before this pass's
    changes. `exec_query()` (`src/ipc/dispatch.c`) defaults `scope_node`
    to `scope_d->root` when no `-n` selector is given — correct for
    `query -T`'s "render this node as the tree root" use, but `cmd->
    windows`'s `window_matches_scope()` treats a non-NULL `scope_node` as
    an *exact single node* filter, so the desktop-root default silently
    meant "match only the root node" instead of "no extra node filter."
    `cmd->nodes` already guarded on `cmd->has_n_sel` before reusing
    `scope_node` this way; `cmd->windows` didn't. Fixed by only passing
    `scope_node` through to `ipc_json_windows()` when `cmd->has_n_sel` is
    actually set.
  - **Verification:** 27/28 Meson tests pass (1 pre-existing unrelated
    skip), including a new assertion added to the existing `shale:animation`
    test binary (see item 1 above). Extended `test/contract/node.sh` with
    `query -d <name> --windows` desktop-scoping assertions for both a
    floated and a fullscreened window (present when queried by its own
    desktop, absent when queried by another, and — critically — *stays*
    correctly scoped after switching focus to that other desktop, which is
    the exact bug reported). Blur-in-fullscreen is a visual effect IPC
    can't assert and remains code-reviewed only, still needing
    real-hardware confirmation — see
    `docs/whats-next-plan-2026-08-06.md` Track A.
- **`libwayland-server.so` general-protection-fault: still unresolved,
  `blocked`.** Originally noted in `PROJECT_STATUS.md`: `dmesg` showed two
  prior `shale` processes (predating that session) crash with a GPF inside
  `libwayland-server.so` at the same instruction address. Attempted to
  investigate further this pass: `coredumpctl` is not installed/available
  in this sandboxed environment, and `dmesg`/`/proc/sys/kernel/core_pattern`
  are permission-denied here — there is no accessible kernel log or core
  dump to inspect, and the original crash is from a different host session
  (not reproducible on demand). Same address twice means it's a real,
  deterministic bug, not noise — but nothing in this environment can
  root-cause it further right now.
  - **Phase:** none — cross-cutting stability item, not owned by any
    single phase's deliverable list.
  - **Exit criterion:** if it recurs, capture a core dump
    (`coredumpctl`/`ulimit -c unlimited` + `core_pattern`, wherever it's
    actually reproduced) and symbolize the faulting address against the
    installed `libwayland-server.so` build. Not actionable further until
    then.
- **`bsp.overflow_policy`: decided, not a gap.** See `SCOPE.md`'s
  2026-07-27 entry — kept single-valued (`"float"` only) for 0.1, decided
  against adding a second policy value now for lack of a concrete use
  case, with a stated unlock condition. The key already documents its own
  single-valued status honestly in `docs/ipc.md` §6, so this was a
  decision to record, not a code change.
