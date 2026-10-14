# Manual QA evidence procedure

The sole current checklist and results live in [MASTER.md](../MASTER.md)'s manual
release matrix. Previous dated QA notes are preserved in
[the historical evidence page](../archive/docs/manual-qa.md).

For each new run, record:

1. Date, source revision, build type and exact tested package/binary.
2. Actual wlroots/SceneFX versions/revisions, GPU/driver, output layout and seat.
3. Configuration and concrete compositor/client commands or interaction steps.
4. Expected behavior and observed result, with raw capture/log/core location.
5. Limits: unsupported environment, skipped combinations and untested behavior.
6. Affected debt/feature IDs and whether their acceptance criteria were met.

Update the relevant row and ID in the master record. Store sanitized small
artifacts under `.wiki/evidence/<date>/`; keep large/local captures outside source
archives with their location recorded. Do not copy raw environment dumps into
shared evidence. Preserve failure logs until reviewed, including the compositor
exit status.

Use the existing opt-in TTY/performance helpers only in an appropriate real
session. See [testing](testing.md) and the [measurement workload](perf-baseline-protocol.md).
