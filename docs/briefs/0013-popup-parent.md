# 0013 fix-bf9.15: popup with no parent crashes shale
bd: shale-bf9.15
Goal: A layer-shell client that creates an xdg_popup with a NULL parent (before zwlr_layer_surface_v1.get_popup) must not crash shale.
Work in: ../shale-0013 (branch fix-0013). Run ./dev setup first. Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Files to read: ~/projects/shale-desktop/quickshell/integration/shale-popup-parent.patch (the fix, against an old line number), src/surface.c around line 2798, test/layer_shell_client.c, test/layer_shell_smoke.sh, test/meson.build (how layer_shell_smoke is registered), docs/testing.md.
Do:
1. Write a regression test first and show that it crashes shale without the fix: extend test/layer_shell_client.c with a mode that creates an xdg_popup with a NULL parent, then calls get_popup; add a case to layer_shell_smoke.sh (or a new registered test) that fails when shale exits on a signal.
2. Apply the patch logic to src/surface.c. Keep the comment short (STYLE_GUIDE.md).
3. Register any new test in test/meson.build.
Constraints: touch only src/surface.c, test/layer_shell_client.c, test/layer_shell_smoke.sh, test/meson.build. Do not edit shale-desktop (the orchestrator deletes the patch file). Do not start other agents. No dependency or build-system change.
Done when:
  ./dev check   # passes
  WLR_RENDERER_FORCE_SOFTWARE=1 meson test -C build <the regression test name> --print-errorlogs   # passes with the fix
  the same test fails on the commit before the fix (show the output)
Report: docs/briefs/0013.report.md with each command and its result lines.
