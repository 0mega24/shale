# Known issues (tools and workflow)

Gotchas for agents: build, test, tooling. Product bugs and debt go in `.wiki/MASTER.md`.

- MASTER.md is a synced snapshot. Edits to `.wiki/MASTER.md` are lost; edit the vault note and run `scripts/sync-wiki-master.py`.
- Headless contracts in a sandbox can fail with `no DRM FD available`. Use `WLR_RENDERER_FORCE_SOFTWARE=1` outside the sandbox.
- `.gitignore` hides `.claude/`, `/prd-*.md`, `/plan-*.md`, `docs/whats-next-plan-*.md` and `/temper.txt`. `git status` does not show them.
- SceneFX `main` after `b96cb6c` (commit `248f696`, gradients) moves `wlr_scene_rect.color` into `fill.solid_color`. Bumping the pin past it needs `src/fx.c` and the idle/session-lock tests ported first.
- `scripts/check-wiki.py` follows links into `subprojects/scenefx` and `subprojects/wlroots`. In a fresh worktree those clones are absent and the check fails on those links only.
