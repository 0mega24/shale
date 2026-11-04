> Repository snapshot of the authoritative Obsidian note `~/Vault/Projects/Shale research/Master record.md`. Edit the vault note, then run `python3 scripts/sync-wiki-master.py`; do not maintain a second plan here.

<!-- vault-source-sha256: 5c47518752738eb35af955a82dcea5d516c9f3adde0d3eda35d379dc3bbf1884 -->

# Shale master record

Reviewed: **2026-10-05**. Source baseline: **`4da24f3`** (`fix(overview): capture thumbnails at full opacity, add activities mode`). The worktree was clean before this audit. This is the **only current record of scope, status, technical debt, sequencing, and release gates**. Update this file when those change. Reference pages describe APIs and design; archived pages preserve history and must not be used as competing plans.

**Recommendation:** pause expansion of the feature surface while fixing the session-lock boundary, IPC reliability, configuration/reload validation, workspace migration, and the failing contract. Then establish reliable automated and visual regression gates before extending rendering or workspace behavior. Naming cleanup belongs after correctness; a blanket rewrite would add risk without closing these gaps.

The initial audit consolidated documentation and relocated evidence. TD-01’s lock boundary and the all-58 Wayland implementation stage now have automated regressions and protocol-specific records. Hardware/application release acceptance and unrelated debt remain open; the binding-repeat default is unchanged.

## Navigation and evidence rules

- [Reference index](reference/README.md): IPC, configuration, architecture, design rationale, style, testing, capture, and performance measurement.
- [Historical records](archive/README.md): previous scope, roadmap, phase audit, execution plans, PRD, release audit, and manual evidence.
- [Research](research/README.md): pinned SceneFX and compositor implementation studies.
- [Migration manifest](migration-manifest.json): old locations, new locations, and SHA-256 hashes of originals.
- [Audit inventory](evidence/audit-inventory.md): reviewed file inventory and method.
- [JSON probe](evidence/json-parser-probe.c): small reproducible parser investigation.

Status vocabulary: **open** = actionable work; **implemented, unverified** = code exists but required evidence is absent; **implemented, hardware acceptance pending** = automated evidence passes but physical release gates remain; **historical, needs repro** = earlier report, not reproduced in this audit; **planned** = future feature; **closed** = explicit dated evidence. Priority: **P0** = security boundary; **P1** = reliability or validation gate; **P2** = maintainability/polish. An item being open does not imply every supported environment reproduces it. Owner values below are subsystem responsibilities, not invented assignees.

A source-level finding is identified as such. A past screenshot, perf capture, or claimed test pass is historical evidence until revalidated. Unit passes do not establish portal compatibility, frame correctness, lock isolation, or physical hotplug safety.

## Current implementation and validation

| Area                            | Current source truth                                                                                                                                   | Evidence and limits                                                                                                                                                                                                                                                    |
| ------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| BSP tree / IPC                  | Tree operations, selectors, state dump/load, commands and events exist                                                                                 | Parser/selector/tree units pass. Main IPC contract fails; see TD-09. No blanket phase-complete claim.                                                                                                                                                                  |
| Lua / bindings / idle           | LuaJIT startup/reload, config, rules, profiles, monitor declarations, autostart, idle, native chords/chains/repeat exist                               | Binding and Lua unit suites pass. Semantic reload atomicity remains incomplete, TD-07. Physical input and full-workday soak are unverified here.                                                                                                                       |
| Monitor control                 | Desktop rings, identity profiles, fractional scale, eight transforms, enable/disable, output-management exist                                          | Multi-monitor/three-monitor contracts pass. Physical identity reconnect, port moves, VT resume, kanshi/wlr-randr require QA.                                                                                                                                           |
| Workspace groups (old Stage 4d) | Implemented in `workspace_group.c`, Lua `role()`/`group()`, and `group` IPC                                                                            | Covered by parser/Lua tests and a fragment in the main contract. That parent test fails elsewhere; identity restore and floating collapse remain open. This is not “planned only.”                                                                                     |
| Overview                        | Exposé, switch filmstrip, workspace carousel and activities mode exist; retained multi-buffer previews, animation, modal input and rebuilds exist      | Layout units pass. Overview contract fragment runs in the failing parent suite. Jump/desktop labels and physical-GPU fidelity/performance remain open.                                                                                                                 |
| Effects / animation             | SceneFX blur/corners/shadows/opacity/dim and window/layer animation profiles exist                                                                     | Animation units pass; custom capture smokes pass. No current effect differential image baseline or configure transaction model.                                                                                                                                        |
| Scratchpad / rules / Xwayland   | Named scratchpad policy and promotion, placement/effect rules, Xwayland abstraction exist                                                              | Dedicated Xwayland and floating-close contracts pass. Real application catalogue and physical-input validation remain open.                                                                                                                                            |
| Capture / desktop protocols     | Legacy output screencopy, modern isolated window capture, security-context filtering, decoration, activation, data control, session-lock manager exist | Screencopy, image-copy and security-context smokes pass. Real portal/PipeWire/OBS, DMA-BUF, and hardware lock interactions are not proven. TD-01 boundary is implemented and its real headless lock/capture contract passes; physical release acceptance remains open. |
| Packaging                       | Meson installs two binaries; Nix supplies a dev shell                                                                                                  | No project distro package, installed session/defaults/manuals/service set, or clean-VM release evidence.                                                                                                                                                               |

### Verification performed on this review

The table below preserves the **initial audit baseline**. Current post-remediation results are in “P0 remediation progress”: 9/9 units, 9/10 contracts; wiki integrity now passes 39 documents, 421 links and the same 43 migration entries.

| Check                                                                                     | Result                                                                                                                                                                                                                     |
| ----------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `meson test -C build --suite shale:unit --print-errorlogs`                                | **8/8 pass**: parser, selector, tree, animation, overview_layout, bindings, child, lua_config. Passed before migration and again after rebuilding the affected project objects. Dependencies came from the existing build. |
| `meson test -C build --suite shale:contract --print-errorlogs`                            | **8/9 pass**. Passes: multimonitor, three_monitor, restart_cleanup, floating_close, screencopy_smoke, ext_image_copy_smoke, security_context_smoke, xwayland. Main `contract` fails.                                       |
| `meson test -C build shale:contract --print-errorlogs`                                    | Same failure reproduced independently: `bindings.repeat_delay_ms` expected `600`, got `0`. Also emits `no such binding 'super+q'`; the reported failure count is one.                                                      |
| IPC verb-coverage and user-surface-coverage scripts                                       | Both pass before and after migration. User-surface coverage and wiki integrity are now CI gates. These check name/literal presence, not behavior.                                                                          |
| Wiki integrity                                                                            | 38 documents, 414 local links and 43 migration entries pass; original archived prose and preserved evidence hashes verified.                                                                                               |
| Shell syntax                                                                              | All 44 tracked `.sh` files passed their applicable `sh -n` or `bash -n` check.                                                                                                                                             |
| Direct JSON parser probe                                                                  | Invalid numbers, non-finite overflow, malformed surrogate encoding, and escaped-NUL truncation reproduced; TD-05.                                                                                                          |
| Extra isolated runtime probe                                                              | Not usable as evidence: the Meson development environment's SceneFX renderer failed with `no DRM FD available`. No results from its proposed config/reload/JSON checks are claimed.                                        |
| `clang-format` / `shellcheck`                                                             | Unavailable locally. Format conformity and shell lint are unverified.                                                                                                                                                      |
| Hardware, fresh dependency build, package installation, external applications, sanitizers | Not performed. Existing-build passes are not fresh-build or release evidence.                                                                                                                                              |

Current all-58 verification: **79 Shale tests pass: 17 unit + 62 contract**; see .wiki/evidence/wayland/completion.txt. Historical counts below describe their dated stages.

The audit baseline registered **17 Shale tests: 8 unit + 9 contract**. After TD-01 remediation, registration is **19 Shale tests: 9 unit + 10 contract**; dependency tests are separate. `test/layer_shell_smoke.sh` and its client exist but are not registered in `test/meson.build`. Numerous old audit test names no longer exist. Do not reuse historical counts such as 20/20, 27/28, or “seven unit suites.”

## P0 remediation progress

**2026-10-05 · TD-01 implemented; hardware acceptance pending.** Locked state now survives locker death, compositor-owned covers protect every enabled output, acknowledgment waits for presentation, normal focus/bindings are blocked, and window capture is revoked until explicit unlock. Tablet input is suspended while locked. Covers follow output changes and recovery lockers can resume safely.

Current validation: **9/9 unit suites pass; 9/10 contract suites pass** using approved execution outside the restricted sandbox with `WLR_RENDERER_FORCE_SOFTWARE=1` and the existing dependency build. The new two-output real lock/capture contract passes, including pixel assertions, orphaned-lock recovery, sustained black output capture, window-capture revocation and clean locked shutdown. After the last focus/capture refinement, both lock suites passed again. The main contract’s pre-existing repeat-delay mismatch remains TD-09.

[Dated implementation and test evidence](evidence/session-lock-fix-2026-10-05.md) lists exact coverage and limitations. Physical input, real lockers, DRM hotplug/VT and portal/DMA-BUF acceptance are still required. TD-01 remains P0 until those release checks pass; feature expansion remains gated. Next correctness work is TD-02/03 IPC backpressure/framing, followed by JSON/config validation.

## Technical debt backlog

### TD-01 — Enforce a fail-closed session-lock boundary

**P0 · implemented, hardware acceptance pending · owner: session/input/capture.** Original source defects below are repaired in the current worktree; automated lock regressions pass, physical release checks remain open.

Evidence: [`session_lock.c`](../src/session_lock.c) `new_session_lock()`, `session_lock_destroy()`; [`input.c`](../src/input.c) `keyboard_handle_key()`; [`seat.c`](../src/seat.c) `shale_focus_toplevel()`; [`surface.c`](../src/surface.c) activation/capture paths; [`main.c`](../src/main.c) `shale_filter_global()`.

- **Audit baseline:** `new_session_lock()` sent `locked` immediately, before establishing an opaque compositor-owned cover on every output. It aborted Overview but did not cancel EasyMotion, existing grabs or binding repeats. Keyboard handling still dispatched normal bindings.
- **Audit baseline:** `session_lock_destroy()` cleared the lock pointer even without an unlock event. Lock-client death must preserve a locked state rather than implicitly restore desktop access.
- **Audit baseline:** central toplevel focus had no lock guard. Foreign-toplevel/Xwayland activation and new keyboard-interactive layer surfaces could enter ordinary focus paths while locked.
- **Audit baseline:** the dedicated per-window capture scene remained separate from the lock scene. Security-context global filtering is implemented, but it is not a policy for already-bound unsandboxed capture clients while locked.

Implemented: independent locked state; opaque per-output covers with presentation-gated acknowledgment; lock-only keyboard/pointer/touch and focus routing; canceled modes/grabs/repeats/chords; tablet suspension; revoked window capture and protected output capture; output geometry/new-output coverage; crash recovery and explicit unlock restoration. See the dated evidence above. Required physical and capture integration checks remain open.

Acceptance: a real protocol test covers pre-map input, lock-client crash, attempted activation/bindings, pointer/touch/tablet, hotplug, and an already-running output/window capture session. No underlying desktop content or input is exposed; only explicit unlock restores access. Validate with swaylock/hyprlock on real hardware before release.

### TD-02 — Keep slow IPC clients from blocking the compositor

**P1 · open · owner: IPC.** Confirmed source structure; hang not deliberately reproduced.

Evidence: [`ipc/server.c`](../src/ipc/server.c) `handle_accept()`, `write_all()`, `send_response()`; [`ipc/subscribe.c`](../src/ipc/subscribe.c) `shale_ipc_emit()`.

The listening socket is nonblocking/CLOEXEC, but accepted descriptors use plain `accept()` and are not given those flags. Responses synchronously write to them inside the compositor event loop. Subscribers also receive a direct `write()`, whose partial success is not handled. A stalled reader can stall the session; after making sockets nonblocking, simply treating `EAGAIN` as a disconnect would still lose normal traffic. Accepted descriptors can also leak into spawned programs.

Fix: `accept4()` or equivalent descriptor setup, per-connection bounded output queues, writable-event draining, partial-write handling, and explicit backpressure/disconnect limits.

Acceptance: a non-reading subscriber and a client requesting a large response cannot stop a second client querying state or frames progressing. Fragmented writes, `EINTR`, `EAGAIN`, disconnect and descriptor inheritance are covered.

### TD-03 — Enforce the documented IPC framing contract

**P1 · open · owner: IPC/client.** Source-level gaps.

Evidence: [`ipc/server.c`](../src/ipc/server.c) argument decoding, `MAX_ARGV`; [`shalec/main.c`](../shalec/main.c) request/response lengths; [wire contract](reference/ipc.md).

The server appends its own final NUL, so a request missing the required terminator can be accepted. Argument collection stops at 64 instead of explicitly rejecting excess arguments. The server and CLI write/read native `uint32_t` values even though the wire contract specifies little-endian. The CLI request limit is `UINT32_MAX`, unlike the server's 1 MiB limit; incoming response lengths have no corresponding defensive bound. Input capacity grows in exact received-size steps.

Fix: one internal framing definition, explicit little-endian encoding, full argv validation, shared bounds, geometric buffer growth and a sensible connection/resource budget.

Acceptance: tests cover no terminator, empty arguments, 64/65 arguments, fragmented prefixes/payloads, oversized responses, and explicit wire-byte fixtures independent of host byte order.

### TD-04 — Replace inconsistent JSON writers with one correct implementation

**P1 · open · owner: IPC.** Confirmed source defect.

Evidence: [`ipc/query.c`](../src/ipc/query.c) and [`ipc/state.c`](../src/ipc/state.c) `json_escape_append()`; [`ipc/dispatch.c`](../src/ipc/dispatch.c) `json_escape_string()`; [`ipc/subscribe.c`](../src/ipc/subscribe.c) `shale_ipc_emit()`.

Query/state escape quotes, backslashes and newlines but leave tabs, carriage returns and other JSON control characters raw. Dispatch's different writer only escapes quotes/backslashes. Some dynamic strings, including animation profile names, are interpolated directly. The query/report `sb_appendf()` uses a fixed 512-byte temporary buffer; event JSON is copied into another 512-byte line, so otherwise-valid larger records can be silently cut into invalid JSON.

Fix: a shared growable string builder with full JSON escaping and length-aware append/format operations. Send complete event lines through TD-02's queue.

Acceptance: independent JSON decoding succeeds for all query/state/event types with quotes, backslashes, every control byte, Unicode and long names/error messages. Dump/load round trips preserve supported strings.

### TD-05 — Make the handwritten JSON reader strict and bounded

**P1 · open · owner: IPC/state.** Reproduced directly from current source.

Evidence: [`ipc/json_parse.c`](../src/ipc/json_parse.c) `append_utf8()`, `parse_string_raw()`, `parse_value()`; [probe](evidence/json-parser-probe.c).

```text
01 => ACCEPTED finite=1
1. => ACCEPTED finite=1
1e999 => ACCEPTED finite=0
"\uD83D\uDE00" => ACCEPTED strlen=6 bytes=eda0bdedb880
"a\u0000b" => ACCEPTED strlen=1 bytes=61
```

`strtod()` is not a JSON grammar validator. UTF-16 surrogate pairs are encoded as two invalid UTF-8 surrogate sequences instead of one scalar; embedded NUL cannot be represented correctly through the current C-string API. Recursive array/object parsing and freeing have no nesting limit. State files have a 1 MiB byte limit already; that does not bound stack depth.

Fix: use a small established parser if acceptable, or define and test strict grammar, finite/range checks, valid surrogate handling, UTF-8 policy, NUL rejection/length semantics, depth/node budgets and duplicate-key policy.

Acceptance: malformed/deep input returns an error without crashing or mutating state. Positive round trips include non-BMP Unicode. Add a direct unit target and sanitizer/fuzz coverage; no GPU is needed.

Reproduce from the repository root:

```sh
cc -Isrc/ipc -Isrc .wiki/evidence/json-parser-probe.c src/ipc/json_parse.c src/log.c -o /tmp/shale-json-probe
/tmp/shale-json-probe
```

### TD-06 — Introduce a typed configuration schema

**P1 · open · owner: config.** Confirmed source structure.

Evidence: [`config.c`](../src/config.c) defaults, `config_set()`, typed getters; [`config_lua.c`](../src/config_lua.c) `parse_kind_spec()`; [`ipc/parse.c`](../src/ipc/parse.c) numeric node arguments; [`animation.c`](../src/animation.c) curve parsing.

There are **105 compiled key/value defaults**. Setters accept arbitrary keys/strings and silently truncate them. `atoi()`/`atof()` accept garbage, trailing data, infinities and NaNs without a consistent policy. Lua profile durations are cast straight to `uint32_t`; unknown tracks and invalid curves can be silently ignored. Node ratios/move/resize parse with `atof()` while monitor scale uses stricter parsing. Cubic-bezier parsing lacks full-consumption and finite-number checks.

Fix: define key name, type, scope, default, range, enum values and apply effects once. Reuse strict conversion in IPC and Lua; validate profiles and rule values; generate the reference from the schema. Reject unsupported values of single-valued knobs such as `bsp.overflow_policy` rather than storing misleading state.

Acceptance: misspellings, negative/out-of-range durations, malformed colors, non-finite numbers and trailing text fail identically in Lua/IPC without changing live state. Every schema key has documented scope/default/range. Preserve intentional legacy key aliases.

### TD-07 — Finish semantic validation before committing Lua reloads

**P1 · open · owner: Lua/config.** Source-level finding; unit tests currently cover other error paths.

Evidence: [`config_lua.c`](../src/config_lua.c) `l_bind()`, `apply_pending()`, `shale_lua_init()`.

Staging is a good foundation, including backend-configuration rejection restoring the profile store. However, `l_bind()` stores strings without parsing the chord. `apply_pending()` removes previous Lua-owned state before `shale_bindings_add_lua()` can reject a binding; rejection is logged and the apply still succeeds. Scope prevalidation resolves role names against the old store, so a role newly declared in the same file can fail `config_for()` prevalidation. Startup logs a failed apply and returns instead of trying the next fallback candidate.

Fix: validate every staged binding, profile, scope and cross-reference against the proposed replacement before hardware/live mutations. Define complete rollback boundaries for outputs and logical state. Try the next startup candidate after apply failure. Avoid callbacks observing a mixture of old and new stores.

Acceptance: invalid combo or unknown role rejects the whole reload, emits its error, and preserves old binds/rules/config/groups/profiles. A newly declared role can be used in that same file. A valid system or embedded fallback is used after user-config apply failure.

### TD-08 — Share monitor migration and handle floating windows in role collapse

**P1 · open · owner: monitors/workspaces.** Source-level gap, also recorded historically.

Evidence: [`monitor.c`](../src/monitor.c) `migrate_floating_toplevels()`, `shale_monitor_unbind_output()`; [`workspace_group.c`](../src/workspace_group.c) `local_fallback_monitor()`, `unlink_monitor_local()`, `shale_workspace_role_collapse()`.

The role path returns before ordinary floating migration runs. Collapse/move-to-fallback splices desktops and frees the old monitor, but does not perform the floating geometry migration/clamping done in the ordinary disconnect path. This can leave windows at off-output coordinates. The file explicitly says its fallback helper was reimplemented because the original is static; monitor unlink/splice mechanics are also duplicated.

Fix: share a narrowly scoped migration operation that establishes destination visibility, floating/fullscreen geometry, focus/history, config cleanup and role semantics before removing the source. Keep temporary-collapse versus permanent-move restoration distinct.

Acceptance: exercise tiled, floating and fullscreen windows under park/collapse/move-to-fallback on outputs with different sizes/positions. Every window remains reachable; identity reconnect restores only the policies that promise it; zero-live-output recovery is tested.

### TD-09 — Resolve the repeat-default mismatch and restore the contract gate

**P1 · closed 2026-11-04 (default mismatch); per-binding repeat remains product work · owner: config/tests.** Reproduced twice.

**Resolution 2026-11-04:** the default is `0` (compositor keybind repeat disabled) in `config.c`, the reference and `test/contract/config.sh`, and the contract passes. The contract now also restores `0` rather than `600` after its mutation checks. The expected `super+q` unbind failure in `test/contract/wm.sh` goes through `expect_fail` with its exact message (`no such binding 'super+q'`), so it no longer prints an unlabelled error. Global/per-binding repeat inheritance (see the daily-driver plan) remains open as a feature, not as this mismatch.

Evidence: [`config.c`](../src/config.c) `bindings.repeat_delay_ms = "0"`; [`test/contract/config.sh`](../test/contract/config.sh) expects `600`; [configuration reference](reference/configuration-and-features.md) describes the current default.

Decide whether repeat should be disabled by default (`0`) or start after `600` ms. The existing source/reference agree on `0`; the contract disagrees. Do not change product behavior just to satisfy a stale assertion. Also clarify the `super+q` unbind diagnostic so expected errors do not obscure actual failures.

Acceptance: intentional documented default, matching contract assertion, and all 17 current Shale tests green. Record the decision/evidence here.

### TD-10 — Assert the compositor's own exit status in contracts

**P1 · open · owner: tests/lifecycle.** Confirmed harness gap.

Evidence: [`test/contract_test.sh`](../test/contract_test.sh), [`test/contract_restart_cleanup.sh`](../test/contract_restart_cleanup.sh), other smoke cleanup functions; historical [perf plan](archive/docs/perf-plan-2026-07-29.md).

Most scripts check the `wm -q` IPC response, then kill leftovers/remove logs without `wait` and a compositor exit-status assertion. A teardown crash can pass the test. The old perf investigation documented exactly this failure mode and a teardown fix; that fix's existence does not repair the harness.

Fix: wait with a timeout, assert clean exit, reap client/subscriber processes, preserve failure diagnostics until collected. Keep signal-based cleanup for test failures separate from the expected quit path.

Acceptance: a deliberately crashing/aborting fixture makes the harness fail; a normal quit and hard restart prove exit/reexec behavior and cleanup, including an active lock/capture session.

### TD-11 — Make behavior and documentation checks ordinary CI gates

**P1 · open · owner: build/CI.** Confirmed workflow gap.

Evidence: [CI workflow](../.github/workflows/ci.yml), [coverage scripts](../scripts/check-user-surface-coverage.sh), [`test/meson.build`](../test/meson.build).

Contract CI is restricted to `workflow_dispatch`; normal pull requests run units, formatting and documentation gates. This consolidation adds user-surface coverage and wiki integrity to CI; the automatic contract lane remains open work. Name/literal coverage cannot catch TD-01–09. The Arch rolling container/dependency setup and duplicated package lists also make the environment less predictable.

Fix: establish a renderer-capable automatic PR lane; explicitly provision required Python/Xwayland/client libraries. Run user-surface and wiki-link/inventory checks. Add targeted parser/transport/config/lock checks, then sanitizers for pure logic and lifecycle where supported. Record required versus optional dependency tests.

Acceptance: deleting a required parser behavior, breaking a doc target or causing a contract failure blocks a normal PR. Missing renderer/dependencies are reported as setup failures or explicit supported skips, never interpreted as validation passes.

### TD-12 — Replace configure “wiggle” with committed/pending geometry

**P1 · open · owner: rendering/surfaces/tree.** Confirmed architecture debt, not a newly reproduced visual regression.

Evidence: [`surface.c`](../src/surface.c) `shale_toplevel_request_tiled_size()`, `reassert_tiled_size_if_undersized()`, `sync_toplevel_content_crop()`; [`tree.c`](../src/tree.c) outer-box/border application; [render audit](archive/docs/rendering-parity-audit-2026-09-10.md).

The current code tracks requested sizes, sends a one-pixel alternate configure and later reasserts the target, while applying layout/border geometry immediately and scaling root content. There is no coherent layout transaction waiting on acknowledged/committed geometry. Earlier multi-surface stretching fixes exist; they do not solve synchronization.

Fix in slices: requested versus committed geometry/configure serials; bounded transaction readiness/timeouts; last-committed clipping/snapshot behavior for late clients; then view-level animation transforms. Preserve SceneFX-owned damage handling.

Acceptance: a deliberately slow/fixed-size client, GTK/Ghostty, popups/subsurfaces and Xwayland resize/tile/fullscreen correctly with animation/blur on and off. Compare settled and intermediate captured frames; avoid mid-drag jitter. This gate precedes non-BSP layouts and zoom.

### TD-13 — Reproduce the distinct screen-share freeze and measure performance

**P1 · historical, needs repro · owner: rendering/performance.** Do not classify as a confirmed current kernel bug.

Evidence: [perf plan](archive/docs/perf-plan-2026-07-29.md), [`output.c`](../src/output.c) retry/timing, [measurement protocol](reference/perf-baseline-protocol.md), [`test/perf_capture_release.sh`](../test/perf_capture_release.sh).

The old missing KMS-commit retry was reported fixed. The remaining report is a full-display share plus new window causing a hard hang; “blocked ioctl” was an inference, not an established cause. Old perf/GPU captures were claimed to exist but their artifacts/results were not available in this workspace. No comparative sway/swayfx/bspwm+picom numeric baseline is supplied. Current blur eligibility is driven by explicit xray/mask policy in `fx.c`, so do not blindly reapply the historical “safe_cached” heuristic proposal.

**Performance progress 2026-11-04 (freeze still unreproduced).** A matched headless benchmark (Intel Iris Xe, 1920×1080, three Alacritty tiles at 85% opacity, blur 3 passes/radius 4, idle/10 Hz spinner/continuous scroll) against SwayFX 0.6 found blur costing Shale 6–8× more GPU than SwayFX, and Shale using ~1.6× its CPU. Causes and fixes:

- `blur.strength` below 10 made SceneFX re-blur every frame instead of reusing its cache; strength is now folded into the global kernel (`fx.c`), so nodes stay at strength 1.0.
- Tiled windows near a neighbour stayed on the live re-blur path; `blur.tiled_backdrop = "wallpaper"` (default) blurs tiles against the cached background, matching SwayFX's own policy (`could_container_overlap()`), with `"exact"` keeping the old behaviour.
- 72% of Shale CPU during scrolling was linear config lookups from per-commit effects; the config store is now hash-indexed with scoped-key counters (`config.c`).

Result (compositor GPU % / CPU %): spinner 0.69/1.7 → 0.08/0.9 (SwayFX 0.09/0.9); scroll 9.99/9.0 → 2.68/4.3 (SwayFX 3.07/4.1); idle 0/0 for both. New diagnostics: `shalec query --blur` (per-node cached/live path, reason, blocker, frame counters), `--perf` `frames_rendered`/`damage_px`/`blur_nodes_cached`, `--windows` `content_size`. Not measured: bspwm+picom (needs a real X session). Remaining live-blur cost is floating windows and layer surfaces, as in SwayFX.

Acceptance: reproduce against identified binary/dependency versions, collect userspace stacks/core/kernel evidence and render-lock state, resolve or explicitly bound the remaining freeze. Capture clean optimized runs with shared workload and CPU/RSS/PSS/GPU/frame timing. Compare current blur and SDF options, including Overview under churn. Set numeric budgets only after measurements exist.

### TD-14 — Make dependency provenance and build paths reproducible

**P1 · open · owner: build/rendering.** Confirmed configuration mismatch/risk.

Evidence: [`meson.build`](../meson.build), [`src/meson.build`](../src/meson.build), [SceneFX wrap](../subprojects/scenefx.wrap), [wlroots wrap](../subprojects/wlroots.wrap), [`flake.nix`](../flake.nix).

The SceneFX wrap pins a post-0.5 artifact-fix commit, but `dependency('scenefx-0.5')` accepts an installed compatible version first; the wrap does not guarantee that deployed builds contain those fixes. `src/meson.build` injects a hardcoded nested wlroots protocol-build directory even when using system dependencies. Nix declares a development shell but omits the direct LuaJIT dependency present in Meson and does not provide a package/check output.

Fix: choose and document system/fallback support policy, record actual runtime/build versions/revisions, avoid reliance on nested subproject-private paths, and declare all direct dev dependencies. Rebuild in isolated directories for both supported modes.

Acceptance: fresh system-dependency and pinned-fallback builds succeed or unsupported modes fail clearly; no private subproject include path is required for a system build. Capture tests can identify actual dependency provenance. Nix configure finds LuaJIT through declared inputs.

### TD-15 — Provide a portable, tested first-run configuration

**P1 · open · owner: config/packaging.** Confirmed source/sample mismatch.

Evidence: [`config_lua.c`](../src/config_lua.c) embedded fallback/load order; [`config.c`](../src/config.c); [`.config`](../.config/init.lua) and [`contrib/user-config`](../contrib/user-config/init.lua).

Embedded bindings assume `foot`, scratchpad assumes `alacritty`, and desktop 1–9 bindings exist before a matching desktop ring is guaranteed. There are two tracked Lua example trees that already differ; only `idle.lua` is byte-identical. Machine-specific autostart/monitor examples are mixed with general examples. `/etc/xdg/shale/init.lua` is searched but not installed.

Fix: one portable installed default and clearly labeled optional local/effects/monitor/group examples. Define terminal dependency/fallback and desktop creation behavior. Keep the user's actual home config untouched.

Acceptance: a clean temporary HOME/config environment and package installation can launch a terminal, close/move/focus/float a window, create/switch desktops and recover from a bad user config using only shipped files.

### TD-16 — Tighten state-load validation and restoration semantics

**P1 · open · owner: IPC/state/config.** Source-level finding.

Evidence: [`ipc/state.c`](../src/ipc/state.c) `shale_wm_load_state()`, staged binding/config validation; [state contract](reference/ipc.md).

The version check only rejects numbers above `2`, admitting negative and fractional values. Binding validation checks array shape but defers actual chord parsing until state mutation. State schema, config/profile provenance, and “restore configuration versus restore live clients” semantics need explicit versioned boundaries. Synchronous filesystem reads in the event loop should also be bounded by a deliberate policy; the existing size check is useful but insufficient for arbitrary special paths.

Acceptance: unsupported/fractional versions, invalid chords, invalid config, duplicate keys and malformed input reject before mutations. A supported dump round trip preserves documented state and does not promise reconstruction of client processes. No FIFO/special-file request wedges the session.

### TD-17 — Split large modules around ownership boundaries

**P2 · open · owner: architecture.** Maintainability debt, not proof that file length alone causes bugs.

Evidence: [`tree.c`](../src/tree.c) **2,971 lines**, [`surface.c`](../src/surface.c) **2,475**, [`ipc/dispatch.c`](../src/ipc/dispatch.c) **1,830**, [`shale.h`](../src/shale.h) **1,535**, [`ipc/parse.c`](../src/ipc/parse.c) **1,469**, [`overview.c`](../src/overview.c) **1,349**, [`config_lua.c`](../src/config_lua.c) **1,237**, [`seat.c`](../src/seat.c) **1,129**.

Tree algorithms, scene translation, effect resolution, borders, feedback, floating/fullscreen and event emission share one module. Surface management mixes protocol lifetimes, capture scenes, snapshots and animation. The central header exposes state and heavyweight protocol headers to nearly everything.

Fix incrementally behind stable internal APIs: pure BSP model; scene/border/effects translation; surface/protocol lifetime; snapshot/capture; input modes; per-subject IPC dispatch; staged Lua validation/apply. Split headers by subsystem and forward-declare where practical. Keep units compiling without a live compositor.

Acceptance: no behavior change in extraction commits; current unit/contracts pass; ownership is explicit; adding a layout/input mode does not require copying tree/scene lifetime logic.

### TD-18 — Share retained-buffer capture and transform primitives

**P2 · open · owner: rendering/overview.** Similar mechanisms with intentionally different lifecycle requirements.

Evidence: [`surface.c`](../src/surface.c) retained close snapshots and box interpolation; [`overview.c`](../src/overview.c) card buffer capture/transform; [`seat.c`](../src/seat.c) preview tween; [`layer.c`](../src/layer.c) animation.

Separate copies of capture/offset/scale/corner/opacity logic make fixes such as “preview at full opacity” hard to propagate safely. Extract the buffer snapshot/transform/lifetime primitive, while leaving close-animation and Overview state machines separate. Do not create a generic UI framework or a second damage engine.

Acceptance: popups/subsurfaces, buffer replacement/destruction and retained references behave consistently in Overview and close animation; churn releases references and source opacity does not leak into preview policy.

### TD-19 — Remove demonstrated duplication selectively

**P2 · open · owner: IPC/monitors/input/tests.** Exact-block scan plus source inspection.

| Repeated mechanism                                 | Locations                                       | Appropriate action                                                                           |
| -------------------------------------------------- | ----------------------------------------------- | -------------------------------------------------------------------------------------------- |
| `strbuf`, capacity growth and append               | `ipc/query.c`, `ipc/state.c`, `ipc/subscribe.c` | One private utility; fixes TD-04 without three copies.                                       |
| JSON escaping                                      | `ipc/query.c`, `ipc/state.c`, `ipc/dispatch.c`  | One writer, independently decoded fixtures.                                                  |
| `write_all` and wire sizes                         | `ipc/server.c`, `shalec/main.c`                 | Shared wire definitions; retain different event-loop versus blocking CLI transport policies. |
| Fallback selection, monitor unlink, desktop splice | `monitor.c`, `workspace_group.c`                | Shared ownership/migration operations; TD-08.                                                |
| Action substitution and whitespace argv splitting  | `easymotion.c`, `overview.c`                    | One bounded action parser; document quoting policy instead of implying shell semantics.      |
| Close/unmanage preparation                         | `surface.c`, `xwayland.c`                       | Audit protocol-specific differences before extracting common management cleanup.             |
| Repeated `CHECK` macros / fixtures                 | Unit test sources                               | Small test support header if it improves diagnostics; low urgency.                           |
| Session launch, wait, cleanup, status sampling     | Shell test/TTY scripts                          | Small shared harness; TD-10/24.                                                              |

Tiny local clamp/lerp helpers and repeated immutable profile entries are not a reason to introduce an oversized utility layer. Lua entry-specific copying should remain local where semantics differ.

### TD-20 — Align names and formatting with a practical house style

**P2 · open · owner: maintainers.** Source/style mismatch; format tool unavailable here.

Evidence: [`shale.h`](../src/shale.h), [`ipc.h`](../src/ipc.h), [`overview.c`](../src/overview.c), [`src/meson.build`](../src/meson.build), [style guide](reference/STYLE_GUIDE.md).

Public names are generally `shale_*`, but project enum constants mix `SHALE_*` with `NODE_*`, `DIR_*`, `EVENT_*`, `ROLE_*`, `CHORD_*`; IPC uses its own `IPC_*`, `SEL_*`, `NACT_*` conventions. The house guide's blanket prefix rule does not reflect this. `shale_hkd_state` survives the removed helper and now describes native bindings. `mon`/`desk` versus `monitor`/`desktop`, `d1`/`d2`/`ivalue` in command actions, and “extrema”/“brother” tree names obscure roles. Overview contains one-line blocks and nested ternaries despite the guide; some config/Meson indentation differs.

Fix: explicitly choose permitted subsystem prefixes, name units and roles clearly, rename legacy binding state, replace overloaded action fields with tagged payloads as parser work proceeds. Keep published config keys and wire vocabulary compatible. Run formatting in a separate mechanical commit after correctness fixes.

Acceptance: no protocol rename, consistent new names, formatter gate passes; style documents describe actual exceptions. Prefer `duration_ms`, `refresh_hz`, `source_box`/`target_box`, `focused_monitor` over context-free abbreviations in new code.

### TD-21 — Reject truncated names, rules, commands and action templates

**P1 · open · owner: config/IPC/rules.** Confirmed silent-truncation paths.

Evidence: [`config.c`](../src/config.c) fixed key/value buffers; [`config_lua.c`](../src/config_lua.c) `SHALE_STR_COPY`, flattened rule options; [`rule.c`](../src/rule.c) `option_value()`; [`keybind.c`](../src/keybind.c) combo buffer; [`overview.c`](../src/overview.c) action buffer/splitter.

`snprintf`/`strncat` safely bound memory but many callers ignore truncation. Distinct long identities/names can become indistinguishable, a Lua command can be cut mid-token, and rule values with spaces lose semantics in the flatten-to-text/`strtok` round trip. Modal action splitters stop at their argument cap without an explicit overflow error.

Acceptance: maximum supported sizes documented, oversized input rejected before application, rule values with spaces either supported structurally or rejected clearly, and action quoting behavior specified/tested. Reuse checked-copy helpers only where failure can propagate.

### TD-22 — Make subsystem cleanup and ownership complete

**P2 · open · owner: lifecycle.** Source-level cleanup debt; leak quantities are unmeasured.

Evidence: [`main.c`](../src/main.c) startup returns/shutdown; [`config_lua.c`](../src/config_lua.c) no-op `shale_lua_finish()`; [`history.c`](../src/history.c) process-global history; [`log.c`](../src/log.c) file state; unit fixtures.

Initialization has several early returns after allocating resources; normal shutdown does not visibly clear every config/rule/profile/group/autostart store. OS process exit hides this, but reusable test fixtures and future in-process lifecycle changes cannot rely on it. Abort-on-OOM helpers coexist with checked raw `calloc` in pure Overview layout and unchecked `strdup` response construction; allocation policy needs intentional exceptions. Preserve existing listener-detachment/backend-before-scene ordering rationale.

Acceptance: matching init/finish responsibilities, partial-startup cleanup, idempotence where promised, server-owned history or explicit reset, and sanitizer/leak checks with repeated fixture init/reload/teardown. Do not change recoverable allocation behavior merely to satisfy a blanket style rule.

### TD-23 — Make logging levels and rotation predictable

**P2 · closed 2026-11-04 · owner: observability.** Source-level rough edges.

**Resolution 2026-11-04:** normal startup logs at INFO; `-d` enables Shale and wlroots debug. Every line is `[LEVEL] YYYY-MM-DD HH:MM:SS.mmm message` on stderr and in the file (level first, so existing prefix parsers keep working). `shale_log_set_file()` rejects a path too long to rotate instead of storing a truncated one. Rotation reports a failed rename on stderr and truncates in place to keep the size bound, and reports a failed reopen before disabling the file sink. `test/test_log.c` covers line format, over-long paths and one rotation. File writes still flush per line, which is acceptable at INFO; debug runs are not performance baselines.

Evidence: [`main.c`](../src/main.c) hardcoded debug initialization; [`log.c`](../src/log.c) rotation/path handling; [`output.c`](../src/output.c) frame diagnostics.

Normal startup enables both Shale and wlroots debug logs with no CLI verbosity selector. File writes flush synchronously; debug/per-frame output can affect observed performance. `shale_log_set_file()` opens the supplied path before truncating its stored rotation path, and rotation ignores rename/reopen failures. Log output has no common timestamp in the wrapper.

Acceptance: documented quiet/debug controls, consistent timestamps, bounded rotation with checked path/error behavior, and comparable perf runs with logging policy recorded.

### TD-24 — Consolidate shell launch helpers and remove misleading options

**P2 · open · owner: scripts/tests.** Confirmed duplicated workflows.

Evidence: [`test/phase4_tty_daily_drive.sh`](../test/phase4_tty_daily_drive.sh), [release variant](../test/phase4_tty_daily_drive_release.sh), [`scripts/clean_launch.sh`](../scripts/clean_launch.sh), memory/perf scripts.

Debug/release daily-drive scripts duplicate hundreds of lines. `BUILD_ONLY` means `--no-build`, which is misleading. Several helpers still advertise `--pixman` although the SceneFX runtime requires its GLES path; `main.c` always constructs the FX renderer. Cleanup, waits, shell-global helper variables and JSON parsing by `sed` are repeated and brittle.

Acceptance: one parameterized launch flow, clear option names, invalid renderer options rejected with actionable guidance, shared bounded cleanup/waits and structural JSON parsing where tests inspect nested state. Syntax and shell lint pass. Manual helpers remain opt-in.

### TD-25 — Close behavioral test blind spots and inventory unregistered tests

**P1 · open · owner: QA/input/rendering.** Confirmed coverage limits.

Evidence: [`test/meson.build`](../test/meson.build), [test inventory](evidence/audit-inventory.md), [testing reference](reference/testing.md).

TD-01 adds real keyboard dispatch and repeat/chord cancellation regressions plus a real two-output lock/capture contract. Modifier release/replay, physical pointer drag/cancel, touch fallback/multitouch, tablet and real decoration-client behavior still need dedicated evidence; parser/layout tests cannot establish them. Layer-shell smoke source exists but is not a Meson target. Retired effect/Lua/visual scripts are still cited by historical docs; sample captures alone do not distinguish correct blur from merely nonblank frames. The main contract shares mutable shell/session state across fragments, so order dependence is intentional but costly to debug.

Acceptance: register or explicitly classify every helper, add focused regressions for TD-01–12, test role reconnect with controlled identities, add reference/differential image assertions, and make individual subject failures reproducible. Hardware-only checks stay in the matrix below with explicit evidence.

### TD-26 — Normalize CLI help, error status and version reporting

**P2 · closed 2026-11-04 for help/version/exit status; subscription read handling open · owner: CLI.** Confirmed behavior from source.

**Resolution 2026-11-04:** `shale -h/--help` and `-v/--version` (version from Meson's `SHALE_VERSION`, plus the wlroots version) exit 0. Unknown options and stray arguments print usage to stderr and exit 2. `shalec -h/--help/-v/--version` work without a running compositor; a missing subject exits 2. `test/cli_contract.sh` asserts all of these. Still open: `EINTR`/read-error handling on subscription reads and a documented exit-status policy for wire versus exec errors.

Evidence: [`main.c`](../src/main.c) `getopt()` default/extra-argument handling; [`shalec/main.c`](../shalec/main.c).

`shale` returns success for unknown options and extra arguments, has only terse usage and no version output. `shalec` has no dedicated help/version path. Subscription reads do not retry `EINTR` or distinguish read errors from clean EOF, and errors collapse wire parse/exec statuses to the same exit value without a documented policy.

Acceptance: both binaries have coherent help/version tied to Meson version and dependency provenance; malformed invocation fails; subscription interruption/error behavior is predictable and documented.

### TD-27 — Make installation and distribution safe

**P1 · open, release gate · owner: packaging.** Source inventory plus historical install audit.

Evidence: [`meson.build`](../meson.build), [`src/meson.build`](../src/meson.build), [`shalec/meson.build`](../shalec/meson.build), [`flake.nix`](../flake.nix), [old release audit](archive/docs/release-readiness-v0.1.0.md).

Only binaries have project install targets. Session entries, portable config, man pages, services, migration guide, packages and Nix package outputs are absent. Fallback dependencies can contribute install targets; the old count of 397 was not recomputed here. Relocating the debug screenshot into the history folder cleans the root but does not exclude it from a source archive by itself.

Acceptance: project-owned install manifest, controlled dependency install policy (system `nofallback` or explicit exclusion), staged DESTDIR inspection, portable defaults, package-only clean-VM/greetd test and intentional source-archive contents. Arch/BasaltOS is the existing primary target; Debian remains optional. No tag/publish is part of this audit.

### TD-28 — Keep one record and eliminate semantic documentation drift

**P1 · structural consolidation closed 2026-10-05; semantic reference maintenance open · owner: docs.**

Implemented by this change: previous planning/status/audit records archived with supersession notices; this reconciled ledger established; functional references/research moved; source/script/CI documentation paths updated; identical workspace research copies deduplicated; loose evidence relocated. [Manifest](migration-manifest.json) preserves provenance.

Still open: generated typed config documentation (TD-06), API/protocol semantic alignment, current architecture boundaries (TD-17), exhaustive behavior coverage (TD-25), and missing original PRDs listed below. A repaired link is not restored requirement content. Reference pages must link here instead of adding another implemented/planned table.

Acceptance: the wiki checker passes, new planning changes modify this ledger, and each API change updates its normative reference and relevant tests in the same change.

### TD-29 — Obtain actionable evidence for old crashes

**P2 · historical, needs repro · owner: lifecycle/debugging.**

The old phase audit records two prior GPFs in `libwayland-server.so` at the same instruction address. No core/backtrace/kernel evidence is present here. Do not conflate these with the separately fixed listener-teardown abort or current lock/migration risks. Capture versioned cores/backtraces and exact reproduction before assigning a root cause. If reproduction requires external system access, record that prerequisite here and keep unrelated debt work moving.

### TD-30 — Finish the implemented Overview contract before extending it

**P2 · open · owner: overview/QA.**

The archived PRD expects jump labels/desktop labels; current implementation handles keys/selections but does not render that text. Connected-output modes including activities exist. Parked/collapsed-role previews, scratchpad previews and desktop creation/removal from the overlay remain follow-on features, not silently complete. Validate multi-surface fidelity, selection across churn, modifier-release handling, blank/missing buffers, empty desktops, hotplug during transitions and GPU/perf cost before adding more modes.

Acceptance: implemented core acceptance items are either demonstrated or explicitly revised here, and deferred interactions retain clear scope/dependencies. Share primitives through TD-18, preserve the no-client-resize preview contract.

## Daily-driver remediation plan

> [!important] 2026-10-14 implementation authorization
> The user has now requested implementation of **all 58 audit entries**, each with purpose, rationale, implementation/code surface, documentation and evidence, with a separate Conventional Commit for each protocol. This supersedes the earlier limitation that the plan did not promise all missing protocols and reopens the earlier virtual-pointer exclusion. Missing dependency/hardware capabilities remain explicit blockers, not fake implementations. [[Wayland protocol catalogue]] holds the per-entry technical reference; this master remains authoritative for scope, sequence and completion.

Updated **2026-10-14**. This section incorporates the user's observations and the source-only Wayland completeness audit at commit **2b19119**. It is the authoritative execution plan. Earlier review/test results retain their original dates; the implementation progress section records the subsequent fixes and new runtime results.

### Implementation progress — 2026-10-14

**Implementation coverage: 58/58 audit entries; 0 missing implementations.** The 19 entries left unimplemented after the first batch now have code, policy and dedicated evidence. The originally partial shell, input, Xwayland and controller paths were also completed or corrected. Every entry has an individual Conventional Commit for its implementation, fix or verification; shared lifecycle/client infrastructure has separate commits. The catalogue records the commit titles and IDs. Existing fully wired protocols received targeted verification rather than redundant manager creation.

[[Wayland protocol catalogue]] is the technical reference for all 58 purposes, needs, implementation policies, code surfaces, specifications, commits, evidence and remaining acceptance. Its structured source is wayland-protocols.json; scripts/sync-wayland-catalogue.py generates the repository and vault views. Repository .wiki/evidence/wayland/WL-01.txt through WL-58.txt hold dedicated execution records. The original HTML matrix remains the dated 2b19119 audit baseline and carries an updated status banner.

**Validation: 79 passed, 0 failed — 17 unit and 62 contract tests.** The final suite, dependency identities and SHA-256 hashes of the code/tests are recorded in .wiki/evidence/wayland/completion.txt against source/test commit 2136435. Tests use isolated headless outputs and an Intel GLES2 render node; the explicit-sync unit exercises real DRM timeline signaling without physical scanout. Tests include wire payloads, clipboard/DnD FD transfers, independent transient seats, IME context/composition/grabs, constraints/gestures, activation/workspace controls, window/layer states, surface lifecycle and actual output/window captures. Tablet and lease tests are synthetic policy/backend tests. Dedicated logs do not all provide the same depth of proof.

**Release acceptance remains open.** No physical display, NVIDIA/Vulkan/game, real touchpad/tablet, VR headset, fresh login or portal/PipeWire application acceptance was performed. Gamma on a headless backend correctly reports unsupported; explicit sync, lease, tearing and export capabilities are gated by their backend. SDR color support does not advertise HDR/ICC capabilities. The catalogue lists exact unrun lifecycle/pixel/hardware cases rather than treating global advertisement as conformance. This implementation work does not certify Shale as a daily driver or close the unrelated IPC/config/render-freeze debts. No production session was replaced or restarted.

The all-58 implementation stage is complete; the remaining protocol work is the documented acceptance and application/hardware validation stage. TD-09's per-binding repeat overrides and TD-30/31's Overview/workspace/monitor-focus observations remain separate product work in the plan below. Application keyboard repeat and configurable XKB/libinput settings are now implemented under WL-07.

### User observations and required behavior

Extend **TD-30** with these reported failures and acceptance requirements:

- **Activities previews are static**, including the current workspace. Current/visible clients must refresh their previews on new commits while the overlay stays open. Check window cards and the workspace strip separately; the strip currently has no individual thumbnails. Hidden desktops may retain last-committed buffers. Forcing hidden clients to repaint remains deferred under F-11.
- **Workspaces selection does not switch workspace.** Enter, Space and click must activate the chosen desktop, including empty ones. Choosing a window also focuses it. Escape cancels.
- **Switch selection does not take you to the target.** Enter/click or the configured modifier release must reveal the selected window's desktop and focus it. Escape restores prior focus. Verify the actual invoking binding and release modifier.

These are user observations pending reproduction. Source has dirty-buffer reconciliation and pending selection dispatch after the closing animation; investigate those paths rather than assuming they are absent. Preserve the no-client-resize preview contract and TD-01 lock/capture isolation.

Extend **TD-09**: keybind repeat must have global delay/interval settings and per-binding overrides. Omitted fields inherit independently; explicit disable wins. Keep enable/disable separate from numeric timing in the proposed schema so immediate start is unambiguous. Validate timing values and reject invalid reloads atomically (TD-06/07). Resolve effective settings at repeat start and stop repeat on key release, modal entry, focus loss, lock and successful reload. Preserve current defaults until the existing default mismatch is deliberately resolved; then update reference, examples and contract together. Application keyboard repeat is a separate setting, covered by TD-32.

Acceptance for TD-09: global inheritance, partial/full local overrides, explicit disable, invalid values, rejected reload preserving old settings, and release/modal/lock/reload cancellation. Replace the old fixed test-count expectation with actual current unit/contract counts and evidence.

### Additional debt from observations and audit

The following items preserve the requested scope and acceptance gates. TD-32–36 now have compositor protocol implementations and headless evidence linked from the catalogue; physical/application acceptance and broader configuration requirements remain open. TD-31 and TD-37, together with TD-09/30, retain their independent work and release gates. They supplement TD-01–30 rather than replacing existing priorities.

| ID / responsibility | Required change | Acceptance |
| --- | --- | --- |
| **TD-31 · P1 · workspace/focus** | Preserve the initiating live monitor across numbered workspace-group changes, including empty destinations. New windows and subsequent moves use that monitor unless rules or an explicit destination say otherwise. Overview selection on another monitor intentionally activates that target. Investigate the group activation loop: it focuses each member desktop in sequence, a possible source of last-member focus stealing. | From every output in two/three-monitor setups, switch populated/empty groups, launch a terminal and move a window; assert visible desktop, active monitor and destination. Repeat single-desktop changes and role collapse/reconnect (TD-08); use deterministic fallback on unplug. |
| **TD-32 · P1 · input/config** | Add validated libinput settings for tap, natural scrolling, acceleration and disable-while-typing, with capability checks. Add XKB layout/variant/options, initial numlock and configurable application repeat; combine keyboard modifier state coherently. Apply settings on hotplug/reload through TD-06/07. | Real touchpad and two-keyboard checks; app-observed layouts/repeat; unsupported capability handling; hotplug and invalid reload rollback. Keep application repeat separate from compositor keybind repeat. |
| **TD-33 · P1 · shell/focus** | Honor fullscreen requests and requested outputs. Keep clients managed until actual unmap/destroy, rather than unmanaging after the close timeout. Unconstrain edge/nested popups. Correct fullscreen/layer and X11 menu stacking; layer-shell on-demand/exclusive focus and popup ordering. Route activation to visible desktops under deliberate activation policy. | Browser/mpv fullscreen; unsaved prompt after more than two seconds, Cancel/Save/Discard; nested menus on scaled/rotated outputs; X11 menus; hidden-desktop activation; layer keyboard focus. Use TD-12's tested geometry boundary. |
| **TD-34 · P1 · seat/security** | Add primary selection and validated seat drag requests, drag icons and full cancel/destruction teardown. Investigate data-control exposure to security-context clients: define intended clipboard permissions before changing filtering. Treat this finding as an immediate security-policy review. | Real middle-click paste and file/text DnD; source/target close mid-drag; transfer interrupted by lock; permitted/denied clients see the intended globals and cannot bypass policy. |
| **TD-35 · P1 · session/output** | Implement idle-inhibit and output-power management. Define visibility/mapping/hidden-desktop and locked-session policies. Coordinate built-in idle and external notifier consumers, release destroyed inhibitors and restore output/focus on wake. An inhibitor must not defeat explicit user lock. | Playback inhibits according to policy; stopping/closing releases it; hidden playback follows documented policy; manual lock, physical multi-output power-off/wake and suspend/resume work. |
| **TD-36 · P1 · output/startup/packaging** | Remove duplicate dmabuf advertisement while preserving required renderer/SHM setup and feedback. Match advertised monitor modes before custom fallback; define omitted-refresh selection. Apply integer-scale validation consistently through Lua/IPC/output-management. Start enabled Xwayland independently of the startup-command option. Through TD-27 ship a session entry and safe XDG/dbus/systemd activation environment for portals. | Intended globals once; capture regression passes; EDID/refresh selection; invalid scale rejected atomically; X11 app launch with/without startup command; package-only session launch, portal file picker and screen sharing. |
| **TD-37 · P1 for affected users · input/rendering** | Add relative pointer/constraints with lifecycle and lock handling; text-input-v3/input-method-v2 with focus/popups; a restricted virtual-keyboard policy. Implement explicit sync after checking pinned wlroots/SceneFX support, synchronization ownership and fallback. Missing advertisement alone does not prove a particular NVIDIA failure. | Real pointer-lock/Blender escape/unlock; IME preedit/commit across focus changes; permitted/denied virtual keyboard; Wayland/Xwayland Vulkan on target NVIDIA driver, with recorded hardware/build evidence. |

### Implementation order and exit gates

1. **Baseline and trustworthy checks.** Reproduce the five user observations with actual config, commit, output layout, commands and modifier. Resolve TD-09's default mismatch and TD-10/11 exit/CI gates; add focused regressions for reproduced failures. Investigate TD-34's isolation policy immediately. Record headless and physical evidence separately.
2. **Selection and monitor focus (TD-30/31).** Trace selected IDs through closing, teardown and dispatch. Share visible-target activation where appropriate across Overview and shell activation. Preserve initiating monitor on group changes. Gate: Enter/click/release/Escape, empty desktops, target destruction and hotplug work on two/three outputs. Check actual focused client and visible desktop, not just successful IPC replies.
3. **Live previews and repeat (TD-30/09).** Trace source commits → dirty marking → frame scheduling → retained-buffer replacement in Activities. Add global/local repeat inheritance through validated config boundaries. Gate: clock/video preview changes over multiple captured frames without reopening; hidden clients are not forced to repaint; repeat inheritance and cancellation cases pass. Preserve lock isolation.
4. **Window and session correctness (TD-33/36).** Prioritize unsaved-window lifecycle, fullscreen, popups, Xwayland startup, output globals/modes and consistent scale validation. Package session/environment work through TD-27. Gate: focused behavioral regressions and real-client checks; geometry changes depend on a defined TD-12 boundary.
5. **Everyday input and data flow (TD-32/34/35).** Touchpad/keyboard settings and grouping, primary selection, DnD, idle inhibition and power. Gate: real devices and clients, transfer/lock/wake lifecycle and reload behavior. Protocol object creation is insufficient evidence.
6. **Affected-user compatibility and release (TD-37/27/25).** Move IME, pointer lock or explicit sync earlier if required by the intended daily driver. Preserve the existing NVIDIA pre-stable gate. Gate: exact packaged candidate on a fresh install, real portals, hardware acceptance and a full-workday soak.

Existing security, IPC, configuration and geometry gates remain in force. Correctness work may proceed within a resolved subsystem boundary; unrelated feature expansion remains gated. Estimates await reproduction and a first implementation slice: helpers, listeners, permissions, teardown and hardware validation all contribute to the work.

### Completion and report maintenance

For each fix, update its debt ID here with commit, regression command/result and remaining hardware checks; update normative references and the Wayland matrix after verification. The audit's **58 protocols: 21 full, 10 partial, 27 missing** remain a dated source-wiring baseline, not a conformance score. Sweep all matrix rows after remediation; lower-priority missing protocols remain deferred candidates until their use case, policy and acceptance are adopted here. The later all-58 authorization above supersedes the original limited scope; missing entries remain explicitly open until implemented and evidenced.

A daily-driver candidate requires the existing release matrix plus working Overview selection/live current previews, stable monitor focus, global/local keybind repeat, unsaved-window safety, fullscreen/menus, physical input, selection/DnD, idle/wake, X11 startup and portals. Record unsupported IME/gaming/NVIDIA configurations explicitly until their respective gates pass.

## Unified scope and deferred feature ledger

Existing scope decisions are preserved. The old release audit's recommendation to move Overview to `0.2.0` was a proposal; it is not adopted by this consolidation. Do not interpret Meson's version string as proof of stable readiness or historical “Phase complete” as blanket current validation.

**Core:** BSP/monocle/receptacles/void/count-split; independent monitor desktop rings and output management; identity profiles; workspace groups and deterministic missing-monitor policies; scoped config; xdg-shell/Xwayland/layer-shell; rules/effect overrides; SceneFX effects; command/event IPC and `shalec`; Lua configuration/native bindings/autostart/idle; connected-monitor Overview/switch/workspace carousel; EasyMotion; scratchpad; lock/capture/decoration/session integration.

**Later stage in the existing 0.1 line:** future features remain sequenced after the core. No release-number change is made here. Basic real portal/lock operation is a release validation requirement; convenience wrappers and extra UX do not become pre-debt requirements just because an old roadmap also listed them under a phase.

| ID   | Work retained from all previous plans                  | Current disposition / prerequisite                                                                                                                                                          |
| ---- | ------------------------------------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| F-01 | Non-BSP layouts                                        | Planned; TD-12/17 must expose a clean layout-to-scene seam first.                                                                                                                           |
| F-02 | Native zoom/magnifier                                  | Planned; coherent reusable snapshot/transform primitive and measured disabled fast path first (TD-12/18).                                                                                   |
| F-03 | Touchpad gestures                                      | Planned; complete Overview interaction and workspace-group semantics, then four-finger toggle/three-finger section navigation. Touch input already exists; gestures are a distinct feature. |
| F-04 | Screenshot/clipboard IPC wrappers                      | Planned; capture/data-control protocols exist. Define command/error/dependency UX after reliable protocol and first-run validation.                                                         |
| F-05 | Fractional per-output scale                            | Implemented: IPC, Lua and output-management accept 0.5–8, rounded to 1/120. Contract-tested with wp_fractional_scale_v1; physical HiDPI QA pending.                                         |
| F-06 | Richer JSON event payloads                             | Planned; preserve frozen current shapes while fixing TD-02–05.                                                                                                                              |
| F-07 | Workspace transition animations                        | Existing config/engine hooks; deliberate end-to-end workspace UX and evidence remain incomplete. Finish synchronization/benchmarking first.                                                 |
| F-08 | Sticky window semantics                                | Flag/selectors/rules exist. Global cross-desktop visibility policy is not proven as a complete feature; specification and behavior must be reconciled before claiming it ships.             |
| F-09 | Parked/collapsed-role Overview                         | Planned extension; policy reconnect/reachability tests first.                                                                                                                               |
| F-10 | Scratchpad previews, desktop create/remove in Overview | Explicit PRD deferrals; no current implementation claim.                                                                                                                                    |
| F-11 | Force-live hidden-desktop previews                     | Deferred. Current retained last-committed-buffer behavior must not force hidden clients to repaint.                                                                                         |
| F-12 | Daily-driver application rule catalogue                | Engine exists; collect real app IDs/classes/titles, especially Electron loading dialogs, launchers and file pickers; ship portable examples.                                                |
| F-13 | Portal/OBS polish                                      | Protocols/config examples exist; basic real-client validation is mandatory release work. Rich troubleshooting/multi-GPU/fps UX follows measured evidence.                                   |
| F-14 | Additional BSP overflow policies                       | Explicit decision: only `float` for now. A concrete case where float is wrong is the unlock condition; reject unsupported values.                                                           |
| F-15 | Animated dimming transitions                    | **Partial (checked 2026-11-04).** Idle screen dim fades over `idle.fade_duration_ms` and retargets from the current value mid-fade (`src/idle.c`), and power-off fades use `idle.power_fade_duration_ms`. Still instant: inactive-window dim on focus change (`dim_inactive`, `src/surface.c`), which has no animation state yet. Lock must never wait on a fade (TD-01). |

**Excluded by existing scope:** compositor widgets/status bars, wlroots/SceneFX forks, custom Wayland protocols, Shale-owned custom shaders, third-party plugins/extension runtime. Built-in Lua config is admitted core and is not a reopened plugin decision. `shale-hkd`/sxhkdrc and `external_rules_command` were removed; keep legacy shell example clearly labeled.

### Missing historical planning documents

References existed, but these files were not found among tracked, untracked or ignored project documents:

- `prd-lua-config-core.md`, `plan-lua-config-core.md`;
- `prd-hybrid-workspace-groups.md`, `plan-hybrid-workspace-groups.md`;
- `prd-native-zoom.md`, `prd-touchpad-gestures.md`, `prd-non-bsp-layouts.md`;
- `prd-portal-obs-polish.md`, `prd-screenshot-clipboard-wrappers.md`;
- `docs/whats-next-plan-2026-08-06.md`.

The scope/requirements recoverable from existing records are incorporated above. Their full originals are **not recovered**; do not fabricate PRDs to make links look valid. Recover from a known backup/history if needed, then archive them or incorporate useful requirements here. The surviving Overview PRD/spike are preserved in [history](archive/README.md).

## Fix order and gates before more features

1. **Restore trustworthy gates:** TD-09 default decision, TD-10 clean-exit assertions and TD-11 automatic contract/wiki checks. Green units alone are insufficient. Preserve the current failure as evidence until fixed.
2. **Close security/reliability boundaries:** TD-01 lock isolation; TD-02/03 IPC backpressure/framing; TD-04/05 JSON correctness/bounds; TD-06/07/16/21 semantic validation and atomic application; TD-08 migration. Add focused regressions with each fix.
3. **Stabilize rendering and diagnose reported freezes:** TD-12 configure transactions; TD-13 measured repro/performance; TD-14 clean build/provenance; TD-25 discriminating visual/input tests. Avoid layout/zoom/animation expansion while geometry invariants are unsettled.
4. **Reduce maintenance cost in tested slices:** TD-17–20 module boundaries/shared primitives/naming, TD-22–24 lifecycle/logging/launch harnesses. Correctness fixes may extract the shared pieces they need sooner.
5. **Finish core UX and release fundamentals:** TD-15 first-run behavior, TD-26 CLI, TD-27 packaging, TD-30 Overview acceptance and F-12 rules catalogue. Validate the exact packaged artifact; add migration/man pages and a changelog before a release candidate.

The broad feature-development gate is closed until steps 1–2 have passing targeted evidence and step 3 has a defined tested geometry boundary plus an actionable disposition for the freeze/performance reports. A local change to a subsystem with a narrower resolved gate may proceed when its dependency IDs are closed here; no requirement to finish every P2 rename before unrelated work. Changes to scope or gates need a dated rationale in this file.

### Manual/hardware release matrix

| Gate                           | Required evidence                                                                                                                                                       | State in this audit                                                         |
| ------------------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------- |
| Factory session / package      | Empty user config; package-only install; session manager launch and basic window/desktops workflow                                                                      | Not run                                                                     |
| Input / idle / lock            | Physical keyboard repeat/replay/chain/release, pointer drag/cancel, touch/tablet, idle recovery, real lock/unlock/crash                                                 | Automated lock lifecycle/capture pass; physical acceptance pending (TD-01)  |
| Multi-monitor                  | Physical disconnect/reconnect/port move, role park/collapse/move/restore, floating/fullscreen reachability, scale/rotation, VT suspend/resume, kanshi/wlr-randr         | Not run                                                                     |
| Rendering                      | Real GTK/Ghostty/browser/dialog/popups/Xwayland matrix, requested/committed size, blur/corners/shadows/animation/Overview; intermediate and settled frames              | Not run                                                                     |
| Capture / portal               | Actual grim; OBS/browser/video-call monitor and window capture; cursor modes, obscured/hidden window, resize/close, sustained SHM/DMA-BUF, hotplug/scale/transform/lock | Custom smokes pass; real-client matrix not run                              |
| Performance / soak             | Comparable optimized CPU/RSS/PSS/GPU/frame data, clean analyzed perf trace, idle fast path; a full working day with profiles/reload/autostart/idle/apps/capture         | Not run                                                                     |
| NVIDIA                         | Existing stable-release decision: real proprietary-driver triple-monitor TTY effect and monitor checks                                                                  | Not run. Preserved as a pre-stable-release gate, not a per-feature blocker. |
| Fresh install / stable release | Controlled install/source manifests, docs/man pages sufficient without prior context, exact package validated on fresh Arch/greetd                                      | Not run; no release/tag approved by this audit                              |

Record hardware/driver/build identity, command/workload, raw artifact location, result and limitations for every gate. An unavailable environment is “not run” with a prerequisite, never a pass.

## Maintaining this record

For each fix: update its ID, state, date, responsibility and evidence; change relevant reference/API docs and tests together. For each new feature: add scope, prerequisite IDs and acceptance criteria here before adding parser/config entries. Do not create another `PROJECT_STATUS`, dated execution plan, “impact latest,” or roadmap outside this ledger. Large research/design pages may live in `.wiki/reference` or `.wiki/research` and link back here for status.

Edit this ledger in the Obsidian vault, then refresh the repository snapshot with `python3 scripts/sync-wiki-master.py`. Run its `--check` form to detect local divergence. The vault is authoritative; standalone clones carry a readable snapshot.

Historical material stays under `.wiki/archive` with a supersession notice. Logs/screenshots from the outer research workspace live under `../research-artifacts/2026-09/`; its `.wiki` symlink points at this repository's wiki. Upstream research clones and generated Meson/subproject directories were inventoried as dependencies/artifacts, not edited or counted as Shale-owned debt.


## Flameshot capture and disappearing overlay — 2026-10-15

> [!success] Implemented and verified in isolation; physical acceptance pending
> The final build preserves overlay rendering and input. Real Flameshot passes continuous drags across both output boundaries and across all three outputs, exact saved-pixel comparisons including native Wayland content, and Escape before the first click. The supported policy is app-specific Qt XCB plus grim capture. Native Qt multi-output fullscreen remains a client limitation.

- Source: `src/surface.c` skips managed effects for override-redirect content. Durable `x11_overlay_input_render` checks 76,800 exact pixels before, during and after real input; the old binary produced one pixel after focus. The fixture also checks immediate keyboard delivery for an interactive X11 utility.
- Keyboard: `focus=true` opts Flameshot into XWM keyboard focus while preserving unmanaged geometry/effects. Without it, a utility can draw and drag but miss Escape before its first click. Lock and exclusive layer checks remain in place.
- Persistent personal launch: `~/.local/bin/flameshot` wraps `/usr/bin/flameshot` with XCB only in Shale; the personal `org.flameshot.Flameshot.desktop` entry points to it. `~/.config/flameshot/flameshot.ini` retains `useGrimAdapter=true`. No global Qt setting was changed. An existing native Flameshot daemon must be relaunched through the wrapper before it can adopt XCB; no working daemon was terminated here.
- Native policy: one xdg-shell fullscreen surface belongs to one output. Shale does not stretch a desktop-wide screenshot into one monitor. Native multi-output support requires a suitable client overlay implementation.
- Actual application check: installed Flameshot 13.3.0 saves exact 1300×200, 300×200 and 2700×200 regions across a 3840×720 isolated desktop. Its client-reported down/right selection starts one pixel inside the anchor; comparisons use that exact rectangle, with no resampling or tolerance.

### Immediate region capture

`~/.local/bin/shale-screenshot` uses slurp then grim and saves under `~/Pictures/Screenshots`. Super+Ctrl+S selects a region; Super+Shift+S captures the full desktop. The repository copy is `contrib/shale-screenshot`.

- Preserve `rule("selection", {blur=false})` before the catch-all blur rule: matching is first-match per option. Slurp's namespace is `selection`.
- The selection layer now has a zero-duration open/show/hide/close/geometry profile. Opening animation displaced real drag input; closing snapshots could leak into the immediate capture. Other layer animations are unchanged.
- Actual slurp regression verifies sharp selected pixels under global blur, the exact saved 251×181 region (inclusive endpoints), and Escape without a PNG or hidden temporary file. The wrapper renames a hidden temporary capture only after grim succeeds.

## Paint.NET tool windows and terminal urgency — 2026-10-15

> [!success] Geometry, decoration, stacking and focus fixes built and tested
> The four Paint.NET palettes are floating Xwayland transients. Orange Ghostty is still ordinary urgency (`NODE_FLAG_URGENT`, color `#E5533D`), not a tiling state. The original request that made it urgent remains unknown.

| Area | Implementation and evidence | State |
| --- | --- | --- |
| Palette dimensions and placement | Apply min/max hints in client coordinates, add borders once, preserve partial ConfigureRequest fields and client offsets, and constrain initial/changed hints. The old observed 115×30 against 119×34 was a frame subtraction bug. In real Paint.NET the recovered Tools panel now advertises and renders 119×278 with its full icons. | Real copied-prefix app passes repeated requests; Tools input changes the main toolbar. |
| Other palettes and stacking | History 188×207, Layers 188×207, Colors 215×242; all retain transient parent and geometry. Restacking keeps palettes above their parent after parent focus, while preserving explicit layers. | Actual app and pixel/input fixture pass. No reset of original Wine data/settings. |
| Motif decorations | Respect no-border hints at map and after changes; explicit border rules override hints. Effective width also governs client offsets, clipping, input and `_NET_FRAME_EXTENTS`. Client decorations suppress default compositor corners/shadows. | Real palettes report 0/0/0/0; decorated fixture reports 2/2/2/2. Dynamic hints/rules and exact corner input pass. |
| Urgency acknowledgement | Successful normal focus clears urgency for click, keyboard binding and user activation, including same-surface focus. Animation ticks retain the orange border until acknowledgement. | Real rendered border and input regressions pass. |
| Activation requests | Check actual keyboard focus and visible desktop, rather than cached focus alone. Denied/background native or X11 requests demand attention without switching applications/desktops; requests within the already foreground Wine transient family remain usable. Already focused requests do not re-arm urgency. | Native and X11 contracts pass. Debug logs identify future attention reasons. |

### Physical menu crash and theme dropdown follow-up — 2026-10-15 11:03

> [!warning] Physical acceptance failed; replacement fix built, physical retest pending
> The user's Shale session crashed while interacting with Paint.NET top-bar menus. The Color Scheme dropdown also failed. The two remaining user acceptance checks were not attempted after the crash. Earlier isolated palette/capture checks did not cover those menu paths and were insufficient evidence for them.

- **Crash confirmed:** `/run/user/1000/shale-session.log` ends with lost Wayland connections; the kernel records Shale PID 4082364 segfaulting at **11:03:45**, inside `libscenefx-0.5.so`, offset `0x1c865`. That address resolves to `scene_node_get_root()`. This is evidence of the failed session, not an inference from a static screenshot. Original logs were preserved at `/tmp/shale-user-crash-20261015/`.
- **Reproduced cause:** a copied-prefix Paint.NET run crashes on its first File-menu attempt under gdb. `xwayland_surface_dissociate()` destroys a cached `image_capture_tree` that the Wayland surface's addon teardown has already freed. The resulting use-after-free/double destruction reaches SceneFX with an invalid scene node. The same X11 menu XID can acquire fresh Wayland surfaces repeatedly.
- **Lifetime fix:** destroy the independently owned capture scene root, then clear scene/tree/source references. Do not dereference the auto-destroyed child. Lock/unlock skips capture restoration for a temporarily dissociated X11 window; association recreates it when a real surface exists.
- **Dropdown cause:** Wine's menus and combo lists advertise `WM_HINTS InputHint=false` (observed flags 103, input 0). Shale nevertheless focused those override-redirect windows, deactivated the owner and dismissed the popup. Normal focus now respects no-input popup policy; pointer input still reaches the menu, while the owner's X11 keyboard focus/grab is retained. Explicit interactive-overlay focus rules, including Flameshot's, remain effective.
- **Replacement build:** commit `e396bad` (`fix(xwayland): repair Wine popup lifetime and owner focus`). The new lifecycle unit exercises 64 teardown/recreation cycles with both child-destruction orders and lock/unlock while dissociated. The previous `b8d3def` callback segfaults against that fixture; the fixed code passes. A real X11 popup contract verifies owner keyboard input and exact pixels through clicks/remaps.
- **Actual Paint.NET acceptance in isolation:** all four earlier palette checks pass; **21** top-bar open/Escape cycles preserve menu pixels and owner focus; **File → New** opens the real dialog; **Dark** and **Light** selections change the rendered interface to `(40,40,40)` and `(240,240,240)` at the checked settings background. This used a copy of the existing Wine data, with no reset or modification of the original prefix/settings.
- **Current checks:** **85/85** units/contracts pass, including session lock, capture revocation and security context. Evidence: repository `.wiki/evidence/desktop-repair/paint-menu-crash.txt`, `paint-menu-unit-before.txt`, `paint-menus.txt`, updated `checks.txt`, and menu/theme PNGs; the existing TV verification view is updated.
- **Next physical session:** start the new `build/src/shale`; first retest a top-bar command and Settings → Color Scheme (Dark/Light), then continue the two checks interrupted by the crash. GNOME is currently running. No active compositor or working application was restarted for this fix. Physical success is not yet claimed.

### Verification and built versus live state

- Final unit/contract suite: **85/85**, including session lock, capture revocation and security context checks. Real Flameshot and real Paint.NET application scripts also pass in isolated three-output sessions.
- Fresh inspection found GNOME running, not an active Shale session. No compositor or working application was restarted/closed. Application validation used private display sockets, private D-Bus and a copy of the existing Paint.NET data; historical process/window IDs were not reused.
- Implementation commits: `1133f1c` (overlay regression) `e65976e` (initial desktop repair), and `e396bad` (menu lifetime/focus follow-up).
- Final executable: `/home/slidy/rand/shale-research/shale/build/src/shale`. Start the next Shale session with this build; a config reload alone cannot load these source fixes. Personal launcher, desktop entry, selector profile and bindings are saved for that session.
- **Physical validation remains pending**: the user's monitor arrangement, mixed scales and real session interaction have not been exercised. Native Flameshot multi-output fullscreen remains limited; the tested practical route is XCB + grim.
- Reproduction/code/policy documentation: repository `.wiki/reference/desktop-repair.md`. Sanitized logs and actual captures: `.wiki/evidence/desktop-repair/`. Tests: `test/x11_overlay_contract.py`, `test/x11_tool_contract.py`, `test/screenshot_workflow.py`, `test/desktop_protocol_contract.py urgency`, optional `test/flameshot_workflow.py` and `test/paint_workflow.py`.
- Visual evidence and check logs: [[Projects/Shale research/tv/desktop-repair/index.html|Desktop repair verification]] on the existing Shale research TV channel.

The following copyable prompt is retained as the historical task specification; the implementation status above supersedes its original local-fix wording.

## Copyable repair prompt — screenshots, Wine palettes and urgency

Copy the following into a new coding-agent session:

```text
Fix Shale's screenshot, Xwayland tool-window, decoration and urgency issues end to end.

Repository: /home/slidy/rand/shale-research/shale
Project record: /home/slidy/Vault/Projects/Shale research/Master record.md
Personal config: /home/slidy/.config/shale
Paint.NET launch: nix run path:/home/slidy/rand/paint.nix

Follow the project's AGENTS.md instructions. Use the existing Shale research vault folder and TV channel. Read the master record's October 15 screenshot and Paint.NET sections before changing anything. Inspect the worktree and running session afresh; process IDs, X11 window IDs and display sockets in previous observations are not stable. Preserve existing user changes.

Existing uncommitted work to review and finish:
- src/surface.c skips managed effects on override-redirect Xwayland surfaces. Previously, clicking a correctly positioned Flameshot overlay reduced it to 1x1 because it had neither managed-node nor scratchpad geometry. An isolated pointer-click/capture probe showed 1 visible pixel before versus 76,800 after for a 320x240 overlay. Make this a durable automated regression.
- src/tree.c and src/shale.h expose shale_toplevel_border_width(); src/xwayland.c converts X11 client geometry to Shale's outer box before/after size hints. test/x11_client.c adds repeated fixed-size transient requests. Old binary returned 196x116 against 200x120 hints; patched binary preserves 200x120. Review position conversion, partial configure masks, frame offsets and borderless behavior too; the current test only asserts dimensions.
- Both Xwayland contracts and 17 unit tests passed. These are local fixes, not evidence that the running session or physical applications are fixed.

Complete all of the following:

1. Screenshot workflow. Make Flameshot capture the actual desktop and support click-drag selection without displacement, disappearing content, blur or lost input across the user's three monitors. Its native Qt Wayland overlay tried to span the desktop while Shale placed it fullscreen on one output. QT_QPA_PLATFORM=xcb aligned the overlay, exposing the separate 1x1 bug. Diagnose the native placement issue and implement the correct compositor/client policy; do not stretch an ordinary screenshot into one monitor or declare success from a static image. If an Xwayland launch is the supported practical solution, make it app-specific, persistent and verified, and clearly record any remaining native limitation. Do not globally change Qt's platform.

2. Region selector. ~/.local/bin/shale-screenshot uses slurp then grim and saves to ~/Pictures/Screenshots. Slurp's layer-shell namespace is "selection". The personal catch-all blur rule blurred its transparent overlay. A selection blur=false exception now precedes the catch-all in ~/.config/shale/rules.lua. Rule matching is first-match per option. Preserve and verify sharp selection, correct saved pixels and cancellation without producing a bogus file.

3. Paint.NET palettes. Fix repeated sizing/placement loss for Tools, Colors, History and Layers under Wine/Xwayland. They are floating transients of the main Paint.NET window. Tools was 115x30 content despite a 119x34 fixed-size hint. Honor client size hints in client coordinates, maintain stable geometry across repeated requests, and preserve palette interactivity and parent relationships. Verify the actual Tools panel can display its tools again; do not merely clamp it at its already-collapsed size. Do not reset the Wine prefix or app settings to conceal a compositor bug.

4. Decorations. Wine draws the Windows title bars and the palettes request no compositor decorations via _MOTIF_WM_HINTS; Shale currently ignores that request and adds its own border/corner treatment. Implement consistent Xwayland decoration handling, including hint changes after map, explicit rule precedence, actual border extents, input geometry, clipping, shadows and corner policy. Avoid double decoration and clipped controls. Cover decorated and undecorated clients without breaking ordinary tiled windows.

5. Urgency. An orange Ghostty border corresponds to NODE_FLAG_URGENT and urgent_border_color=#E5533D; it is unrelated to tiling state. shale_toplevel_activate_visible() clears urgency, but ordinary shale_focus_toplevel() does not. Make successful user focus acknowledge urgency consistently for click, keyboard and activation paths, while denied/background activation still requests attention without stealing focus. Check focused-window activation requests as well. Do not simply disable urgency or recolor it. The original request that made the observed terminal urgent was not traced.

Add focused behavioral regressions, demonstrate failure against old behavior where practical, and run the relevant existing checks. Use isolated/headless sessions for automated testing; test rendering and input, not only IPC-reported rectangles. Keep existing lock/capture security intact.

Build the final code and validate real Flameshot and Paint.NET when possible. Do not terminate/restart my active compositor or close my working applications without coordinating with me; prepare and test everything independently first, then explain exactly what restart remains necessary. Report physical validation as pending when it has not happened.

Update the existing vault master record and hub notes, and keep the result available on the Shale research TV channel. Finish with a concise report of changes, tests, live-versus-built state and any remaining limitation. Continue through all five items rather than stopping after diagnosis or the first passing fix.
```
