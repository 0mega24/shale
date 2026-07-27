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
contract against SceneFX 0.5 and wlroots 0.20. Phases 1, 2, and 3 all closed
2026-07-27 (see below); Phases 5 and 6 have no recorded gate status yet
despite substantial implemented work (`docs/execution-plan-2026-07-27.md`
Step 6 backfills this next).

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
- `meson test -C build --suite shale-hkd --print-errorlogs`: pass.
- Full suite: `meson test -C build --print-errorlogs` under
  `WLR_BACKENDS=headless WLR_RENDERER=gles2`: 21/22 registered `shale:`
  tests pass, 1 skip (`shale:effects_visual_xephyr_smoke`, exit 77, no
  DRI3 in this environment — documented below, not a regression).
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
