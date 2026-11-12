# shale — agent rules

Shale is a BSP tiling Wayland compositor on wlroots 0.20 and SceneFX 0.5 (C, Meson).
`shale` owns the window tree, input, scene policy and IPC. `shalec` is the IPC client.
Lua (LuaJIT) supplies bindings, rules, monitor profiles, workspace groups, autostart and idle policy.

## Status and scope
- Status, scope and plans live in bd (beads) and `docs/roadmap.md`. Do not write them anywhere else.
  docs/progress.md is a session log only.
- The private project history (old master record, research, evidence, archive) is in the separate
  shale-wiki repo (local only). Do not copy it into this repo.
- The full desktop setup (Quickshell shell, user config) is in the separate shale-desktop repo.
- Reference docs live in `docs/` (index: `docs/README.md`).
- Tasks: bd. Each task names its id. The bd dependency graph gives the fix order.

## Build and test
Use the system wlroots/SceneFX (pkg-config) or the Meson wrap fallbacks. `nix develop` gives a dev shell.
```sh
meson setup build                    # once per checkout or worktree
meson compile -C build
meson test -C build --suite shale:unit --print-errorlogs
meson test -C build --suite shale:contract --print-errorlogs   # headless; needs a SceneFX GLES env
bash scripts/check-ipc-verb-coverage.sh docs/ipc.md src/ipc/parse.c
bash scripts/check-user-surface-coverage.sh
python3 scripts/check-docs.py
clang-format --dry-run --Werror src/*.c src/*.h src/ipc/*.c src/ipc/*.h shalec/*.c test/*.c
```
- Contracts and long runs: `hc run --bg --rm --name test-<id> -- meson test -C build --suite shale:contract`, then `hc wait test-<id>`.
- If the renderer reports `no DRM FD available`, set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- `scripts/clean_launch.sh` launches the release build on a real session. Workers do not launch it.
- Keep build dirs inside the checkout (`build/`, `build-release/`; both git-ignored).
- The system `scenefx0.5` package lacks the API floor, so `meson setup` fetches the pinned SceneFX
  wrap. A new worktree needs network for this; sandboxed Codex workers cannot build there.

## Folder map
- `src/` compositor (`src/ipc/` parser, events, JSON). `shalec/` client. `protocol/` Wayland XML.
- `test/` unit (`test_*.c`), contract (`contract_*.sh`, `*_contract.py`) and smoke tests; registered in `test/meson.build`.
- `scripts/` CI gates, reference generation, dev launch. `contrib/` session, portal and reference-config files.
- `docs/` reference docs, plus orchestration files (progress, known-issues, model-routing, briefs).
- `subprojects/` wraps only (fetched sources are git-ignored).

## Rules for this repo
- Use unmodified upstream wlroots and SceneFX. No patches, forks, custom shaders or custom protocols.
  No full-damage or visibility workarounds: keep SceneFX-owned damage and rendering.
- Dependency wraps (`subprojects/*.wrap`) pin a tag or commit, never `HEAD`, and never carry
  `diff_files` or `packagefiles` patches. Bump a pin on purpose: build and run `shale:unit` first.
- Out of scope: widgets/status bars, plugin runtime, third-party extensions. Lua config is in scope.
- Frozen contracts: IPC verbs and JSON shapes in `docs/ipc.md` (CI checks verb coverage);
  config keys in `docs/configuration-and-features.md`. Change the doc and tests in the same change.
- A new feature needs scope, prerequisite ids and acceptance criteria in bd and `docs/roadmap.md` first.
- Scope or gate changes need a dated rationale in `docs/roadmap.md` (this is the decision record).
  Design rationale goes in `docs/design-notes.md`.
- Every fix adds a focused regression test, registered in `test/meson.build`.
- Style: `docs/STYLE_GUIDE.md` and `.clang-format`. Commits: CONTRIBUTING.md, subject line only, no AI trailers.

## Orchestration (project part)
- Worktrees: `git worktree add ../shale-<id> -b <id>`; run `meson setup build` inside it.
- Before merge the orchestrator reruns: compile, `shale:unit`, the three CI gate scripts, clang-format,
  and `shale:contract` when the change touches compositor behavior. Plus the brief's own "Done when:".
- Codex workers cannot build in a new worktree or run headless contracts. For comment-only
  changes, prove "no code change" with `gcc -fpreprocessed -dD -E -P` on HEAD and the new file.
  Give build- or contract-bound work to a Claude worker, or rerun the checks as orchestrator.
- The user's uncommitted edits may overlap a worker branch. Back up `git diff`, stash only the
  overlapping files, fast-forward, pop, and compare the changed lines before you push.
- Briefs: docs/briefs/NNNN-slug.md, reports NNNN.report.md (template in docs/briefs/README.md).

## Session start and end
- Start: read AGENTS.md, `docs/roadmap.md` (status and fix order), docs/progress.md, docs/known-issues.md, `bd ready`.
- End: one dated line in docs/progress.md; tool gotchas in docs/known-issues.md; status, debt and
  decisions in bd and `docs/roadmap.md`; run the reflect skill.
