# 0015 fix-bf9.1: contracts must check the compositor's exit status
bd: shale-bf9.1 (TD-10)
Goal: A contract run fails when shale crashes, aborts or exits non-zero at quit. Today cleanup() in test/contract_test.sh kills leftovers and never checks how shale ended.
Work in: ../shale-0015 (branch fix-0015). Run ./dev setup first. Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Files to read: test/contract_test.sh, test/contract/lib.sh, test/contract/wm_restart_hard.sh (re-exec keeps the same pid), test/meson.build (contract suite), docs/testing.md. The other registered contract scripts that start shale: grep -l SHALE_PID test/contract_*.sh test/*_smoke.sh test/layer_popup_parent.sh.
Do:
1. Add one helper to test/contract/lib.sh, for example `shale_stop_and_check <pid> <log>`: send `shalec wm -q` (or use the exit the script already caused), wait up to a bounded time, then fail on: timeout (kill it, report "did not exit"), death by signal (status > 128), or non-zero status. On failure, print the last 50 lines of the shale log to stderr before the temp dir is removed.
2. Use it in contract_test.sh and in each registered contract script that starts shale. Unregistered scripts: leave them (shale-tah.4 owns them).
3. Fixture: a wrapper SHALE_BIN (test/fixtures/abort_on_quit.sh or similar) that runs shale and then kills itself with SIGABRT after shale exits. A registered meta-test runs the harness helper against it and expects a failure. No src/ changes for the fixture.
4. Prove: clean quit passes; quit after wm -R re-exec passes; quit while a session lock client (test/session_lock_client.c) and a screencopy capture are active passes (reuse the existing smoke/contract scripts for these if they already run them).
Constraints: test/ files only, plus docs/testing.md (one short paragraph on the exit check). No src/, CI or build-system change. Do not start other agents.
Done when:
  ./dev check   # passes
  WLR_RENDERER_FORCE_SOFTWARE=1 meson test -C build --suite shale:contract --print-errorlogs   # all pass
  the meta-test with the abort fixture is registered and passes (it expects the failure)
Report: docs/briefs/0015.report.md with each command and its result lines.
