# shale — rules for contributors and coding agents

Shale is a BSP tiling Wayland compositor on wlroots 0.20 and SceneFX 0.5 (C, Meson).
`shale` owns the window tree, input, scene policy and IPC. `shalec` is the IPC client.
Lua (LuaJIT) supplies bindings, rules, monitor profiles, workspace groups, autostart and idle policy.

## Status and scope
- Status, scope and plans live in `docs/roadmap.md` and GitHub Issues. A maintainer may also track
  tasks in a private tracker; ids such as `shale-xxx` in the docs are its ids.
- The desktop shell (Quickshell) and user config are not in this repo.
- Reference docs live in `docs/` (index: `docs/README.md`).

## Build and test
Use the system wlroots/SceneFX (pkg-config) or the Meson wrap fallbacks. `nix develop` gives a dev shell.
```sh
make help                # every target; make enters nix develop when needed
make hooks               # once per checkout (pre-push hook runs make check)
make build
make test                # unit + headless contracts (about 25 s)
make check               # merge gate: quick, lint, unit
make check-full          # + contracts, static analyzer and ASan/UBSan
```
- Run one suite: `meson test -C build --suite shale:unit` or `--suite shale:contract` (the slower one).
- If the renderer reports `no DRM FD available`, set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- `make run-release` launches a real session (host toolchain). Agents do not launch it.
- Keep build dirs inside the checkout (`build/`, `build-release/`; both git-ignored).
- The system `scenefx0.5` package lacks the API floor, so `meson setup` fetches the pinned SceneFX
  wrap. A new checkout needs network for this; a sandbox without network cannot build.

## Folder map
- `src/` compositor (`src/ipc/` parser, events, JSON). `shalec/` client. `protocol/` Wayland XML.
- `test/` unit (`test_*.c`), contract (`contract_*.sh`, `*_contract.py`) and smoke tests; registered in `test/meson.build`.
- `scripts/` CI gates, reference generation, dev launch. `contrib/` session, portal and reference-config files.
- `docs/` reference docs and tool gotchas (`docs/known-issues.md`).
- `subprojects/` wraps only (fetched sources are git-ignored).

## Rules for this repo
- Use unmodified upstream wlroots and SceneFX. No patches, forks, custom shaders or custom protocols.
  No full-damage or visibility workarounds: keep SceneFX-owned damage and rendering.
- Dependency wraps (`subprojects/*.wrap`) pin a tag or commit, never `HEAD`, and never carry
  `diff_files` or `packagefiles` patches. Bump a pin on purpose: build and run `shale:unit` first.
- Out of scope: widgets/status bars, plugin runtime, third-party extensions. Lua config is in scope.
- Frozen contracts: IPC verbs and JSON shapes in `docs/ipc.md` (CI checks verb coverage);
  config keys in `docs/configuration-and-features.md`. Change the doc and tests in the same change.
- A new feature needs scope, prerequisite ids and acceptance criteria in an issue and `docs/roadmap.md` first.
- Scope or gate changes need a dated rationale in `docs/roadmap.md` (this is the decision record).
  Design rationale goes in `docs/design-notes.md`.
- Every fix adds a focused regression test, registered in `test/meson.build`.
- Style: `docs/STYLE_GUIDE.md` and `.clang-format`. Commits: CONTRIBUTING.md.

## Pull requests
- One topic is one branch and one pull request. Do not commit to `main`. The pull request body names
  the task or issue, the net line count, and the red and green test results.
  Review and merge rules: `docs/review.md`.
- Lean rules: report the net line count of each change. A new test uses the existing table, matrix or
  harness and does not copy a setup block. Product code keeps the rule of three.
- For comment-only changes, prove "no code change" with `gcc -fpreprocessed -dD -E -P` on HEAD and
  the new file.
- Before you start: read `docs/roadmap.md` (status and fix order) and `docs/known-issues.md`.
