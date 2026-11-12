# 0020 fix-mux.15-src: clean clang-tidy baseline for src/ and shalec/
bd: shale-mux.15

Goal: `./dev lint` reports zero findings for the src/ and shalec/ translation
units (src/*.h included). Fix the code. Use NOLINT only where this brief permits it.

Files to read: AGENTS.md, docs/STYLE_GUIDE.md (Formatting and the NOLINT rule),
.clang-tidy, the `cmd_lint` function in `dev`.

Get the finding list:
  nix develop -c ./dev lint src/*.c src/ipc/*.c shalec/*.c 2>&1 | tee <mktemp dir>/lint.log

Constraints:
- Branch `mux.15-src` (worktree ../shale-mux.15-src). Do not edit .clang-tidy, .clang-format or dev.
- Do not edit test/ files, except call sites of src/ functions whose signatures
  you change. A second worker fixes the test/ findings on another branch.
- No behavior change, except the guards in the triage table. No new dependency.
- NOLINT form: `/* NOLINTNEXTLINE(<check-name>): <reason> */`, one check per comment.
- Focused commits, Conventional Commits, subject line only (see CONTRIBUTING.md).
  Example: `fix(lint): name the comparison in strcmp checks`.
- Run `nix develop -c ./dev fmt` before each commit.

Triage (orchestrator decisions; line numbers are from commit c2365ee):
| Finding | Decision |
|---|---|
| ipc/dispatch.c:1068 NullDereference | At the start of the `if (has_output_action)` block, return `resp_err("no such output")` when `output == NULL`. That is the same reply that shale_output_configure gives today. |
| scene_effects.c:197 NullDereference | After `effects->clip` is set, use `effects->clip` in place of `clip`. |
| layer.c:45 NullDereference | layer_current_box must accept `surface->layer_surface == NULL` (its caller at line 129 treats the field as nullable). |
| seat.c:525 NullDereference | Emit EVENT_DESKTOP_FOCUS only when `monitor != NULL`. |
| keybind.c:503 ArrayBound (negative chords index) | depth and lock_depth are >= 0 on this path. Add `assert(check_depth >= 0)` (src/surface.c already uses assert.h). |
| tree.c:3088 NullDereference | presel_split_receptacle always sets p->receptacle. Add `assert(p->receptacle != NULL)` before line 3088. |
| ArrayBound "memory preceding the field" in constraints.c:93, input_method.c:168 and :212, syncobj.c:84 and :131, text_input.c:53, pacing.c:191, protocols.c:297, xwayland.c:141 and :236 | False positive: teardown code calls a listener directly with `&obj->field`. Move the body into a `static void <name>(struct <type> *)` helper. The listener does wl_container_of and calls the helper; teardown calls the helper. If a finding stays, use NOLINT with the reason "wl_container_of on a known listener field". |
| child.c:43 and :74, scratchpad.c:42 and :44 unix.Malloc | False positive: the analyzer does not see that wl_list_remove takes the freed node out of the list. NOLINT with that reason. |
| ipc/state.c:347, shalec/main.c:172 ArrayBound (tainted index) | False positive: the buffer has size + 1 bytes. NOLINT with that reason. |
| ipc/state.c:338 unsafe-functions (rewind) | Use `fseek(f, 0, SEEK_SET)` and handle its error. |
| strcpy (easymotion.c, overview.c, ipc/dispatch.c) | Use memcpy with the known length, or snprintf. |
| optin.performance.Padding (struct shale_server, shale_output, shale_toplevel in shale.h) | Reorder the fields. Keep related fields next to each other where alignment permits (for example, group the bools at the end of each block). First make sure that no code depends on field order: positional initializers, memcmp of the struct, offsetof. |
| easily-swappable-parameters | Change the signature of each function that shale owns: pass an existing struct (struct wlr_box, a config struct), reorder so adjacent parameters have different types, or add a small struct. Update all callers, including test/. NOLINT only for signatures that shale does not own (wayland/wlroots listener callbacks, Lua C functions, qsort comparators), with the reason "signature fixed by <owner>". |
| narrowing-conversions | Change the type where the wider type is correct. Otherwise add an explicit cast only where the value range is known (clamped, or checked). |
| multi-level-implicit-pointer-conversion | Explicit `(void *)` cast at the free/memset/qsort call. |
| implicit-widening-of-multiplication-result | Widen one operand before the multiplication. |
| suspicious-string-compare | Compare with `== 0` or `!= 0`. |
| branch-clone, switch-missing-default-case | Merge identical branches; add a `default:` that does the same as the current fall-through. |

Done when (run in the worktree; report each command and its result line):
  nix develop -c ./dev lint src/*.c src/ipc/*.c shalec/*.c   -> exit 0, no "error:" lines
  nix develop -c sh -c 'clang-format --dry-run --Werror src/*.c src/*.h src/ipc/*.c src/ipc/*.h shalec/*.c test/*.c'
  nix develop -c ./dev test unit
  nix develop -c ./dev sanitize
  nix develop -c ./dev test contract   (use `hc run --bg --rm --name test-mux.15-src -- nix develop -c ./dev test contract`, then `hc wait test-mux.15-src`)
  For each guard in the triage table that a unit test can reach: a focused regression test,
  registered in test/meson.build. If a test cannot reach it, say why in the report.
Report: docs/briefs/0020.report.md (template in docs/briefs/README.md). List every NOLINT with its file:line.
