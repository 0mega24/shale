# Roadmap

bd owns each task. This page owns the order, the milestones to 0.1 and the decision record.
Feature status is in [features](features.md). Bug triage is in [triage](triage.md).
The release steps are in the [release checklist](release-checklist.md).

## Status (2026-11-12)

1. Version 0.1.0 is set in `meson.build` and `flake.nix`. There is no tag and no release yet.
2. The core is implemented: BSP tree, monitors, Lua config, IPC, Overview, effects and all 58 Wayland catalogue entries.
3. Correctness debt is open in IPC bounds, JSON, config validation and reload atomicity (shale-bf9, shale-43k).
4. `make check` is the merge gate (pre-push hook). CI runs it in three jobs; the contract job cannot run on hosted runners yet and does not block a pull request (shale-bf9.17, shale-bf9.2).
5. No hardware pass, package validation or fresh-install test has been done for a release candidate.

## Target: 0.1 (semi-public)

Other people can install shale, run it as their session and file useful bugs.
0.1 is not a stable release. The IPC and config contracts can still change, with a changelog entry.

In bd, shale-y41.10 is the final gate. The milestones below contain its full
dependency closure, plus open P0 and P1 tasks that a semi-public release needs.
The order follows the bd `blocks` graph: no task depends on a task in a later milestone.
In each milestone, start with the tasks that `bd ready` shows.

### M1: Trustworthy gates

Goal: a red test blocks a merge, and a test fails when the compositor exits badly.

- Tasks: shale-bf9.1, shale-bf9.2, shale-tah.4, shale-bf9.14, shale-bf9.15
- Exit test: `make check-full` passes on `main`. A pull request with a failing contract
  is blocked. An abort-on-quit fixture fails the harness. `make sanitize` passes.

### M2: IPC, JSON and config input boundaries

Goal: no client can block, crash or corrupt the compositor through IPC, JSON or config values.

- Tasks: shale-bf9.3, shale-bf9.4, shale-bf9.5, shale-bf9.6, shale-bf9.7, shale-bf9.9, shale-mux.8
- Exit test: the unit tests in each task's acceptance criteria pass under `make sanitize`.
  A stalled reader cannot stop frames. Oversized and malformed frames are rejected before mutation.

### M3: Config, reload and model correctness

Goal: a bad config or state file changes nothing. Monitor loss keeps every window reachable.

- Tasks: shale-43k.4, shale-43k.1, shale-43k.2, shale-bf9.8, shale-y9w.1,
  shale-y9w.6, shale-y9w.2, shale-y41.1
- Exit test: invalid Lua, IPC config and state files leave every old store unchanged (unit and
  contract tests). Removing the last output under each role policy keeps all clients.
  The fail-closed lock passes on real outputs (shale-y41.1).

### M4: Geometry, Overview core and fresh builds

Goal: stable frames during resize, an Overview that does what it shows, and reproducible builds.

- Tasks: shale-2cc.1, shale-2cc.2, shale-2cc.3, shale-43k.6, shale-bf9.10, shale-bf9.11,
  shale-bf9.12, shale-bf9.13, shale-43k.3, shale-y9w.3, shale-y9w.5, shale-43k.5,
  shale-mux.1, shale-9nc.10
- Exit test: a delayed-commit client shows correct intermediate and settled frames.
  Fresh system and wrap-fallback builds pass with recorded revisions. Every test helper is
  registered or retired. An empty user config can launch a terminal and manage windows.

### M5: Hardware validation

Goal: the desktop works on real hardware with real clients.

- Tasks: shale-y41.3, shale-y41.9, shale-y41.2, shale-y41.8, shale-y41.4, shale-y41.5, shale-bf9.16
- Exit test: each task's hardware matrix row has a dated record (hardware, driver, build,
  workload, result, limits). Freeze reports have a reproduction or a disposition.
  Performance limits are adopted as numbers.
- NVIDIA: the proprietary NVIDIA pass is a separate task with the label `milestone:later`.
  The 0.1 release notes name NVIDIA as not validated.

### M6: Package and release candidate

Goal: an exact package that a new user can install and run.

- Tasks: shale-y41.6, shale-y41.7, shale-y41.11, shale-7v6.5, shale-y41.10
- Exit test: the [release checklist](release-checklist.md) passes on the exact candidate,
  on a fresh Arch install with greetd and an empty config. Then tag `v0.1.0`.

## After 0.1

These tasks are not in the 0.1 dependency closure. They have the label `milestone:later`.

- Performance (shale-9nc): damage, blur kernel reuse, reconciliation, scratchpad identity and animation.
- Maintainability (shale-mux): module boundaries, IPC subject parser, focus ownership, style.
- Overview extensions (shale-2cc.4 to shale-2cc.12).
- Group reporting (shale-y9w.4).
- Ledger features (shale-7v6.1 to shale-7v6.4, shale-7v6.6) and native zoom (shale-lcz).

Correctness fixes can pull a later task forward when they need the shared piece it makes.

## Gates for new features

A new feature needs scope, prerequisite ids and acceptance criteria in bd and on this page first.
Broad feature work stays closed until M3 is complete and M4 has a tested geometry boundary.
A change with a narrower gate can start when its prerequisite ids are closed.

## Decision record

Each scope or gate change has a dated entry here. Design rationale is in [design notes](design-notes.md).

### 2026-11-18: make replaces ./dev

The `Makefile` is the one entry point (`make help`), in the same shape as the other
projects. `./dev` is deleted; its session launch and clang-tidy logic moved to
`scripts/run-session.sh` and `scripts/clang-tidy.sh`. `make check` (the pre-push
hook) runs `quick`, then `lint` and the unit suite in parallel. Contracts run in
`make check-full` until the X11 render contracts pass inside the full suite
(shale-bf9.20); with Pillow in the dev shell they run locally for the first time.
The Clang static analyzer takes about 120 of the 130 lint seconds, so it moved
to `make analyze`, which runs in CI and in `make check-full`. CI runs
`make quick lint analyze test-unit`, `make test-contract` and `make sanitize` on
the host toolchain (`DEV=`). New gates: typos, actionlint, zizmor, nixfmt,
statix and deadnix. Reason: one command set for every repo, and a fast merge gate.

### 2026-11-13: comment-block gate

`./dev check` (so CI and the pre-push hook) runs
`scripts/check-comment-blocks.py` on the formatted C sources. It applies the
definition-block rules in the [style guide](STYLE_GUIDE.md#definition-blocks):
documented members are spaced out, blocks are not mixed, and trailing notes do
not wrap. Reason: stacked doc comments between fields hide which field a note is
for. The baseline fix only adds blank lines and shortens two trailing notes.

### 2026-11-12: clang-tidy lint gate

`./dev check` (so CI and the pre-push hook) runs `./dev lint`: clang-tidy with
`.clang-tidy`, zero warnings, for src/, shalec/ and test/ (task shale-mux.15).
clang-format inserts braces, so braces are a format rule, not a lint rule.
One check is off: `DeprecatedOrUnsafeBufferHandling` wants C11 Annex K, which
glibc does not have. Other findings are fixed in the code. NOLINT is only for
confirmed false positives and for callback signatures that shale does not own.

### 2026-11-12: MASTER.md retired

The old master record moved out of the repository into the private wiki (task shale-tah.1, closed).
Its current content now lives in these files: status and order in this page,
feature status in [features](features.md), the hardware matrix in the
[release checklist](release-checklist.md), and the technical debt in bd tasks.
MASTER.md is history only. Do not add status or plans to it.
Earlier scope decisions stay in force: Lua config is core scope, only the `float`
overflow policy is accepted, NVIDIA is a gate for a stable release (not for each feature),
and Overview stays in the 0.1 line.

### 2026-11-12: 0.1 scope decisions

- NVIDIA is not a 0.1 gate. Its hardware pass moved to a `milestone:later` child of shale-y41.5.
- shale-bf9.14 closed as obsolete (MASTER.md retired). shale-y41.11 now covers the public docs and a migration guide.
- The open P0 and P1 tasks outside the old closure (shale-bf9.2, shale-tah.4, shale-bf9.13,
  shale-bf9.16, shale-mux.1, shale-9nc.10) block shale-y41.10 in bd.
- Bug intake for 0.1 is direct report to the maintainer. No public tracker.
