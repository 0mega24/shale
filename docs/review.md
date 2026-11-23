# Code review

Each pull request that changes code, tests or the build gets one review before it merges.
Docs-only pull requests get a review only when the user asks for one.

## Who reviews

A reviewer with fresh context: an agent that did not write the change (default: Sonnet,
medium effort; `docs/model-routing.md` can change this). The reviewer gets:

- the pull request diff (`gh pr diff <n>`) and read access to the checkout,
- the bd task (`bd show <id>`): description and acceptance,
- this file.

The reviewer does not get the author's reasoning or plan. Its job is to find what the author
missed, not to confirm the author's story. It reads the code around the diff (callers, the
data the change touches), not only the changed lines. It changes no files.

## What to check, in order

1. **Correct.** Does the change do what the bd task says, for every input?
   - Lifetimes: a pointer to a monitor, desktop, node, toplevel or output that another path
     frees (unplug, `--enabled false`, desktop removal, client death, `wm -R`). Listeners that
     are not removed before the object goes away.
   - States: session locked, Overview open, a grab or drag in progress, no output, a stale
     socket, a nested shale.
   - Edges: empty list, last item, zero, negative coordinates, maximum lengths, truncation.
   - Every caller of a changed function still gets what it expects.
2. **Safe.**
   - Client and IPC input is checked where it enters (`src/ipc/parse.c`, protocol handlers):
     numbers, lengths, NUL bytes, unknown values. Inside, trust the types.
   - The session lock fails closed: no window content, input or capture reaches a client
     while locked, also when the lock client dies.
   - Shale touches only its own files and sockets. Children start with a clean signal state.
3. **Tested.** The test fails before the change and passes after it (the pull request shows
   both results). It checks a behavior that a user or a promise depends on, at the public
   boundary where it can. It uses the existing table, matrix or harness and is registered in
   `test/meson.build`. A test that only proves wlroots works has no reason to exist.
4. **Small and in scope.** Only the bd task. No drive-by renames, reformats or refactors. No
   new option, layer, interface or generic that nothing needs now. Two similar blocks stay
   copies until the third. Deleting code beats adding it.
5. **Consistent.** It copies the patterns near it and follows [the style guide](STYLE_GUIDE.md):
   comments say why; a definition block comments all its members or none.
6. **Fast enough.** No new work per frame, per event or per pointer motion that can move out
   of the loop; no allocation in a hot path without a reason.

Project rules that block a merge on their own:

- No patches, forks or custom shaders for wlroots or SceneFX, and no full-damage or
  visibility workarounds.
- Frozen contracts: a change to an IPC verb or JSON shape updates `docs/ipc.md` and its tests;
  a change to a config key updates `docs/configuration-and-features.md`.
- No new dependency, build-system or CI change without the user's word.

## Findings

Each finding has a file and line, a concrete failure (this input or state gives this wrong
result) and a severity. No failure case, no finding. No style taste.

| Severity | Meaning | Before merge |
| --- | --- | --- |
| critical | Crash, use-after-free, data loss, lock bypass, security hole | Fix, each in its own commit with its own check |
| high | Wrong behavior a user hits, or a missing test for risky code | Fix, each in its own commit with its own check |
| medium | Edge case, unclear code that will cause a bug, weak test | Fix together in one `fix(...)` commit |
| low | Naming, comment, small cleanup | Optional; list in the pull request if skipped |

One review pass per pull request. A second pass only when a critical fix changed the design.
Problems outside the task go into bd as new tasks, not into the pull request.

## Merge

The orchestrator merges when all of these hold:

- CI on the pull request is green.
- The review has no open critical or high finding.
- `git status` in the space shows no file outside the task, and the bd acceptance holds.

After the merge: delete the remote branch and the tdm space on each machine, and close the bd
task with the pull request number.
