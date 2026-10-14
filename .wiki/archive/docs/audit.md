> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/audit.md`. Claims below are preserved history.

# v1 → v2 codebase audit

Classification of every real file in the current tree against the v2 plan
(scenefx-based rendering, same BSP/IPC/hotkey/scratchpad design). This is
not a hypothetical audit of an unwritten v0.1 — it's a real audit of a
tree where Phases 0–5 are complete and Phase 6 is partial, all with
contract-test and manual-QA evidence recorded in `docs/phase-audit.md`
(archived as `docs/archive/phase-audit-v1.md` once this rebuild starts).

Decision key:
- **KEEP** — transplant verbatim into the fresh tree. Logic is correct and
  doesn't touch `wlr_scene` directly.
- **REWRITE** — the problem shape is right and the algorithm stays, but the
  implementation touches `wlr_scene` types/APIs that become `fx_scene`
  types/APIs under scenefx. Read as reference, don't copy-paste.
- **DROP** — scenefx or wlroots now owns this outright.

## `src/`

| File | Decision | Why |
|---|---|---|
| `main.c` | KEEP | Session/event-loop/arg-parsing boilerplate; SIGCHLD reaping fix is render-backend agnostic. |
| `output.c` | REWRITE | Output lifecycle logic is right; scene-output binding moves from `wlr_scene_output` to scenefx's output binding. |
| `output_management.c` | KEEP | `wlr-output-management` protocol wiring is orthogonal to the scene backend. |
| `input.c` | KEEP | libinput/xkbcommon device wiring, unaffected by the reset. |
| `seat.c` | REWRITE | Pointer/keyboard focus and the `pointer_modifier` drag logic (tiled fence-resize, floating move/resize) are correct bspwm-shaped behavior; the parts that poke `node->rectangle` and call border-update directly need to go through scenefx setters/`fx_scene_tree` positioning instead. |
| `surface.c` | REWRITE | xdg-shell + Xwayland toplevel map/unmap/configure listener shape is unchanged; every site that creates a `wlr_scene_tree`/`wlr_scene_buffer` for a client switches to `fx_scene`. |
| `xwayland.c` | KEEP | Toplevel-abstraction layer over `wlr_xwayland_surface` is independent of the scene backend; ships in the core phase, not deferred (it's already implemented and contract-tested — see `docs/audit.md`'s note in `docs/roadmap.md` Phase 5). |
| `tree.c` | REWRITE | The BSP algorithm itself — insertion modes, rotate/flip/circulate/balance/equalize, receptacles, void spaces, count-split, monocle policy (including full-surface mode), floating stacking policy, focus history — is correct and KEEPs conceptually. What rewrites: the border-rectangle and presel-feedback-overlay code that currently manufactures `wlr_scene_rect` nodes by hand. Under scenefx those become scene-tree structure plus scenefx setters, not hand-drawn rects. |
| `render.c` | DROP | Custom render-loop wrapper, GLES2 SDF corner overlay, old visual fallback code, and all render-instrumentation damage-region bookkeeping are superseded wholesale by scenefx's built-in damage tracking, blur, and per-window SDF corners. Nothing here transplants. |
| `rule.c` | KEEP | Pattern matching (`class`/`class:instance`/`class:instance:title`) and option parsing are protocol- and render-agnostic. Only the effect-application call sites change (see `ipc_exec.c`). |
| `scratchpad.c` | REWRITE | The three invariants (always-on-top-while-visible, at-most-one-visible, hide-on-blur-no-debounce) and the separate-list-outside-the-tree architecture are the real differentiator and stay exactly as designed. The stacking-reassertion code that touches scene-node order directly moves to `fx_scene_tree` reparenting/raise calls. |
| `history.c` | KEEP | Focus-history list, unaffected by rendering. |
| `child.c` | KEEP | Process-group tracking and `SIGCHLD` reaping for hotkey/scratchpad/startup children; unaffected by rendering. |
| `monitor.c` | KEEP | Monitor graph, desktop rings, per-output rectangle, hot-plug bind/unbind/migration policy — all orthogonal to the render backend swap. |
| `config.c` | KEEP | Key/value store and scoped (`-m`/`-d`) override resolution are unaffected. The *meaning* of `opacity.*`/`blur.*`/`corner.*` keys changes (they now map onto scenefx setters instead of shale's own metadata-only pass), but the store itself doesn't change. |
| `bindings.c` | KEEP | xkb binding table, chord/mode state machine, modifier-release detection — fully independent of rendering. |
| `ipc_server.c` | KEEP | Socket server and request/response framing already match the frozen spec (see `docs/ipc.md`); no change needed. |
| `ipc_parse.c` | KEEP | Subject/verb/flag grammar for the real (large) command surface documented in `docs/ipc.md`; this is the "spec as code" v0.2 asked for — it already exists. |
| `ipc_selector.c` | KEEP | Selector resolution (`focused`, directional, filters, negation) is render-agnostic. |
| `ipc_exec.c` | REWRITE (partial) | Most subject handlers (`node`, `desktop`, `monitor`, `wm`, `scratchpad`) are unaffected. The effect-rule execution paths (`opacity=`, `corner=`, `blur=`) currently write metadata for `render.c` to read; they get rewritten to call scenefx setters (`wlr_scene_buffer_set_opacity`/`_set_corner_radius`/`_set_blur`) directly. |
| `ipc_json.c` | KEEP | `query -T`/`-H`/`-S` JSON shape is unaffected except the `effects` object's source of truth moves from shale's own counters to scenefx-backed state; the JSON schema itself (documented in `docs/ipc.md`) doesn't need to change. |
| `ipc_events.c` | KEEP | Event bus and terse/JSON dual-mode formatting are render-agnostic. |
| `ipc.h` | KEEP | Shared IPC types. |
| `shale.h` | REWRITE | Central struct definitions hold `struct wlr_scene_tree *`/`struct wlr_scene_buffer *` fields in several places (node, monitor, scratchpad entry); these become `struct fx_scene_tree *`/`struct fx_scene_buffer *`. |
| `shaders/` | DROP | Empty reserved directory for hand-written GLSL that will never be written — scenefx owns blur/corner shaders. Delete the directory. |

## `shalec/`, `shale-hkd/`

| File | Decision | Why |
|---|---|---|
| `shalec/main.c` | KEEP | Thin client speaking the wire format; wire format is unchanged (see `docs/ipc.md`). |
| `shale-hkd/main.c`, `expand.c`, `expand.h` | KEEP *(superseded)* | sxhkdrc parsing, brace expansion, `SIGUSR1` diff/reload, `shalec wm --bind` replay — entirely independent of the render backend. This KEEP was correct at the time of this v1→v2 render-backend audit; `shale-hkd/` was actually removed in Phase 4 Stage 4a (2026-07-29), superseded by the Lua config core's `bind()` (`src/config_lua.c`), per `SCOPE.md`'s 2026-07-18 decision. See `docs/architecture.md`'s "Removed in Phase 4a" note. |

## `test/`

| Area | Decision | Why |
|---|---|---|
| `test_tree.c`, `test_bindings.c`, `test_parser.c`, `shale-hkd` suite | KEEP | Cover algorithms unaffected by the scene-backend swap. |
| `contract/node.sh`, `desktop.sh`, `monitor.sh`, `query.sh`, `rule.sh`, `wm.sh`, `scratchpad.sh`, `subscribe.sh`, `config.sh` | KEEP | Exercise the real IPC surface, which doesn't change shape. |
| `contract_xwayland.sh`, `contract_multimonitor.sh`, `contract_three_monitor.sh` | KEEP | Exercise multi-monitor/Xwayland graph logic, unaffected. |
| `effects_gles_smoke` and `query --effects` contract assertions | KEEP | The old Pixman/counter smoke was rewritten around the scenefx-backed v2 schema (see `docs/ipc.md`); shale-owned damage/dirty counters stay removed with `render.c`. |

## `docs/`

| File | Decision | Why |
|---|---|---|
| `ipc.md` | REWRITE | Frozen and versioned in this pass; content is 95% a reformat of already-correct real command documentation, not new invention. |
| `roadmap.md` | REWRITE | Restructured so real features (multi-monitor, receptacles, void spaces, count-split, scratchpad) are phase deliverables from the start instead of "landed ahead of schedule" notes. |
| `architecture.md` | NEW | Didn't exist; now documents the scenefx scene-graph layout and module map. |
| `phase-audit.md` | ARCHIVE | Move to `docs/archive/phase-audit-v1.md`. It's a true, valuable historical record of real bugs found and fixed — don't delete it — but it audits the v1 (hand-rolled render) implementation. A fresh `phase-audit.md` starts at the v2 Phase 0 gate. |
| `manual-qa.md` | KEEP, annotate | Real hardware evidence (NVIDIA triple-monitor, hot-plug, scratchpad parity) stays valid for everything that isn't rendering — it re-proves multi-monitor/scratchpad/IPC behavior, not effects. Effects-related entries move to the archive alongside `phase-audit-v1.md`. |
| `testing.md` | REWRITE (partial) | Contract/unit test methodology stays; the render-perf/damage-tracking methodology section is rewritten around verifying scenefx integration instead of shale's own damage code. |
| `phase5-design.md` | ARCHIVE | Folded into `architecture.md` and `roadmap.md`; move to `docs/archive/`. |

## Audit workflow

1. Read this table before touching any file.
2. `KEEP` files move into the rebuilt tree unmodified in the same commit
   that establishes the new module layout.
3. `REWRITE` files are read as reference in the old tree, then written
   fresh against `fx_scene`/`docs/architecture.md` — not copy-pasted and
   patched.
4. `DROP` files and superseded docs move to `docs/archive/` (or are
   deleted, for genuinely dead code like `src/shaders/`) rather than
   silently vanishing from history.
