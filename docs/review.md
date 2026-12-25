# Code review

This page describes how a pull request is reviewed and merged, for reviewers and contributors. Each pull request that changes code,
tests or the build gets one review before it merges. Docs-only pull requests get a review only when the maintainer asks for one.

## Who reviews

The reviewer has fresh context: a person or an agent that did not write the change. The reviewer receives:

- the pull request diff (`gh pr diff <n>`) and read access to the checkout,
- the task or issue: its description and acceptance criteria,
- this file.

The reviewer does not receive the author's reasoning or plan. The reviewer's job is to find what the author missed, not to confirm
the author's account. The reviewer reads the code around the diff (callers, the data that the change touches), not only the changed
lines, and changes no files.

## What to check, in order

1. **Correct.** Does the change do what the task says, for every input?
   - Lifetimes: a pointer to a monitor, subspace, node, toplevel or output that another path frees (unplug, `--enabled false`,
     subspace removal, client death). Listeners that are not removed before their object goes away.
   - States: session locked, Overview open, a grab or drag in progress, no output, a stale socket, a nested shale.
   - Edges: empty list, last item, zero, negative coordinates, maximum lengths, truncation.
   - Every caller of a changed function still gets what it expects.
2. **Safe.**
   - Client and IPC input is checked where it enters (`src/ipc/parse.c`, protocol handlers): numbers, lengths, NUL bytes, unknown
     values. Inside, trust the types.
   - The session lock fails closed: no window content, input or capture reaches a client while the session is locked, also when the
     lock client dies.
   - Shale touches only its own files and sockets. Child processes start with a clean signal state.
3. **Tested.** The test fails before the change and passes after it (the pull request shows both results). It checks a behavior
   that a user or a promise depends on, at the public boundary where possible. It uses the existing table, matrix or harness and is
   registered in `test/meson.build`. A test that only proves that wlroots works has no reason to exist.
4. **Small and in scope.** Only the task. No drive-by renames, reformatting or refactoring. No new option, layer, interface or
   generic code that nothing needs now. Two similar blocks stay as copies until a third one appears. Deleting code beats adding it.
5. **Consistent.** It follows the patterns of the code around it and [the style guide](STYLE_GUIDE.md): comments say why, and a
   definition block comments all of its members or none.
6. **Fast enough.** No new work per frame, per event or per pointer motion that could move out of the loop, and no allocation in a
   hot path without a reason.

These project rules block a merge on their own:

- No fork of wlroots, no patch that the decision record does not name, and no full-damage or visibility workarounds. Shaders and
  private fields of the wlroots scene stay in `src/render/fx/`.
- Frozen contracts: a change to an IPC verb or a JSON shape updates `docs/ipc.md` and its tests; a change to a setting updates
  `docs/settings.md`.
- No new dependency, and no change to the build system or CI, without the maintainer's approval.

## Findings

Each finding has a file and line, a concrete failure (this input or state gives this wrong result) and a severity. Without a failure
case there is no finding. Matters of taste are not findings.

| Severity | Meaning | Before merge |
| --- | --- | --- |
| critical | Crash, use after free, data loss, lock bypass, security hole | Fix, each in its own commit with its own check |
| high | Wrong behavior that a user hits, or a missing test for risky code | Fix, each in its own commit with its own check |
| medium | Edge case, unclear code that will cause a bug, weak test | Fix together in one `fix(...)` commit |
| low | Naming, comment, small cleanup | Optional; list skipped ones in the pull request |

One review pass per pull request. A second pass happens only when a critical fix changed the design. A small problem outside the
task is fixed in the same pull request, in its own commit. A larger one gets an issue.

## Merge

The maintainer merges when all of these hold:

- CI on the pull request is green.
- The review has no open critical or high finding.
- The acceptance criteria hold, and work outside the task is in its own commits.

After the merge, delete the topic branch or worktree, and close the task with the pull request number.
