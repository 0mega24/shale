# Shale Project Status

Last updated: 2026-07-25

This is the shared audit snapshot for the current dirty worktree. It is not a
release note and does not mean every listed change is ready to commit.

## Current State

- The worktree is dirty with substantial implementation and planning work.
- Official phase audit still says the v2 rebuild is between phase gates:
  Phase 0 is `implemented, unverified`; Phase 1 is `partial`.
- The latest recorded full verification run in this status file reported:
  `20` Meson tests passed, `0` failed, `1` existing Xephyr visual smoke
  skipped. This has not been rerun during this status update.
- Headless IPC/client contract evidence exists, but nested visual and DRM
  manual smoke evidence is still missing from `docs/phase-audit.md`.
- Nix is installed for this user and the project has a flake-based dev shell.

## Official Roadmap State

- Phase 0: docs/build planning exists, but audit status remains
  `implemented, unverified`.
- Phase 1: SceneFX/wlroots 0.20 work is implemented enough for headless
  contract coverage, but audit status remains `partial` because visual/DRM
  evidence is missing.
- Phase 2/3: Much of the BSP tree, IPC, `shalec`, query, config, rule,
  scratchpad, Xwayland, layer-shell, and monitor work exists in code, but the
  v2 audit has not promoted these phases to complete. A 2026-07-25 audit
  (see "Phase 3 gap audit" below) found the IPC parser/dispatcher are
  essentially feature-complete against `docs/ipc.md` §5, but framing
  correctness, JSON schema conformance, and several Phase 3 deliverables
  are still open — `docs/phase-audit.md` itself has no Phase 2 or Phase 3
  section at all yet.
- Phase 4 is now officially planned as Lua config core and daily-drive policy,
  split into:
  - Stage 4a: Lua VM core, `init.lua`, `bind()`/`rule()`/`config()`/
    `config_for()`, provenance, atomic `SIGUSR1` reload,
    `config_reload_error`, and removal of `shale-hkd`/sxhkdrc.
  - Stage 4b: runtime profiles, EDID monitor identity/profiles,
    `shale.monitors()`, and `autostart{}`.
  - Stage 4c: `idle{}` policy, internal dim overlay, lock/suspend command
    spawning, and `idle_state`.
- `SCOPE.md` now admits the Lua config core as Core scope and no longer lists
  Lua config under Never.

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
- `query -T` JSON output is missing the root `version`/`type` wrapper
  required by `docs/ipc.md` §6 (only per-node fields are present).
- `query -M` returns plain monitor names rather than the
  `identity`-bearing JSON object shown in §6 — needs a decision on whether
  the doc or the implementation is wrong.
- `wm --load-state` is explicitly unimplemented
  (`dispatch.c`: `"wm --load-state is not yet implemented"`).
- `shalerc` (Phase 3 deliverable: thin shell script wrapping `shalec`
  calls) does not exist anywhere in the tree.
- The CI verb-coverage gate script (fails the build if the parser doesn't
  cover every `docs/ipc.md` subject/verb row) does not exist; not wired
  into `.github/workflows/ci.yml`.
- No contract test exists for: killing a `shalec` client mid-request, or a
  full subject/verb "no unknown subject/flag" sweep (malformed-frame
  handling is now covered, see above). No waybar-module smoke exists.
- `docs/phase-audit.md` has no Phase 2 or Phase 3 section — only Phase 0/1
  are documented, so there is no recorded evidence trail for either phase.

Suggested close-out order: `server.c` framing is done → next fix
`query -T`/`-M` JSON conformance → implement or explicitly defer
`wm --load-state` → write `shalerc` + the CI gate script → add the missing
contract tests → backfill `docs/phase-audit.md` Phase 2/3 sections.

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

- User clarified that `font` should support pointing at a specific font file,
  such as `.ttf` or `.otf`.
- Not implemented yet.
- Likely direction: add `easymotion.font_file`, register or resolve the file
  through Fontconfig/Pango, then render through the existing Pango path.

### Lua configuration core

- Draft planning exists:
  - `prd-lua-config-core.md`
  - `plan-lua-config-core.md`
- The roadmap and scope now officially include this as Phase 4.
- Stage 4a should happen after the existing Phase 1-3 baseline is audited and
  stable, not before fixing known compositor behavior bugs.
- Lua runtime integration is not implemented in the current code.

### Overview / Mission Control

- Draft planning exists:
  - `prd-overview-mission-control.md`
- Current direction: compositor-native overview mode using render-time
  transforms, not client resize/tree mutation.
- This is planning only. Overview implementation is not present yet.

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
- `prd-overview-mission-control.md`
- `PROJECT_STATUS.md`

Notable modified areas:

- Docs: `SCOPE.md`, `docs/ipc.md`, `docs/roadmap.md`
- Build: `meson.build`, `src/meson.build`, `test/meson.build`
- Core compositor: `src/main.c`, `src/shale.h`, `src/surface.c`,
  `src/tree.c`, `src/layer.c`, `src/monitor.c`, `src/output.c`,
  `src/scratchpad.c`, `src/xwayland.c`
- IPC/config/input: `src/config.c`, `src/input.c`, `src/ipc.h`,
  `src/ipc/dispatch.c`, `src/ipc/parse.c`, `src/ipc/query.c`,
  `src/ipc/selector.c`, `src/keybind.c`
- Tests: `test/contract/*.sh`, `test/test_parser.c`,
  `test/test_selector.c`, `test/test_tree.c`

## Verification Commands Last Recorded

```sh
/home/omega24/.nix-profile/bin/nix flake check
/home/omega24/.nix-profile/bin/nix develop -c meson compile -C build-nix
/home/omega24/.nix-profile/bin/nix develop -c meson test -C build-nix --print-errorlogs
```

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
3. Fix `query -T`/`-M` JSON schema conformance, implement or defer
   `wm --load-state`, write `shalerc` and the CI verb-coverage gate script,
   add the missing IPC contract tests, and backfill `docs/phase-audit.md`
   Phase 2/3 sections.
4. Rerun the full Meson/Nix verification commands and update this file with
   fresh results.
5. Review and split the dirty tree into coherent commits:
   Nix flake, Easymotion, styling/default bind, animation/SceneFX, docs/plans.
6. Implement `easymotion.font_file` if font-file selection is still desired
   before Lua config work.
7. Start Stage 4a only after the current compositor baseline (including the
   Phase 3 IPC gaps above) is audited and stable, not before.
