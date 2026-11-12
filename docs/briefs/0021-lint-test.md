# 0021 fix-mux.15-test: clean clang-tidy baseline for test/
bd: shale-mux.15

Goal: `./dev lint test/*.c` reports zero findings that are located in test/ files.
Fix the code. Use NOLINT only where this brief permits it.

Files to read: AGENTS.md, docs/STYLE_GUIDE.md (Formatting and the NOLINT rule),
docs/testing.md, .clang-tidy, the `cmd_lint` function in `dev`.

Get the finding list:
  nix develop -c ./dev lint test/*.c 2>&1 | tee <mktemp dir>/lint.log
Ignore findings located in src/ or shalec/ files (a second worker fixes them on another branch).

Constraints:
- Branch `mux.15-test` (worktree ../shale-mux.15-test). Edit test/ only. Do not edit
  .clang-tidy, .clang-format or dev.
- Do not change calls into src/ functions. The other worker changes some src/ signatures.
- A test must still check what it checks today. Do not remove or weaken an assertion.
- NOLINT form: `/* NOLINTNEXTLINE(<check-name>): <reason> */`, one check per comment.
- Focused commits, Conventional Commits, subject line only. Example: `test(lint): stop after a failed null check`.
- Run `nix develop -c ./dev fmt` before each commit.

Triage (orchestrator decisions; line numbers are from commit c2365ee):
| Finding | Decision |
|---|---|
| NullDereference / NonNullParamChecker in test_idle.c:56, test_lua_config.c:179, :189, :212, test_session_lock.c:128, test_tree.c:1245, :1250, :1812 | The test keeps going after a failed NULL check. Make the test fail and return at the check (use the file's existing check/fail pattern). |
| layer_shell_client.c:259 ArrayBound (tainted index) | Also check the index against the array length of `outputs`. Parse with strtol and reject bad input. |
| test_xwayland_lifecycle.c:6 suspicious-include | The test includes the unit under test to reach static functions. NOLINT with that reason. |
| macro-parentheses (desktop_protocol_client.c:1386) | Add the parentheses. |
| easily-swappable-parameters | Own test helpers (assert_geometry, interval_gap, ...): change the signature (struct, or different adjacent types) and update callers. Wayland listener callbacks and other signatures fixed by a protocol or library: NOLINT with the reason "signature fixed by <owner>". |
| narrowing-conversions | Change the type where the wider type is correct. Otherwise an explicit cast where the value range is known. |
| multi-level-implicit-pointer-conversion | Explicit `(void *)` cast. |
| implicit-widening-of-multiplication-result | Widen one operand before the multiplication. |
| suspicious-string-compare | Compare with `== 0` or `!= 0`. |
| Any other check | Fix it in the code. If you think it is a false positive, stop and report it before you add NOLINT. |

Done when (run in the worktree; report each command and its result line):
  nix develop -c ./dev lint test/*.c 2>&1 | grep 'error:' | grep -v -E '/(src|shalec)/'   -> no output
  nix develop -c sh -c 'clang-format --dry-run --Werror src/*.c src/*.h src/ipc/*.c src/ipc/*.h shalec/*.c test/*.c'
  nix develop -c ./dev test unit
  nix develop -c ./dev test contract   (use `hc run --bg --rm --name test-mux.15-test -- nix develop -c ./dev test contract`, then `hc wait test-mux.15-test`)
Report: docs/briefs/0021.report.md (template in docs/briefs/README.md). List every NOLINT with its file:line.
