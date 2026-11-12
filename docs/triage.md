# Bug triage

This page tells how a bug report becomes a bd task, and which bugs block a release.
Release order is in [the roadmap](roadmap.md).

## Severity

Severity is the effect on the user. Set it from the report, before you look at the cost of a fix.

| Severity | Meaning | Example from shale |
| --- | --- | --- |
| S1 critical | Security boundary broken, data loss, or the session crashes or freezes. | The lock screen shows the desktop after the locker crashes. |
| S2 major | A core feature does not work and there is no workaround. | A reload with a bad chord leaves half of the new bindings applied. |
| S3 minor | A feature is wrong, but a workaround exists. | The cursor stays hidden in Minecraft menus (shale-bf9.16). |
| S4 cosmetic | Visual or text error with no effect on function. | A one-pixel border wiggle during resize. |

## Priority

Priority is the order of work. It is the bd priority field (`-p 0` to `-p 4`).

| Priority | Meaning | Example from shale |
| --- | --- | --- |
| P0 | Do now. Blocks the next milestone. | A stalled IPC reader stops frames (shale-bf9.3). |
| P1 | Do in the current milestone. | Touch cancellation has no test (shale-bf9.13). |
| P2 | Do when the related area is open. | Scratchpads are missing from `query --windows` (shale-9nc.6). |
| P3 | Later. After 0.1, or when a user needs it. | Native zoom (shale-lcz.2). |
| P4 | Maybe. Needs a decision before work starts. | Opt-in live previews of hidden windows (shale-2cc.12). |

Usual mapping: S1 is P0. S2 is P0 or P1. S3 is P1 to P3. S4 is P2 to P4.
A different mapping needs a note in the task.

## What blocks a release

- Every open S1 bug blocks a release, in any area.
- Every open P0 or P1 task with a `milestone:mN` label for the release blocks it.
- An S2 bug blocks a release when it is in a feature that [features](features.md) lists as done.
- P2 to P4 tasks do not block. List known S2 and S3 bugs in the release notes.

## From a report to a bd task

For 0.1, users report bugs to the maintainer directly (in person or by message). There is no public tracker.
The maintainer copies each accepted report into bd.

1. Ask for the required data. Do not create the task until the report has it:
   - `shale --version` output, and the distribution and package or commit.
   - GPU, driver, and the number and type of outputs.
   - Steps to reproduce, the expected result and the actual result.
   - A log from `shale -d -l FILE` that covers the failure.
   - The config (`init.lua`), or a minimal config that shows the bug.
2. Reproduce the bug on a current build. If you cannot, add the label `needs-repro`
   and ask the reporter for more data. Close it after 30 days with no new data.
3. Look for a duplicate: `bd search <words>`. Add the new data to the old task.
4. Create the task:

   ```sh
   bd create "<what is wrong, in user terms>" -t bug -p <0-4> \
     -l bug,severity:s<1-4>,<area>,milestone:<mN|later> \
     --description "<report summary, version, hardware, repro steps>" \
     --acceptance "<observable correct behavior>; regression test <name> in test/meson.build"
   ```

   Areas are the existing bd labels: `ipc`, `config`, `input`, `rendering`, `capture`,
   `model`, `buffers`, `packaging`, `security`. Add `hardware` when only real hardware shows it.
5. The acceptance criteria name the regression test. AGENTS.md requires a focused
   regression test for each fix, registered in `test/meson.build`.
   If only hardware shows the bug, name the manual check in the
   [release checklist](release-checklist.md) and add the closest automated test.
6. Add `blocks` dependencies when the bug stops other work (`bd dep add <other> <bug>`).
