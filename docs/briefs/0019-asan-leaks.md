# 0019 fix-tah.5: LeakSanitizer leaks in 8 unit tests
bd: shale-tah.5
Goal: `./dev sanitize` passes with leak detection on.
Work in: ../shale-0019 (branch fix-0019). Run ./dev setup first. Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Files to read: dev (cmd_sanitize), the LSan output of `nix develop -c ./dev sanitize` for tablet, animation, selector, lua_config, idle, tree, session_lock, bindings; then only the test files and src functions named in the leak stacks.
Do:
1. For each leak, find the owner. If the test allocates and never frees (scene, output, config, tree), add the missing teardown in the test. If a src/ destroy or reset path does not free what its create path allocates, fix that path in src/ and say so in the report (it is a real leak).
2. One commit per test file or per src fix.
Constraints: no LSan suppression file, no ASAN_OPTIONS change, no detect_leaks=0. src/ changes only in destroy/reset/free paths that the leak stack names. No dependency or build change. Do not start other agents.
Done when:
  nix develop -c ./dev sanitize   # 24/24 OK
  nix develop -c ./dev check      # passes
Report: docs/briefs/0019.report.md: each leak (test, stack top, owner, fix), each command and its result lines.
