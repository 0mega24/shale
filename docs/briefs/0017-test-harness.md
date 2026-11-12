# 0017 test-tah.4: one clear way to run each test layer
bd: shale-tah.4
Goal: A new contributor can run each test layer with one ./dev command and one page of docs. No test file stays unregistered without a reason.
Work in: ../shale-0017 (branch test-0017). Run ./dev setup first. Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Files to read: dev, test/meson.build, docs/testing.md, docs/release-checklist.md, docs/briefs/0003.report.md item 15 and the list "Top-level test source/script basenames absent from test/meson.build", test/contract/lib.sh (shale_stop_and_check, new in bf9.1).
Do:
1. Layers and commands. Make `./dev test` take: `unit`, `contract` (headless IPC and protocol contracts; sets WLR_RENDERER_FORCE_SOFTWARE=1 when no DRM render node is usable), `sanitize` (alias of ./dev sanitize), `all` (unit + contract). Keep current behavior of existing subcommands. A missing tool prints the package name and `nix develop`.
2. Inventory every file in test/ (top level) that test/meson.build does not register directly. Give each one class: registered (add it to meson, with shale_stop_and_check if it starts shale), helper (sourced/imported by a registered test; say by which), manual (benchmark, TTY or hardware tool: move to scripts/manual/ or keep and list it), or retired (duplicates a registered test, or uses removed paths/tools: git rm). layer_shell_smoke.sh is probably covered by layer_popup_parent now; check. cli_contract.sh: register it if it passes (shale-y41.6 wants it registered).
3. Fold the useful parts of test/phase4_* launch scripts into ./dev (for example `./dev run --tty` already exists or add only what is missing). Then classify them as in step 2.
4. docs/testing.md: rewrite the top as one page: a table layer | command | needs (renderer, DRM, display) | run time | in CI. Then the manual hardware pass: link docs/release-checklist.md, do not copy it. Keep the existing detailed sections below, cut text that names removed files.
5. Fix the `wayland_legacy-drm` contract: it fails under WLR_RENDERER_FORCE_SOFTWARE=1 (no DRM node). Make it skip with meson exit code 77 and a clear message when no DRM render node is usable.
Constraints: test/, dev, docs/testing.md, scripts/manual/ only. No src/ changes. No CI change (shale-bf9.2 owns ci.yml). No new dependency. Do not start other agents. List every git rm in the report with its reason.
Done when:
  nix develop -c ./dev check   # passes
  nix develop -c ./dev test all   # passes (skips allowed only with a printed reason)
  nix develop -c ./dev sanitize   # passes
  a script in the report prints every top-level test/ file with its class; no file has no class
Report: docs/briefs/0017.report.md with each command and its result lines, and the classification table.
