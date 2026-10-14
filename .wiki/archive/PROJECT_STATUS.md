> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../MASTER.md). Original location: `PROJECT_STATUS.md`. Claims below are preserved history.

# Shale Project Status

Last updated: 2026-07-29

This is the shared audit snapshot for the current dirty worktree. It is not a
release note and does not mean every listed change is ready to commit.

## 2026-07-29: Phase 4 Stages 4b and 4c closed

Phase 4 is now fully `complete` (4a + 4b + 4c). Stage 4b (runtime named
animation profiles via `profile()`, EDID-identity-keyed pending monitor
profiles via `monitor()`/`config_for()`, `shale.monitors()`, `autostart{}`
run-once) and Stage 4c (`idle{}` timeout/action chain consuming the
already-wired `ext-idle-notify-v1` activity signal, internal `"dim"`
overlay, `idle_state` IPC event) are both implemented and covered by new
smoke tests (`shale:lua_config_stage4b_smoke`,
`shale:lua_config_stage4c_smoke`) plus new `shale:animation` unit cases for
the profile store. Full detail, including the two exit-test bullets that
could only be verified structurally/manually (real-hardware port-move
identity persistence; input-returns-to-active with no synthetic input
device in the headless harness) rather than by an automated assertion, is
in `docs/phase-audit.md`'s Phase 4 Stage 4b/4c sections — see those before
assuming this note captures every caveat.

Meson test count is now `24` registered (`+2` over the post-4a `22`:
`lua_config_stage4b_smoke`, `lua_config_stage4c_smoke`), `23` passed, `0`
failed, `1` skipped (the pre-existing Xephyr visual smoke, unrelated).

## Current State

- The worktree is dirty with substantial implementation and planning work.
- Official phase audit: Phase 0 is `implemented, unverified`; **Phases 1, 2,
  and 3 are `complete`** (Phase 1 closed 2026-07-27,
  `docs/execution-plan-2026-07-27.md` Step 3; Phase 2 closed 2026-07-27,
  Step 4; Phase 3 closed 2026-07-27, Step 5 — see `docs/phase-audit.md`
  Phase 1/2/3 for the NVIDIA re-scope, the RSS measurements, the headless
  screencopy visual evidence, the geometry+screencopy smoke that closed
  Phase 2's spiral-BSP/rebalance/flip items, and the monitor-identity
  selector + runtime hotplug contract test that closed Phase 3).
  **Phases 5 and 6 got real audit sections for the first time 2026-07-27**
  (Step 6 — the audit previously stopped at Phase 3, under-reporting
  substantial implemented work): Phase 5 is `implemented, unverified`,
  Phase 6 is `partial` — see `docs/phase-audit.md` Phase 5/Phase 6 and
  "Two orphan bugs" below.
- Latest verification run (2026-07-29, after Phase 4 Stage 4a): `22`
  Meson tests registered, all `shale:` (`shale-hkd`'s 3 tests are gone —
  the whole `shale-hkd/` tree was removed in Stage 4a). `21` passed, `0`
  failed, `1` existing Xephyr visual smoke skipped
  (`shale:effects_visual_xephyr_smoke`, expected — no DRI3 on the host X
  server). Net change from the prior 23-test/20-`shale:` count: `-3`
  `shale-hkd` tests, `+2` new Stage 4a tests (`shale:lua_config`,
  `shale:lua_config_smoke`).
- Headless IPC/client contract evidence exists; real-DRM manual smoke
  evidence for Phase 1 was captured 2026-07-26 (see `docs/phase-audit.md`
  Phase 1); nested Xephyr *visual* smoke specifically remains
  environment-blocked (no DRI3) and is no longer required to close Phase 1,
  since the headless screencopy path now provides the automated visual
  evidence instead.
- Nix is installed for this user and the project has a flake-based dev shell.

## Official Roadmap State

- Phase 0: docs/build planning exists, but audit status remains
  `implemented, unverified`.
- Phase 1: `complete` (2026-07-27). SceneFX/wlroots 0.20 work is implemented
  and covered by headless contract tests, real-DRM manual smoke (2026-07-26),
  a headless `wlr-screencopy-v1` visual-evidence test
  (`shale:effects_visual_screencopy_smoke`), and a three-window RSS
  measurement (`test/phase1_three_windows_rss.sh`, ~86.5 MB, well under the
  200 MB exit bar). NVIDIA hardware validation was re-scoped out of Phase 1
  into a Phase 7 pre-release gate — see `docs/roadmap.md` "NVIDIA
  validation, as a Phase 7 pre-release gate" — since no NVIDIA rig is
  available in this environment and leaving it as a per-phase requirement
  nothing here could satisfy was not honest bookkeeping.
- Phase 2: `complete` (2026-07-27, see `docs/phase-audit.md` Phase 2). Two
  residues are recorded as genuinely interactive-only rather than closed
  silently: flicker-on-flip/rotate, and monocle's GPU on-top z-order (the
  reorder action itself, `node -f`, is geometry-verified). Also surfaced:
  `shale_rotate_tree()` exists at the source level but has no IPC verb or
  keybind — `docs/ipc.md`'s `node` table exposes `-F`/flip and `-C`/
  circulate only. Not a blocker, but a spec decision Phase 4 shouldn't
  paper over with a hardcoded rotate keybind.
- Phase 3: `complete` (2026-07-27, see `docs/phase-audit.md` Phase 3). The
  two named blockers from the 2026-07-26 audit are closed: the
  `<MAKE>:<MODEL>:<SERIAL>` monitor-identity selector form is implemented
  and contract-tested (the pending-profile *store* half is deliberately
  Stage 4b's — `docs/roadmap.md` now states that split in one place
  instead of three), and monitor hotplug (`monitor_connect`/
  `monitor_disconnect`) is contract-tested via a new test-only runtime
  hook (`SIGUSR2`/`SIGHUP` in `src/main.c`, gated to the headless backend,
  not a shipped feature). `pointer_action` stays build-verified only — a
  recorded decision against adding `virtual-pointer-v1` purely for test
  injection, not a gap. Below is a 2026-07-25 audit (see "Phase 3 gap
  audit") that found the IPC parser/dispatcher are essentially
  feature-complete against `docs/ipc.md` §5, but framing correctness, JSON
  schema conformance, and several Phase 3 deliverables are still open — see
  `docs/phase-audit.md` Phase 3.
- Phase 4 is split into three stages; **Stage 4a is `complete`** (2026-07-29,
  `docs/execution-plan-2026-07-27.md` Step 7 — see `docs/phase-audit.md`
  Phase 4):
  - Stage 4a: Lua VM core, `init.lua`, `bind()`/`rule()`/`config()`/
    `config_for()`, provenance, atomic `SIGUSR1` reload,
    `config_reload_error`, and removal of `shale-hkd`/sxhkdrc — **done**.
    LuaJIT is linked via plain `dependency('luajit')` (pkg-config), not a
    Meson wrap — no maintained upstream wrap exists, and the dev/CI
    environment already ships a `luajit.pc`.
  - Stage 4b: runtime profiles, EDID monitor identity/profiles,
    `shale.monitors()`, and `autostart{}`. Not started.
  - Stage 4c: `idle{}` policy, internal dim overlay, lock/suspend command
    spawning, and `idle_state`. Not started.
- `SCOPE.md` now admits the Lua config core as Core scope and no longer lists
  Lua config under Never.
- Phase 5: `implemented, unverified` (backfilled 2026-07-27, see
  `docs/phase-audit.md` Phase 5). Real per-output monitors, hotplug
  disconnect-migration, the full `desktop`/`monitor` command surface,
  scoped config, the full rule-engine option set, scratchpad, Xwayland, and
  presel are all source-real and mostly contract-tested. One real
  previously-unrecorded gap: monitor RECONNECT does not restore a
  disconnected monitor's prior state (verified empirically with the Step 5
  hotplug signal hook) — the roadmap's exit-test wording implies it should,
  but that's actually Stage 4b's pending-profile-store job, not built yet.
  `wlr-output-management` and the presel overlay's on-screen rendering are
  real but never exercised by any test or real client.
- Phase 6: `partial` (backfilled 2026-07-27, see `docs/phase-audit.md`
  Phase 6). Session lock and `xdg-decoration-v1` are real, substantive
  implementations with zero test coverage. `wlr-screencopy-v1` is real and
  exercised (via Phase 1/2's visual-evidence tests); `ext-image-copy-
  capture-v1` now has a foreign-toplevel SHM capture smoke, with an isolated
  per-window scene and reusable source. Sandboxed clients are denied direct
  capture-global access through `security-context-v1`. `shalec screenshot`/`shalec
  clipboard` convenience commands were never built at all — the underlying
  protocols exist, the CLI wrapper layer doesn't. `xdg-desktop-portal-wlr`
  and swaylock/OBS-specific integration can't be verified in this
  environment (no real portal daemon or session-lock/capture clients
  available). One real bug found and fixed this pass: `monitor --scale`
  accepted fractional factors with zero validation, reachable straight
  past `SCOPE.md`'s "fractional per-output scaling" later-stage boundary —
  fixed in `src/ipc/parse.c`, contract-tested.
- Two orphan bugs adopted 2026-07-27 (see `docs/phase-audit.md`
  "Cross-cutting: orphan bugs and discoverability hooks" for the full
  writeup):
  - Border-vs-committed-size reconciliation
    (`apply_outer_box_with_border()`/`shale_border_update_box()` in
    `src/tree.c` always draw from the requested box, never the client's
    actual committed size) — confirmed still real, given a phase (5) and a
    concrete exit criterion, not fixed yet (needs a new headless test
    client mode to exercise safely).
  - The `libwayland-server.so` general-protection-fault noted in this
    file's history: attempted to investigate further, blocked —
    `coredumpctl` isn't installed and `dmesg`/`core_pattern` are
    permission-denied in this sandboxed environment, and the original
    crash predates this session on a different host session. Recorded
    `blocked` with the exact blocker rather than left as unowned prose.
  - `bsp.overflow_policy` (a third "decide or delete" item, not a bug):
    decided, not implemented further — see `SCOPE.md`'s 2026-07-27 entry,
    kept single-valued for 0.1 with a stated unlock condition.

## Completed / Verified In This Worktree

### Nix flake

- Added `flake.nix` and `flake.lock`.
- Dev shell includes Meson/Ninja, compiler tooling, Wayland/wlroots/scenefx
  dependencies, Cairo/Pango, Xwayland, Mesa, and GLVND runtime wiring.
- Headless GLES tests work in the flake shell after exporting:
  `LIBGL_DRIVERS_PATH`, `GBM_BACKENDS_PATH`, and
  `__EGL_VENDOR_LIBRARY_FILENAMES`.
- `nix flake check` was previously recorded as passing.

### Easymotion

- Added compositor-native Easymotion targeting in `src/easymotion.c`.
- New IPC subject: `easymotion`.
- Default command: `shalec easymotion`, which labels visible windows and runs
  `node -f {}` for the selected node.
- Custom action templates are supported, for example:
  `shalec easymotion node {} -c`.
- Modal keyboard capture is wired before normal bindings; `Escape` cancels.
- Labels are rendered through Cairo/Pango into compositor-owned scene buffers.
- Visible target collection covers tiled nodes, floating nodes, and visible
  scratchpad entries.
- Parser, dispatcher, lifecycle, Meson, and docs are wired.

### Easymotion styling

- Added flat config keys:
  `easymotion.keys`, `easymotion.font`, `easymotion.font_size`,
  `easymotion.padding_x`, `easymotion.padding_y`,
  `easymotion.min_width`, `easymotion.min_height`,
  `easymotion.corner_radius`, `easymotion.border_width`,
  `easymotion.background_color`, `easymotion.border_color`,
  `easymotion.text_color`.
- Text color can be changed with:
  `shalec config easymotion.text_color "#FFCC00FF"`.
- Current font support is Pango font-description based. Direct `.ttf`/`.otf`
  file selection is not implemented yet.

### Default Easymotion binding

- Added default startup binding:
  `super+j -- shalec easymotion`.
- `wm -r` now clears runtime-added bindings and restores compiled-in default
  bindings, including `super+j`.
- Rebinding the same combo replaces the previous binding instead of shadowing
  it.

### Test harness cleanup

- Moved `wait_for_mapped_client` into `test/contract/lib.sh`.
- Removed the duplicate local helper from the rule contract fragment.
- This fixed `layer_shell_smoke` once headless GLES worked under Nix.

### Roadmap / scope updates

- `SCOPE.md` now marks Lua config as Core scope by explicit 2026-07-18
  project decision.
- `docs/roadmap.md` Phase 4 now officially describes Lua config core instead
  of `shale-hkd`.
- Stale roadmap references were cleaned up for monitor profiles in `shalerc`,
  Phase 6 owning idle notify, and `shale-hkd(1)` packaging docs.

## In Progress / Not Yet Ready

### Phase 3 gap audit (2026-07-25)

A source-level audit of `src/ipc/*` against `docs/ipc.md` and the Phase 3
deliverables/exit test in `docs/roadmap.md` found:

Done:
- Full IPC parser: every flag for all 9 subjects (`node`, `desktop`,
  `monitor`, `query`, `rule`, `config` incl. `-m`/`-d` scoping, `wm`,
  `scratchpad`, `easymotion`) is present in `src/ipc/parse.c`.
- All dispatch handlers in `src/ipc/dispatch.c` perform real tree/state
  mutation, not stubs, except `wm --load-state`.
- `subscribe` (`src/ipc/subscribe.c`) supports terse and `--json` modes and
  the full event catalogue, and is contract-tested.

Open / broken:
- Fixed 2026-07-25: `src/ipc/server.c` now enforces the `docs/ipc.md` §2
  1 MiB max request size (checked against `payload_len` as soon as the
  4-byte length prefix is read, before buffering the rest) and validates
  the payload as UTF-8 (RFC 3629, including embedded NULs as argv
  separators); either violation closes the connection with no status byte,
  per spec. Covered by new `test/contract/framing.sh` (raw-socket
  python3 harness: oversized length, invalid UTF-8, and a sanity check
  that a normal frame still works afterward), sourced from
  `contract_test.sh`. 20/20 Meson tests pass after the change.
- Fixed 2026-07-25: `query -T` now wraps its response as
  `{"version":2,"type":"tree","root":<node-or-null>}` (`src/ipc/query.c`).
  The node is nested under `root` rather than merged flat into the
  wrapper, because a node's own `"type":"leaf"/"container"` discriminator
  would otherwise collide with the wrapper's `"type":"tree"` key on the
  same object — `docs/ipc.md` §6's excerpt is corrected to match. Contract
  tests (`test/contract/query.sh`, `monitor.sh`, `contract_multimonitor.sh`)
  updated for the new empty-tree shape
  (`{"version":2,"type":"tree","root":null}`).
- Fixed 2026-07-25: `query -M` decision resolved — added a `--json` flag
  to the `query` subject (`src/ipc/parse.c`, `src/ipc.h`). Plain `-M`
  stays terse/bspwm-compatible (one monitor name per line, unchanged);
  `-M --json` returns the `docs/ipc.md` §6 identity-bearing array
  (`version`/`type`/`id`/`name`/`connector`/`identity`/`rectangle`) via
  new `ipc_json_monitors()` in `src/ipc/query.c`, reading
  `make`/`model`/`serial` straight off `wlr_output` (no persistent
  identity subsystem — §11's selector form `<MAKE>:<MODEL>:<SERIAL>` and
  pending-profile behavior are still unimplemented; this only fixes JSON
  output shape). Covered by a new assertion in `test/contract/query.sh`.
  20/20 Meson tests pass after the change.
- Implemented 2026-07-26: `wm --dump-state`/`wm --load-state`
  (`src/ipc/state.c`, new minimal JSON parser in `src/ipc/json_parse.c`).
  Round-trips config (global + per-monitor/per-desktop, keyed by name
  rather than shale's runtime id so it survives a restart), rules,
  keybindings, and each monitor's desktop ring/names. Deliberately does
  **not** restore the tiled tree/window placement — a `shale_node` wraps
  a live client connection, which has no JSON representation to restore
  from, so `--load-state` treats `tree` as informational-only, the same
  way `wm -r` already treats the tree as not resettable. `--load-state`
  validates the whole file before mutating any state (bad dump = no
  effect). See `docs/ipc.md`'s `wm` section for the concrete schema.
  Covered by a dump/mutate/load/verify round trip plus two failure-path
  assertions in `test/contract/wm.sh`. 20/20 Meson tests pass after the
  change.
- Added 2026-07-26: `contrib/shalerc.example` (Phase 3 deliverable: thin
  shell script wrapping `shalec` calls, no parser), the location
  `docs/architecture.md`'s planned tree and `README.md`'s component table
  already named. Covers config defaults, the default nine-desktop ring,
  bspwm/vim-shaped bindings (arrow keys for directional focus/swap, not
  `hjkl`, so it doesn't shadow shale's one compiled-in default —
  `super+j -- shalec easymotion` from `src/keybind.c`, which `wm -r`
  always restores regardless of what a `shalerc` adds), scratchpad,
  monitor focus, and a commented-out monitor-identity-profile example from
  `docs/ipc.md` §11. Not installed or auto-run by anything yet — Stage 4b
  is what adds an `autostart{}`/session-start mechanism; until then a user
  copies it to `~/.config/shale/shalerc` and sources it from their own
  session unit.
- Added 2026-07-26: `scripts/check-ipc-verb-coverage.sh`, the CI
  verb-coverage gate script, wired into `.github/workflows/ci.yml`'s
  `build` job. Parses the six `docs/ipc.md` subjects documented as
  markdown flag tables (`node`, `desktop`, `monitor`, `query`, `rule`,
  `wm` — `config`/`scratchpad`/`easymotion`/`subscribe` are documented as
  usage examples, not flag tables, so there's no row shape to check) and
  fails if any flag lacks a matching literal in the corresponding
  `parse_<subject>()` in `src/ipc/parse.c`. Verified it actually catches a
  real gap (tested by deleting the `--binds` handler from a scratch copy
  of `parse.c`, confirmed the gate fails with a pointed error) before
  trusting it as a real gate rather than a vacuous pass.
- Added 2026-07-26: `test/contract/client_kill.sh` -- a raw-socket python3
  harness (same style as `framing.sh`) that kills the client connection
  after only the length prefix, and again after a truncated payload,
  then proves a fresh connection still gets served. Covers the
  previously-missing "kill a client mid-request" case.
- Added 2026-07-26: `test/contract/unknown.sh` -- sweeps every subject
  (`node`, `desktop`, `monitor`, `query`, `rule`, `wm`, `scratchpad`,
  `subscribe`) with a bogus flag/verb plus one entirely unknown subject
  name, asserting each gets a clean parse error (not a hang/crash), then
  checks the server is still responsive afterward. `config`/`easymotion`
  don't have a fixed flag set (arbitrary key/value and free-text action
  respectively) so aren't part of the sweep.
- Added 2026-07-26: `test/contract/waybar.sh` -- gated on
  `HEADLESS_CLIENT_BIN` like `node.sh`. Exercises `query -M --json` at
  startup, a live `subscribe --json node_add node_remove node_focus
  desktop_focus` stream reacting to a real window mapping, `node -f
  newest.window`, and the window closing, plus the terse `query -D`
  polling form a workspace-occupancy module would use.
- Found while writing `waybar.sh` 2026-07-26, then largely fixed over the
  same session: `subscribe` accepts, and `docs/ipc.md`'s event catalogue
  documents, `node_add`, `node_remove`, `node_stack`, `node_geometry`,
  and `pointer_action` as event types, but nothing in `src/tree.c`/
  `src/ipc/dispatch.c`/`src/seat.c` ever emitted any of them -- only
  `monitor_focus`, `desktop_focus`, `desktop_layout`, `node_focus`,
  `node_activate`, `node_swap`, `node_transfer`, `node_flag`,
  `node_presel`, and `node_state` had real emit sites, and all of those
  (except `node_state`'s BSP-overflow emit) only fired from explicit IPC
  commands in `src/ipc/dispatch.c`, never from the compositor's own
  window-map/unmap lifecycle. (`report` was *not* actually part of this
  gap -- see the correction below; that was this session's own research
  error, caught and fixed the same day.)
  - **Fixed 2026-07-26:** `node_add`/`node_remove` now have real emit
    sites in `src/tree.c` -- `emit_node_add()`/`emit_node_remove()`,
    called from every branch of `shale_tree_insert_toplevel_on_desktop()`
    (presel-receptacle fill, empty-leaf-slot fill, root-leaf fill,
    normal split-insert) and `insert_floating_toplevel_on_desktop()` for
    adds, and from `shale_tree_remove_toplevel()`/
    `shale_tree_remove_floating_toplevel()` for removes. Field mapping
    matches the pre-existing `ipc_json_event()` wire contract in
    `src/ipc/query.c` (`node_id`="container"/ancestor,
    `node_id_b`="node"/the new node -- the reverse of the more natural-
    looking assignment, so the code has a comment calling this out).
    `shale_tree_detach_toplevel()` (used when floating an existing tiled
    window) deliberately does NOT emit `node_remove`: the node object
    survives with the same id, it just leaves the BSP tree, so it isn't
    a removal in the bspwm sense. Covered by `test/contract/waybar.sh`.
  - **Found while fixing:** wiring these into the ordinary (not just the
    rare BSP-overflow) insert/remove path immediately crashed
    `shale:tree` (`SIGSEGV` in `shale_ipc_emit`'s
    `wl_list_for_each_safe(&server->ipc.connections, ...)`) because
    `test/test_tree.c`'s `setup_server()` zero-inits `struct
    shale_server` directly instead of calling `shale_ipc_init()`, so
    `ipc.connections` was never `wl_list_init()`'d the way production
    startup always does. Fixed by adding
    `wl_list_init(&server->ipc.connections)` to `setup_server()` --
    matching the real invariant the unit test's synthetic environment
    was missing, not adding defensive-but-unnecessary NULL/init checks
    to `shale_ipc_emit()` itself for a state that can't happen in the
    real program.
  - **Fixed 2026-07-26 (second pass):** `node_stack` now emits from
    `NACT_LAYER` in `src/ipc/dispatch.c` (`node -l below|normal|above`),
    the one place shale has an explicit, persistent node-stacking-layer
    concept (`enum shale_layer`/`n->layer`) as opposed to the constant
    internal `wlr_scene_node_raise_to_top()`/`shale_scene_restack()`
    z-order bookkeeping that runs on nearly every relayout -- emitting
    for those would have been pure noise with no semantic meaning to an
    external consumer. Contract-tested in `test/contract/node.sh`.
  - **Fixed 2026-07-26 (second pass):** `node_geometry` now emits from
    two places: `emit_node_geometry_if_changed()` in `src/tree.c`, called
    from both `shale_apply_layout()`'s leaf branch and `monocle_leaf()`,
    dirty-tracked against each node's previous `rectangle` so relayout
    passes that don't actually move a given windowed leaf don't also
    emit for it; and `emit_node_geometry()` in `src/ipc/dispatch.c`'s
    `NACT_MOVE`/`NACT_RESIZE` handlers (`node -v`/`node -z`), since
    floating-node move/resize mutates `target->rectangle` directly and
    never goes through `shale_apply_layout()` at all -- the first
    contract-test pass for this caught exactly that gap (the `node -v`
    assertion failed until the dispatch-side emit was added). Contract-
    tested in `test/contract/node.sh`.
  - **Fixed 2026-07-26 (second pass):** `pointer_action` now emits
    `move_begin`/`resize_begin` from `shale_begin_interactive()` (floating
    move/resize), the tiled-move begin site, and
    `shale_begin_tiled_resize()` (tiled resize) in `src/seat.c`, and the
    matching `move_end`/`resize_end` from `shale_reset_cursor_mode()`
    (button release, or a toplevel closing mid-drag) based on which
    cursor mode was active before the reset. **Not contract-tested**:
    headless input injection for pointer button/drag needs a virtual-
    pointer protocol shale doesn't implement, so this is build-verified
    and code-reviewed only, not exercised by an automated test the way
    `node_stack`/`node_geometry` are.
  - **Correction 2026-07-26:** the original write-up of this finding
    (above) claimed `report` was entirely unemitted like the others. That
    was wrong -- it was based on a `grep` across `src/*.c` that
    (unintentionally) excluded `src/ipc/*.c`, and `report` already had a
    real, working implementation in `src/ipc/subscribe.c`
    (`shale_ipc_build_report()`, auto-broadcast by `shale_ipc_emit()`
    after every other event, exactly matching the docs' "emitted after
    every state change"/"always fires last" wording) predating this
    entire session. It just wasn't spec-complete: it only reported the
    **focused** monitor and desktop, not bspwm's real multi-monitor,
    multi-desktop line shape, and never populated node-state letters
    beyond tiled/floating or any `G` flag letters. **Fixed 2026-07-26:**
    `shale_ipc_build_report()` now walks every monitor
    (`M`/`m` + id) and every desktop on each (`o`/`f`/`u` occupied/free/
    urgent, upper-case if not that monitor's current desktop), then
    `:L<T|M>` for the focused desktop's layout and `:T<letter>:G<flags>`
    for the focused node (tiled/pseudo-tiled/floating/fullscreen letters,
    locked/sticky/private/marked flag letters), omitting the `:T`/`:G`
    segments entirely when nothing is focused, matching real bspwm's
    line shape closely enough that `docs/ipc.md`'s claim ("any
    bspwm-driven polybar/waybar module... works... unmodified") is now
    actually exercised, not just asserted. Widened `struct shale_event`'s
    `str_val` from 64 to 256 bytes since a multi-monitor report line no
    longer reliably fits in 64. Contract-tested in
    `test/contract/node.sh` (marked-flag → `:TT:G...M...`) and
    `test/contract/wm.sh` (`wm -g` now expected to start `WM`, not just
    `M` -- the old test's expectation was itself written against the
    incomplete pre-fix format).
  - **Fixed 2026-07-26:** re-read `docs/ipc.md`'s own event-catalogue
    example block and found `monitor_connect 0x02 DEL:U2720Q:ABC123`/
    `monitor_disconnect 0x02 DEL:U2720Q:ABC123` were already spec'd there
    as concrete wire formats -- this isn't a fresh IPC spec addition the
    way it first looked, just the same "documented but unemitted" gap as
    everything else on this list, so it didn't need a separate scope
    decision after all. Added `EVENT_MONITOR_CONNECT`/
    `EVENT_MONITOR_DISCONNECT` to `enum shale_event_type` (`src/shale.h`)
    and `is_event_type_word()` (`src/ipc/parse.c`), terse/JSON builders
    in `src/ipc/subscribe.c`/`src/ipc/query.c` (monitor id + a
    `MAKE:MODEL:SERIAL` identity string, same fallback rule as
    `query -M --json`'s identity object), and emit sites in
    `src/output.c`'s `server_new_output()`/`output_destroy()`.
  - **Found while fixing:** the same class of bug as the `test_tree.c`
    fix above, but in production this time -- `SHALE_HEADLESS_EXTRA_OUTPUTS`
    adds outputs (and now emits `monitor_connect`) in `main()` *before*
    `shale_ipc_init()` runs, so `server.ipc.connections` wasn't
    initialized yet and `shale_ipc_emit()` segfaulted on startup. Fixed
    by moving `wl_list_init(&server.ipc.connections)` into `main()`
    itself, right after the server struct is zeroed, decoupled from the
    rest of `shale_ipc_init()`'s socket setup (which still separately
    re-initializes the now-empty list harmlessly).
  - **Not contract-tested:** there's no existing mechanism to add or
    remove a headless output *after* boot (only at startup, via
    `SHALE_HEADLESS_EXTRA_OUTPUTS`), so a `subscribe`-based test can't
    observe either event without new test scaffolding for dynamic
    output hotplug -- manually verified instead (a two-output headless
    boot no longer segfaults, and `query -M --json` reports both).
  - This file's prior claim that `subscribe` supports "the full event
    catalogue" was only ever verified against the parser's accepted
    vocabulary; every event type in the catalogue now has a real emit
    site.
- `docs/phase-audit.md` has no Phase 2 or Phase 3 section — only Phase 0/1
  are documented, so there is no recorded evidence trail for either phase.

Suggested close-out order: `server.c` framing is done, `query -T`/`-M`
JSON conformance is done, `wm --load-state` is done, `shalerc` +
the CI gate script are done, the three missing contract tests are done,
`node_add`/`node_remove` emission is done → next backfill
`docs/phase-audit.md` Phase 2/3 sections (also done, see below) → then
decide scope/fix for `node_stack`/`node_geometry`/`pointer_action`/
`report`/monitor hotplug.

### Desktop-integration protocol audit (2026-07-26)

Audited which Wayland protocol globals shale advertises against what
quickshell/waybar-style shells, screen recording/OBS, screenshots, clipboard
managers, notification daemons, and idle/lock tooling actually need.

Already present (no change needed): `xdg-shell`, `xdg-decoration`,
`wlr-layer-shell` (needed by quickshell/waybar/mako/dunst/swaync popups),
`wlr-output-management` (kanshi/wlr-randr), `wlr-screencopy` +
`ext-image-copy-capture` (the pair `xdg-desktop-portal-wlr` needs for
OBS/screenshots — audio capture and D-Bus notifications aren't compositor
protocols at all; they go through PipeWire and a notification daemon
respectively, both of which only need layer-shell), `wlr-foreign-toplevel-
management` (taskbars/quickshell), `wlr-gamma-control` (gammastep/wlsunset),
`ext-session-lock` (swaylock-equivalents), `viewporter`, `presentation-time`,
`fractional-scale`, `alpha-modifier`, `single-pixel-buffer`.

Added 2026-07-26 (headers confirmed present in the pinned wlroots-0.20;
`src/main.c`, `src/shale.h`, `src/seat.c`, `src/surface.c`, `src/input.c`):
- `xdg-output-manager-v1` (`wlr_xdg_output_manager_v1_create`, wired off
  `server.output_layout`) — bars/tools like waybar rely on this for
  correct per-output name/scale.
- `wlr-data-control-manager-v1` (`wlr_data_control_manager_v1_create`) —
  clipboard managers/history (cliphist, clipse).
- `ext-idle-notify-v1` (`wlr_idle_notifier_v1_create`), with
  `wlr_idle_notifier_v1_notify_activity()` wired into pointer motion,
  pointer button, and keyboard key handling in `src/seat.c`/`src/input.c` —
  this is also exactly what Stage 4c's `idle{}` policy will consume.
- `xdg-activation-v1` (`wlr_xdg_activation_v1_create`), with a
  `request_activate` handler in `src/surface.c` that resolves the target
  `wlr_surface` back to its `shale_toplevel` (via
  `xdg_toplevel->base->data` → scene tree → `node.data`) and calls
  `shale_focus_toplevel()` — gives launchers/quickshell focus-follows-launch.
- `cursor-shape-v1` (`wlr_cursor_shape_manager_v1_create`), with a
  `request_set_shape` handler in `src/seat.c` mirroring the existing
  `request_set_cursor` handler, resolving the shape to an xcursor name via
  `wlr_cursor_shape_v1_name()`.

20/20 Meson tests still pass after the change. Not done: none of these
protocols required new contract-test coverage beyond compile+existing
suite, since they're passive protocol globals rather than IPC-facing
behavior; if a headless contract test becomes valuable here (e.g. exercising
`xdg-activation`'s focus hand-off) it should be added alongside the Phase 3
IPC contract test work above.

### BSP overflow behavior

- Fixed 2026-07-25: overflow still falls back to floating (the only
  implemented policy), but it is no longer silent. `insert_floating_toplevel_on_desktop()`
  in `src/tree.c` now logs at `WLR_INFO` and emits a `node_state ... floating on`
  IPC event, and the fallback is documented as `bsp.overflow_policy` (config
  default `"float"`, only value implemented) in `src/config.c` and
  `docs/ipc.md`. 20/20 Meson tests still pass after the change.
- Not done: no alternate policy (queue/refuse/send-to-another-desktop) is
  implemented; `bsp.overflow_policy` is a discoverability hook, not a
  functioning switch, until a second policy is written.

### Direct font-file support

- Implemented 2026-07-26: `easymotion.font_file` config key (default empty
  string, `src/config.c`). `resolve_font_file()` in `src/easymotion.c`
  registers the file with fontconfig's default config
  (`FcConfigAppFontAddFile`), extracts the family name fontconfig parsed
  out of the file itself (`FcFreeTypeQuery`/`FC_FAMILY`), and uses that in
  place of `easymotion.font` when building the Pango font description --
  same render path as before, just a different family-name source.
  Cached by path so repeated label renders don't re-register the same
  file. An invalid/unreadable path logs an error and falls back to
  `easymotion.font`/`"Sans Bold"` rather than failing the `easymotion`
  command. Added `fontconfig`/`freetype2` as explicit Meson dependencies
  (`meson.build`, `src/meson.build`) since this is direct Fontconfig API
  use, not just Pango's transitive linkage. Covered by
  `test/contract/config.sh` (default-empty check, set/readback with a
  real font found via `fc-match` when available, and a bogus-path error
  path that still leaves the server responsive) and manually verified
  against a real `.ttf` and a nonexistent path in a headless run. 20/20
  Meson tests pass after the change.

### Lua configuration core

- Planning exists:
  - `prd-lua-config-core.md`
  - `plan-lua-config-core.md`
- The roadmap and scope officially include this as Phase 4.
- Stages 4a, 4b, and 4c are implemented in the current dirty tree; see
  `docs/phase-audit.md` Phase 4 for evidence and caveats.
- Stage 4d (added 2026-08-05) is the missing workspace-policy layer:
  hybrid virtual/split workspace groups and dynamic monitor-collapse
  behavior, planned in `prd-hybrid-workspace-groups.md`.

### Overview / Mission Control

- Design and implementation references:
  - `docs/prd-overview-mission-control.md`
- `src/overview.c` implements a connected-monitor expose view with retained,
  proportionally scaled multi-buffer previews from every desktop ring, grouped
  and laid out on their owning monitor. It includes
  an explicit opening/active/closing state machine, source-to-target card
  animation, frame-coalesced Wayland/Xwayland preview refresh, stable selection
  across window-set rebuilds, optional SceneFX backdrop blur, selection/shadow
  treatment, modal keyboard/pointer handling, and internal IPC action dispatch
  without client resize or tree mutation.
- Exposé supports spatially stable natural placement with deterministic packed
  fallback; switch mode uses its own centered filmstrip and release-to-commit
  interaction. A separate workspace carousel includes empty desktops and
  supports direct keyboard/pointer activation. Preview, shadow, and selection
  radii scale together. Packed rows use one common scale and are recentered.
- `shalec overview [toggle|open|close]` and `overview.*` configuration are live;
  `Super+Tab` is the built-in default binding.
- Jump/desktop text labels and physical-GPU visual/performance validation remain
  follow-up work. Connected per-monitor desktop rings are composed now; parked
  workspace-group roles remain outside the connected-output view.

### Native cursor zoom (magnifier)

- Added 2026-07-26: `prd-native-zoom.md`, a native compositor-side
  replacement for `FShou/hypr-zoom`'s external animate-`hyprctl` binary —
  a `cursor.zoom_factor` config key plus an internally-tweened animated
  toggle verb, reusing `src/animation.c`/`src/animation_profile.c` instead
  of a client polling `config` in a loop.
- Flags its own primary open question rather than picking blind: `wlr_scene`
  (what shale composites through, unlike Hyprland's own render pass) has no
  built-in "zoom the whole output" primitive, only per-node position/
  buffer-dest-size setters (used today for per-window animation, not
  per-output). A small rendering spike is needed before the PRD's
  requirements can be locked in as MUSTs.
- Promoted into `SCOPE.md` as a later-stage item, not Core. Not
  implemented. It should follow overview's multi-surface/per-subtree
  scaling spike because both features need the same scene-scaling answer.

### Other planned UX / ecosystem records added 2026-08-05

- `prd-portal-obs-polish.md`: real PipeWire/`xdg-desktop-portal-wlr`/OBS
  validation and troubleshooting, distinct from compositor screencopy
  protocol coverage.
- `prd-touchpad-gestures.md`: overview/workspace gestures after overview
  v1 and workspace groups define the target semantics.
- `prd-non-bsp-layouts.md`: later layout engines without replacing BSP or
  adding a plugin system.
- `prd-screenshot-clipboard-wrappers.md`: first-party `shalec`
  screenshot/clipboard convenience commands over existing protocols.

### Manual real-DRM smoke testing (2026-07-26)

First real (non-headless, non-nested) manual smoke evidence for Phase 1:
shale running as the actual compositor on real DRM/KMS hardware (Intel
Iris Xe / eDP-1, 2240x1400@60Hz), driven by `test/phase4_daily_startup.sh`
(a real "daily driver" config: borders, gaps, corner radius, blur-adjacent
animation durations, scratchpad, workspace binds, `shale-hkd`). Nested
Xephyr was tried first but is blocked in this environment: the host X
server has no DRI3 extension, so wlroots' x11 backend can't get a DRM fd
through it (`fx_renderer_create()` fails with "no DRM FD available") —
not fixable from shale's side, and `WLR_RENDERER=pixman` is a dead end
too (SceneFX hits its own render-pass assertion, per the Phase 1 section
above).

Evidence gathered on real hardware: `query --effects` confirms
`"renderer":"gles2"`, real SceneFX 0.5.0 corner rendering
(`"corner":{"configured_radius":32,"visual":"sdf"}` — the real SDF path,
not a headless approximation), a real mapped/tiled client with correct
effects metadata, and `wm -g`'s bspwm-style report line working
correctly on a live session. This is real evidence a headless contract
test suite structurally cannot produce.

Two real bugs found this way, that no headless test ever could catch:

- **`wl_output` global instability (found, partially mitigated, root
  cause is upstream wlroots, not shale):** `grim` (and by extension any
  real client needing output info) saw zero `wl_output` globals for the
  entire session, even though the display was rendering correctly the
  whole time. Traced through `wlr_output_layout`'s own logic (which ties
  the `wl_output` global's existence to whether the output's committed
  size is positive) to the actual trigger in the session log:
  ```
  00:00:00.101 [INFO] connector eDP-1: Modesetting with 2240x1400 @ 60.021 Hz
  00:00:04.324 [DEBUG] connector eDP-1: De-allocating CRTC 149
  00:00:04.324 [ERROR] connector eDP-1: Failed to disable CRTC 149
  ```
  `subprojects/wlroots/backend/drm/drm.c`'s `dealloc_crtc()` — commented
  in wlroots' own source as `// On GPU unplug, disabling the CRTC can
  fail with EPERM` — attempts to disable the *active* CRTC ~4s after a
  successful modeset, on this specific hardware/kernel combination. The
  hardware disable fails (the screen keeps showing content, which is why
  this was easy to miss), but the software-side output state appears to
  transition anyway, tearing down the global via `wlr_output_layout`'s
  commit-tied lifecycle logic, and it never gets recreated. This is
  wlroots/kernel-driver behavior triggered on this machine, not
  something in shale's own code, and `SCOPE.md` explicitly rules out
  forking wlroots to patch it. Added a defensive re-assert in
  `src/output.c`'s per-frame callback (`wlr_output_create_global()`,
  cheap/idempotent when already present) that fixes the more common
  transient-teardown case, but did not resolve this specific instance
  (the underlying state transition looks more persistent than a
  one-frame race). Not contract-tested — this only reproduces on real
  DRM hardware with whatever is triggering the spurious disable.
- **Transient/dialog windows were force-tiled instead of floating
  (found and fixed):** a Nemo (file manager) "replace file?" confirmation
  dialog got inserted into the BSP tree like a regular window, styled
  wrong, with its border not matching its actual rendered size — because
  shale had **no** transient/dialog detection at all: every new
  `xdg_toplevel`/Xwayland surface went through the normal tiled-insert
  path regardless of whether it had a parent set. Fixed in
  `src/surface.c`: `toplevel_is_transient()` checks
  `xdg_toplevel->parent`/`xwayland_surface->parent`, and
  `shale_toplevel_map()` now auto-floats a transient window the same way
  an explicit `state=floating` rule already did. Extended
  `test/headless_client.c` with a `SHALE_HEADLESS_CHILD=1` mode (maps a
  second toplevel with `xdg_toplevel_set_parent()` pointed at the first,
  since xdg-shell's parent relationship needs both toplevels' proxies in
  one client connection) and added `test/contract/transient.sh`
  asserting the child auto-floats. The border/geometry-mismatch half of
  the symptom is very likely just a *consequence* of the too-small forced
  tile (a fixed-size dialog refusing an undersized configure and
  committing its own size instead, which the border never reconciled
  against) rather than an independent bug — auto-floating removes the
  undersized-tile scenario for the common case. The underlying
  border-vs-actual-committed-size reconciliation gap in
  `apply_outer_box_with_border()`/`shale_border_update_box()` (both
  always draw from the *requested* box, never re-synced to what the
  client actually committed) is still real and deferred as its own item,
  since fixing it safely needs care to avoid introducing jitter during
  legitimate interactive resizes.
- **Unrelated, flagged for separate investigation:** `dmesg` showed two
  prior `shale` processes (predating this session, ~45h of machine uptime
  ago) hit a general-protection-fault crash inside `libwayland-server.so`
  at the same instruction address. Not investigated further here — noted
  as a real crash worth a dedicated look, not conflated with today's
  findings.

### Animation / SceneFX related dirty work

- There are untracked/modified animation-related files:
  `src/animation.c`, `src/animation_profile.c`,
  `test/animation_close_smoke.sh`, `test/animation_geometry_smoke.sh`,
  `test/animation_profile_smoke.sh`, and `test/test_animation.c`.
- `src/surface.c`, `src/tree.c`, `src/layer.c`, and related tests also have
  large dirty diffs.
- These changes have passed the previously recorded full Meson test suite, but
  should be reviewed separately before commit because they are broader than
  Easymotion.

## Dirty Worktree Summary

Known new files:

- `flake.nix`
- `flake.lock`
- `src/easymotion.c`
- `src/animation.c`
- `src/animation_profile.c`
- `test/animation_close_smoke.sh`
- `test/animation_geometry_smoke.sh`
- `test/animation_profile_smoke.sh`
- `test/test_animation.c`
- `prd-lua-config-core.md`
- `plan-lua-config-core.md`
- `docs/prd-overview-mission-control.md`
- `PROJECT_STATUS.md`
- `contrib/` (`shalerc.example`)
- `scripts/` (`check-ipc-verb-coverage.sh`)
- `src/ipc/json_parse.c`, `src/ipc/json_parse.h` (minimal JSON parser for
  `wm --load-state`)
- `src/ipc/state.c` (`wm --dump-state`/`--load-state`)
- `test/contract/client_kill.sh`, `test/contract/unknown.sh`,
  `test/contract/waybar.sh` (added 2026-07-26, see "Phase 3 gap audit")

Notable modified areas:

- Docs: `SCOPE.md`, `docs/ipc.md`, `docs/roadmap.md`, `docs/phase-audit.md`
- Build: `meson.build`, `src/meson.build`, `test/meson.build`
- Core compositor: `src/main.c`, `src/shale.h`, `src/surface.c`,
  `src/tree.c`, `src/layer.c`, `src/monitor.c`, `src/output.c`,
  `src/scratchpad.c`, `src/xwayland.c`
- IPC/config/input: `src/config.c`, `src/input.c`, `src/ipc.h`,
  `src/ipc/dispatch.c`, `src/ipc/parse.c`, `src/ipc/query.c`,
  `src/ipc/selector.c`, `src/keybind.c`
- Desktop-integration protocols (added 2026-07-26): `src/main.c`,
  `src/shale.h`, `src/seat.c`, `src/surface.c`, `src/input.c` — see
  "Desktop-integration protocol audit" above.
- Tests: `test/contract/*.sh`, `test/contract_test.sh`,
  `test/test_parser.c`, `test/test_selector.c`, `test/test_tree.c`

## Verification Commands Last Recorded

```sh
/home/omega24/.nix-profile/bin/nix flake check
/home/omega24/.nix-profile/bin/nix develop -c meson setup build-nix --wipe
/home/omega24/.nix-profile/bin/nix develop -c meson compile -C build-nix
/home/omega24/.nix-profile/bin/nix develop -c meson test -C build-nix --print-errorlogs
```

Rerun 2026-07-26 against the current dirty worktree (protocol audit +
3 new IPC contract tests included), from a full `--wipe` setup:
`nix flake check` passed; the wipe rebuild fell back to the
`subprojects/wlroots`/`subprojects/scenefx` wraps rather than a system
`wlroots-0.20` package this time (still within the pinned
`>=0.20.0,<0.21.0` range) and compiled clean.

Last recorded full test result:

```text
Ok:                20
Fail:              0
Skipped:           1
```

## Suggested Next Audit Steps

1. ~~Fix or explicitly change the BSP overflow-to-floating policy.~~ Done
   2026-07-25 (log + IPC notify, `bsp.overflow_policy` config hook).
2. ~~Fix `src/ipc/server.c` framing (1 MiB cap + malformed-frame close).~~
   Done 2026-07-25, see "Phase 3 gap audit" above.
3. ~~Fix `query -T`/`-M` JSON schema conformance.~~ Done 2026-07-25 (root
   `version`/`type` wrapper for `-T`, `--json` flag + identity object for
   `-M`).
3b. ~~Implement or explicitly defer `wm --load-state`.~~ Implemented
    2026-07-26 (`src/ipc/state.c` + `src/ipc/json_parse.c`; config/rules/
    bindings/desktop-ring round trip, tree deliberately excluded — see
    "Phase 3 gap audit" above).
3c. ~~Write `shalerc` and the CI verb-coverage gate script.~~ Done
    2026-07-26: `contrib/shalerc.example` and
    `scripts/check-ipc-verb-coverage.sh` (wired into the `build` job in
    `.github/workflows/ci.yml`) — see "Phase 3 gap audit" above.
3d. ~~Add the missing IPC contract tests.~~ Done 2026-07-26:
    `test/contract/client_kill.sh`, `test/contract/unknown.sh`,
    `test/contract/waybar.sh` — see "Phase 3 gap audit" above. Found and
    tracked (not fixed) an event-catalogue emission gap in the process —
    see the same section. Remaining: backfill `docs/phase-audit.md`
    Phase 2/3 sections.
3e. ~~Desktop-integration protocol audit + fixes (quickshell/OBS/
    notifications/clipboard/idle).~~ Done 2026-07-26: added
    `xdg-output-manager-v1`, `wlr-data-control-manager-v1`,
    `ext-idle-notify-v1` (with activity wiring), `xdg-activation-v1` (with
    focus-follows-launch), and `cursor-shape-v1` — see "Desktop-integration
    protocol audit" section above.
4. ~~Rerun the full Meson/Nix verification commands and update this file
   with fresh results.~~ Done 2026-07-26 (see "Verification Commands Last
   Recorded" above).
5. ~~Review and split the dirty tree into coherent commits.~~ Done
   2026-07-26: Phase 3 IPC close-out, desktop-integration protocol audit,
   new contract tests, docs backfill (four commits;
   Nix flake/Easymotion/styling/animation had already been committed in
   an earlier session, per `git log`).
6. ~~Implement `easymotion.font_file`.~~ Done 2026-07-26 — see "Direct
   font-file support" above.
7. Event-catalogue emission gap found 2026-07-26 — see "Phase 3 gap
   audit": `node_add`/`node_remove`/`node_stack`/`node_geometry`/
   `pointer_action` are **done** (real emit sites, contract-tested except
   `pointer_action`, which is build-verified only — no headless
   virtual-pointer input injection exists to drive it). `report` turned
   out to already exist (this file's earlier claim otherwise was a
   research error) and is now **done** as a proper bspwm-shaped,
   multi-monitor/multi-desktop line, contract-tested. `monitor_connect`/
   `monitor_disconnect` are also now **done**, implemented and emitted in
   commit `e5206d8` (build-verified; not yet contract-tested — no runtime
   headless-output add/remove harness exists, see
   `docs/execution-plan-2026-07-27.md` Step 5).
8. `prd-native-zoom.md` added 2026-07-26 — a draft PRD for a native
   compositor-side cursor-zoom/magnifier feature (replacing an external
   animate-`hyprctl`-in-a-loop tool's design with an internally-tweened
   IPC verb). Flags its own open technical spike (how to actually scale a
   whole output around the cursor through `wlr_scene`, which has no
   built-in primitive for that) before any requirement is locked in as a
   MUST. Promoted into `SCOPE.md` as a later-stage item, not implemented.
9. Start Stage 4a only after the current compositor baseline (including the
   Phase 3 IPC gaps above) is audited and stable, not before.
