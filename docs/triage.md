# Bug triage

This page tells how a bug report becomes a GitHub issue, and which bugs block a release.
Release order is in [the roadmap](roadmap.md).

## Severity

Severity is the effect on the user. Set it from the report, before you look at the cost of a fix.

| Severity | Meaning | Example from shale |
| --- | --- | --- |
| S1 critical | Security boundary broken, data loss, or the session crashes or freezes. | The lock screen shows the desktop after the locker crashes. |
| S2 major | A core feature does not work and there is no workaround. | A reload with a bad chord leaves half of the new bindings applied. |
| S3 minor | A feature is wrong, but a workaround exists. | The cursor stays hidden in Minecraft menus (shale-bf9.16). |
| S4 cosmetic | Visual or text error with no effect on function. | A one-pixel border wiggle during resize. |

Each severity is a GitHub label: `S1`, `S2`, `S3` or `S4`.

## Priority

Priority is the order of work. It is a GitHub label: `P0` to `P4`.

| Priority | Meaning | Example from shale |
| --- | --- | --- |
| P0 | Do now. Blocks the next milestone. | A stalled IPC reader stops frames (shale-bf9.3). |
| P1 | Do in the current milestone. | Touch cancellation has no test (shale-bf9.13). |
| P2 | Do when the related area is open. | Scratchpads are missing from `query --windows` (shale-9nc.6). |
| P3 | Later. After 0.1, or when a user needs it. | Native zoom (shale-lcz.2). |
| P4 | Maybe. Needs a decision before work starts. | Opt-in live previews of hidden windows (shale-2cc.12). |

Usual mapping: S1 is P0. S2 is P0 or P1. S3 is P1 to P3. S4 is P2 to P4.
A different mapping needs a note in the issue.

## What blocks a release

- Every open S1 bug blocks a release, in any area.
- Every open P0 or P1 issue in the release milestone (`M1` to `M6`) blocks it.
- An S2 bug blocks a release when it is in a feature that [features](features.md) lists as done.
- P2 to P4 issues do not block. List known S2 and S3 bugs in the release notes.

## From a report to a GitHub issue

Users file bugs on GitHub Issues with the bug form. The maintainer triages each new issue.

1. Ask for the required data. Do not accept the issue until the report has it:
   - `shale --version` output, and the distribution and package or commit.
   - GPU, driver, and the number and type of outputs.
   - Steps to reproduce, the expected result and the actual result.
   - A log from `shale -d -l FILE` that covers the failure.
   - The config (`init.lua`), or a minimal config that shows the bug.
2. Reproduce the bug on a current build. If you cannot, add the label `needs-repro`
   and ask the reporter for more data. Close it after 30 days with no new data.
3. Look for a duplicate: `gh issue list --state all --search "<words>"`. Add the new data to the old issue.
4. Set the issue fields from the bug form:

   - Labels: `bug`, one severity (`S1` to `S4`), one priority (`P0` to `P4`), the area, and
     `hardware` when only real hardware shows the bug.
   - Milestone: `M1` to `M6` for the release that fixes it, or no milestone for later work.
   - Body: the report summary, version, hardware, repro steps, and the expected behavior with
     the name of the regression test.

   Areas are these labels: `ipc`, `config`, `input`, `rendering`, `capture`,
   `model`, `buffers`, `packaging`, `security`.
5. The expected behavior names the regression test. AGENTS.md requires a focused
   regression test for each fix, registered in `test/meson.build`.
   If only hardware shows the bug, name the manual check in the
   [release checklist](release-checklist.md) and add the closest automated test.
6. When the bug stops other work, write `Blocks #<n>` in the bug body and `Blocked by #<bug>`
   in the other issue.
