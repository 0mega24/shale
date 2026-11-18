# Progress log

Session log only, newest last. Status and plans live in bd and `docs/roadmap.md`.

- 2026-11-08: omega setup (AGENTS.md, docs/briefs, model-routing, beads). Audits 0001-0003 of MASTER.md, PRDs and performance docs against the code.
- 2026-11-12: cleanup of stale files and folders; wiki links fixed; CODEOWNERS and project-structure page; comment placement fix; wlroots 0.20.2 and wayland-protocols 1.50 pins; SceneFX pin kept (API break upstream). Audits 0005-0007.
- 2026-11-12: bd init (prefix shale); imported 9 epics and 87 tasks from docs/briefs/0004-beads-applied.sh (C02 edges removed, ledger-features epic, D01, B01, B02, M11-M14 added). Key-to-id map: docs/briefs/0004-ids.txt.
- 2026-11-12: user WIP committed as 6 dated commits; repo split (wiki -> ~/projects/shale-wiki, desktop -> ~/projects/shale-desktop, both local); clang-format pass; ./dev, real flake, pre-push hook (core.hooksPath .githooks), CI runs ./dev check. Next: shale-tah.3 release plan, shale-tah.4 test harness.
- 2026-11-12: release plan (docs/roadmap.md, features, triage, release-checklist, CHANGELOG; bd re-sliced, named tests); popup NULL-parent fix; contract exit check; test harness layers and inventory; ASan leak fixes; CI gates on non-draft PRs (not yet run on GitHub). Minecraft cursor audit left open (user deferred). Next: first GitHub CI run and required checks (bf9.2), then M2 (bd ready).
- 2026-11-12: clang-tidy lint gate (mux.15): ./dev fmt and ./dev lint, InsertBraces and wayland ForEachMacros, zero-warning baseline in src/, shalec/ and test/ (briefs 0020, 0021). Annex K check off; NOLINT only for analyzer false positives and fixed callback signatures.
- 2026-11-13: comment-block style gate (scripts/check-comment-blocks.py, stage in ./dev check, test comment_blocks_check); baseline fixed in shale.h, surface.c, ipc/dispatch.c.
- 2026-11-15: overview no longer eats button releases (shale-bf9.18): stale suppress flag left BTN_LEFT held in wlr_seat, so left clicks dropped until focus changed. Test overview_button.
- 2026-11-17: Xwayland seat set again on each lazy start (shale-bf9.19): wlroots drops the seat when an idle server exits, so X11 copies (Spotify Copy Link) did not reach Wayland after a restart; frame-extents atom reset too. Regression test still to write; fix not yet tested in a live session.
