# 0010 build-0010: move the wiki and desktop pieces out of the shale repo
bd: (see epic repo-restructure)
Goal: shale holds only the compositor, its client, tests, build files and user/contributor docs. The private wiki now lives in ~/projects/shale-wiki and the desktop setup in ~/projects/shale-desktop (both already created and committed; do not edit them).
Work in: ../shale-0010 (branch build-0010). Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Do:
1. Move these .wiki/reference pages to docs/ with git mv: ipc.md, configuration-and-features.md, architecture.md, project-structure.md, STYLE_GUIDE.md, testing.md, screen-capture.md, session-integration.md, design-notes.md, wayland-protocols.md, wayland-protocols.json. Turn .wiki/reference/README.md into docs/README.md (an index of docs/). Then git rm the rest of .wiki/ (MASTER, archive, evidence, research, remaining reference pages, manifest).
2. git rm: contrib/quickshell, contrib/user-config, contrib/shale-screenshot, contrib/shale-flameshot, contrib/shalerc.example, docs/performance-*, docs/video. Keep contrib/reference-config.lua, contrib/shale-session.in, contrib/wayland-sessions, contrib/xdg-desktop-portal, contrib/xdg-desktop-portal-wlr (meson installs or tests them). Rewrite contrib/README.md to describe only those and point to shale-desktop for a full desktop.
3. Scripts: git rm scripts/check-wiki.py, sync-wiki-master.py, record-wayland-evidence.py. Add scripts/check-docs.py: checks that every relative link in README.md, CONTRIBUTING.md, AGENTS.md and docs/**/*.md resolves (skip http(s) and anchors-only). Do not touch scripts/clean_launch.sh or flake.nix (brief 0011 owns them).
4. Fix every reference to moved or removed paths: README.md, AGENTS.md, CONTRIBUTING.md, .github/CODEOWNERS, .github/workflows/ci.yml (wiki gate -> check-docs.py; ipc.md path), scripts/*, meson.build, test/meson.build, test/*. A test that needs a removed file: if it is not registered in test/meson.build, git rm it and list it in the report; if it is registered, keep it working (move a needed fixture under test/fixtures/). docs/project-structure.md must match the new tree.
5. Status links: AGENTS.md and README.md now say status and plans live in bd and docs/roadmap.md (to be written in brief 0012); the private history is in the shale-wiki repo (local only, not linked as a URL).
Constraints: no source (src/, shalec/) changes. ASD-STE100 style in docs. Do not delete files outside this list.
Done when (run in the worktree; meson setup needs network for the SceneFX wrap, which you have):
  git grep -n '\.wiki' -- ':!docs/briefs' returns nothing;
  python3 scripts/check-docs.py; bash scripts/check-ipc-verb-coverage.sh docs/ipc.md src/ipc/parse.c; bash scripts/check-user-surface-coverage.sh;
  meson setup build && meson compile -C build && meson test -C build --suite shale:unit --print-errorlogs;
  every path that meson.build and test/meson.build reference exists.
Report: docs/briefs/0010.report.md with each command and its result lines, files removed, tests removed.
