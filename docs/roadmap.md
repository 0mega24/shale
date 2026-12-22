# Roadmap

bd owns each task. This page owns the order, the milestones to 0.1 and the decision record.
Feature status is in [features](features.md). Bug triage is in [triage](triage.md).
The release steps are in the [release checklist](release-checklist.md).

## Status (2026-12-08)

1. Version 0.1.0 is set in `meson.build` and `flake.nix`. There is no tag and no release yet.
2. The core is implemented: BSP tree, monitors, Lua config, IPC, Overview, effects and all 58
   Wayland catalogue entries. All proof is headless on a software renderer.
3. Correctness debt is open in config validation, reload atomicity and monitor roles
   (shale-43k, shale-y9w).
4. `make check` is the merge gate (pre-push hook). CI runs check, contract and sanitize on every
   pull request in about one minute, on self-hosted runners for now (shale-nj1.8).
5. No hardware pass, package validation or fresh-install test has been done for a release candidate.

## Target: 0.1 (public)

Other people can install shale, run it as their session and file useful bugs on GitHub Issues.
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

- Tasks: shale-bf9.3, shale-bf9.4, shale-bf9.5, shale-bf9.6, shale-bf9.7, shale-bf9.9 (done),
  shale-mux.17, shale-mux.8
- Exit test: the unit tests in each task's acceptance criteria pass under `make sanitize`.
  A stalled reader cannot stop frames. Oversized and malformed frames are rejected before mutation.

### M3: Config, reload and model correctness

Goal: a bad config or state file changes nothing. Monitor loss keeps every window reachable.

- Tasks: shale-bf9.31, shale-84p, shale-43k.4, shale-43k.1, shale-43k.2, shale-w7x, shale-453,
  shale-y9w.1, shale-y9w.6, shale-y9w.2, shale-y41.1
- From the 2026-11-19 audit: shale-bf9.21 (test harness, first), shale-bf9.22 to
  shale-bf9.25, shale-bf9.33, shale-43k.7, shale-y9w.7 (decision)
- Exit test: invalid Lua, IPC config and state files leave every old store unchanged (unit and
  contract tests). Removing the last output under each role policy keeps all clients.
  The fail-closed lock passes on real outputs (shale-y41.1).

### M4: First run, Overview core and fresh builds

Goal: a usable first run, an Overview that does what it shows, and reproducible builds.

- Tasks: shale-43k.5, shale-n1f, shale-2cc.1, shale-2cc.2, shale-2cc.3, shale-43k.6,
  shale-bf9.11, shale-bf9.12, shale-bf9.13, shale-43k.3, shale-y9w.3, shale-y9w.5
- Exit test: fresh system and wrap-fallback builds pass with recorded revisions. Every test helper is
  registered or retired. An empty user config can launch a terminal and manage windows.

### M5: Hardware validation

Goal: the desktop works on real hardware with real clients.

- Tasks: shale-dxz, shale-y41.1, shale-y41.3, shale-y41.9.1, shale-y41.2, shale-y41.8, shale-y41.4,
  shale-y41.5, shale-bf9.16
- Start a rough hardware pass early, beside M3: it holds the unknowns (freeze, lock, hotplug,
  capture).
- Exit test: each task's hardware matrix row has a dated record (hardware, driver, build,
  workload, result, limits). Freeze reports have a reproduction or a disposition.
  Performance limits are adopted as numbers.
- NVIDIA: the proprietary NVIDIA pass is a separate task with the label `milestone:later`.
  The 0.1 release notes name NVIDIA as not validated.

### M6: Package and release candidate

Goal: an exact package that a new user can install and run.

- Tasks: shale-y41.6, shale-y41.7, shale-y41.11, shale-nj1 (public release), shale-y41.10
- Exit test: the [release checklist](release-checklist.md) passes on the exact candidate,
  on a fresh Arch install with greetd and an empty config. Then tag `v0.1.0`.

## After 0.1

These tasks are not in the 0.1 dependency closure. They have the label `milestone:later`.

- Geometry and capture: shale-bf9.10 (committed and pending geometry), shale-mux.1,
  shale-9nc.10, shale-y41.9.2.
- Performance (shale-9nc): damage, blur kernel reuse, reconciliation, scratchpad identity and
  animation.
- Daily-driver gaps: VRR (shale-m0e), per-device input settings (shale-484).
- Maintainability (shale-mux): module boundaries, IPC subject parser, focus ownership, style.
- Overview extensions (shale-2cc.4 to shale-2cc.12).
- Group reporting (shale-y9w.4).
- Ledger features (shale-7v6.1 to shale-7v6.4, shale-7v6.6) and native zoom (shale-lcz).

Correctness fixes can pull a later task forward when they need the shared piece it makes.

## Gates for new features

A new feature needs scope, prerequisite ids and acceptance criteria in bd and on this page first.
Broad feature work stays closed until 0.1 is tagged.
A change with a narrower gate can start when its prerequisite ids are closed.

## Daily-driver waves

The owner uses shale every day, so rough edges in daily use come before cleanup. The bd labels
`wave:1` to `wave:4` hold the tasks. A wave ends when its pull requests are merged and the owner has
used the build for a day. Test steps: [building](building.md#run-nested-or-on-a-tty).

1. Focus, unplug, borders and X11: shale-bf9.44, shale-fve.6, shale-fve.8, shale-fve.9, shale-laz,
   shale-4jf, shale-bf9.35, shale-bf9.36, shale-e4q.
2. Multi-monitor comfort and app problems: shale-fve.5, shale-fve.7, shale-4xr, shale-bf9.41,
   shale-bf9.19, shale-bf9.16, shale-2cc.13, shale-9yg (X11 windows lost when Xwayland starts),
   shale-lg0, shale-7mz (monitor modes) and the busy output commits (EBUSY).
3. Config that fails loudly and softly: shale-5zr (skip the bad item, apply the rest), shale-ggm
   (`shale --check-config`), shale-8ex (reload without a relogin), shale-5fs, shale-pgk, shale-zcv,
   shale-m9o, shale-iie, shale-pnw.
4. Real hardware on a second TTY: shale-y41.1, shale-y41.4.3, shale-y41.8.1, shale-y41.9.1,
   shale-y41.3.1.

## Decision record

Each scope or gate change has a dated entry here. Design rationale is in [design notes](design-notes.md).

### 2026-12-08: scope cuts and open decisions after the scope audit

An outside audit of the plan and the code (2026-12-08) found that the 0.1 path waited on work that
does not block a first release, and that bd gate edges, not code, made the order. Owner decisions:

1. EasyMotion moves to the Quickshell shell before 0.1 (shale-mux.17). The `easymotion` verb and
   its keys do not ship. shale-mux.8 then only bounds the Overview action parser.
2. `wm --load-state` is removed. It cannot restore the tree and repeats `init.lua`. The state dump
   stays. shale-bf9.8 and shale-bf9.32 close with it.
3. Committed and pending geometry (shale-bf9.10), shale-mux.1, shale-9nc.10 and the comparison
   with sway, swayfx and bspwm (shale-y41.9.2) move after 0.1. The bf9.10 acceptance is an S4
   cosmetic issue by [triage](triage.md). A wrong frame on real hardware gets its own bug.
4. Overview is frozen as built (shale-2cc.1): all connected monitors, four modes, current
   defaults. The carousel and Activities modes are experimental and can later move to the shell.
5. Lua evaluation has a count hook with a 2 s deadline, and the JIT is off during config
   evaluation, because LuaJIT does not call hooks in compiled code (shale-43k.4). The error uses
   the reload-error path.
6. When the last output goes away, a placeholder monitor keeps all clients. A missing fallback
   means park. No reject (shale-y9w.6).
7. The idle timer design stays as built (shale-y41.4.2). The profile API signature is frozen
   (shale-43k.3.1). The build uses the system LuaJIT, no wrap (shale-bf9.11).
8. bd `blocks` edges show code order only. Milestone walls use the `milestone:mN` labels.
   Work after 0.1 and the deep cleanup epics (shale-tzy.5 to shale-tzy.9) are deferred, so
   `bd ready` shows the 0.1 work.

Decided 2026-12-09 (shale-dsz.1): the primary monitor is the unplug destination and the start
focus; see the y9w.7 entry.

### 2026-12-08: 0.1 is public; the history is filtered in place

0.1 is a public release. This repository becomes public after its history is filtered in place
(git filter-repo): the old wiki folder, the shell config backups, agent briefs and reports, and
screenshots leave every commit. Public bug reports use GitHub Issues; bd stays the private work
tracker, and `shale-xxx` ids in the docs are internal. The self-hosted CI runners are removed
before the switch, because a public pull request must not run code on private machines. CI moves
to GitHub-hosted runners. The work is the epic "Public release" in bd.

### 2026-12-21: fail-soft config and `shale --check-config` in wave 3

The owner's dotfiles set a key that the running shale did not know. The reload refused the whole
config, and a start with it gave a session with no bindings, autostart or monitors. Decided: a bad item is
reported and skipped, and the rest applies, on reload and at startup (shale-5zr). This replaces the
all-or-nothing rule of shale-43k.1 and shale-453. Implemented 2026-12-21 (shale-5zr): a skipped
item keeps its live value on a reload, `wm -d` and `config_reload_error` list all errors, and only
the 2 s deadline and a memory error reject a file whole. A reload runs the last good text of a module
that broke. At startup an error in a module costs only that module, also in a call like
`require("rules").setup()`, because the owner's `init.lua` is only such lines.
Rule options (shale-5fs), animation curves (shale-pgk) and integer ranges (shale-iie) are checked in
the same schema and reported the same way.

The dotfiles and shale are locked apart, so the same error must also show before a deploy. A new
flag loads a config folder with the real loader, prints each error and exits before the commit. It
needs no display, so a Nix check can run it (shale-ggm). Implemented 2026-12-21: `os.execute` and
`io.popen` do nothing in this mode, `os.exit` is an error, and names that need a real output are not
checked.

Added 2026-12-21 (shale-1hl): a `pcall` no longer hides a broken module, or a broken file of the config
folder that `dofile` runs. Both are reported once, and the `pcall` still gets the error, so a config keeps
its own fallback. In a reload a module that worked before runs its last good text instead. A module that
is not found stays silent. A loop does too, except when it would cost the settings of a live module: then
the reload is refused.

### 2026-12-22: an event for monitor geometry (shale-7ycw)

The desktop shell runs `query -M --json` every 2 seconds, because no event tells it that a monitor changed.
The owner approved one new event before 0.1, `monitor_geometry`. Prerequisites: none. Acceptance: one event
for each monitor whose rectangle, content rectangle, scale or transform changed, through IPC, Lua, a reload
or an output-management client; none when nothing changed; format in `docs/ipc.md`; a contract test. Out of
scope: the area that panels reserve, and an event for `--enabled false`.

### 2026-12-22: what a reload does to the live session (shale-8ex, first step)

Every setting was measured in headless sessions: a reload with it, a reload without it, and a fresh start to
compare with. The result is the table "What a reload changes at once" in
`docs/configuration-and-features.md`. Thirteen gaps have an issue with a proposal; the owner picks which ones to
close. Closed: shale-0wq (`rule()` `border`), shale-h5c (the desktop list of `monitor()`), shale-tay (borders
under a changed rule), shale-gb6 (a dropped mirror line), shale-q0h (roles and groups from IPC), shale-niq
(`xwayland.enabled`). New code without a relogin is not planned; `docs/design-notes.md` says what it would
need.

### 2026-12-21: wlroots 0.20.3, no test retry (shale-e4q, shale-bf9.20, shale-t4k)

wlroots 0.20.3 has a fix for the xwm association and map race. 72 runs of the six Xwayland tests on
one machine: 10 first-try failures with 0.20.2, none with 0.20.3. The wrap and `flake.lock` move to
0.20.3 and `test/x11_retry.sh` goes. No test gets a retry. Correction: 0.20.3 does not fix all of
the race; see the next entry.

### 2026-12-21: shale wakes the xwm after X traffic (shale-9yg)

With 0.20.3, 13 and 16 of 72 clients that started Xwayland got no window. The xwm reads X events
only when its socket is readable, but each reply and each flush can move events from the socket to
the queue of xcb. The events then wait until other X traffic comes. The reads and flushes are in many
places in wlroots, so shale does not follow each one: after a dispatch in which xcb read bytes, it
sends the xwm an event for no window, and the xwm reads its queue. A flush can take this event too,
so shale sends one more for new bytes until the event arrives in the xwm. An idle session sends
nothing. Xwayland stays lazy. The rejected choice was to start Xwayland with the session: it then
runs also when no X11 application does, and the same reads and flushes occur later too.

### 2026-12-13: a collapse merges grouped desktops into the fallback's (shale-y9w.17)

When a `collapse` role loses its monitor, each of its desktops that shares a workspace group with a
desktop of the fallback monitor merges into that desktop: the tiled windows join it as one subtree
next to the windows there, and floating windows move over. A desktop with no shared group moves
over as before. When the monitor returns, what still carries the tag goes back to its desktop;
windows the user moved elsewhere stay. Reason: the owner's laptop and Denon use groups "1" to "0";
the Denon windows were on extra desktops with the laptop's names, out of reach by group number.
Owner decision 2026-12-13. `move_to_fallback` does not merge.

### 2026-12-08: a monitor that leaves parks its desktops and gets them back (shale-y9w.7)

When a monitor is unplugged and no role names a fallback, its desktops and their windows move to
the focused monitor. When the same monitor returns, its desktops move back with their windows, in
the old order, with the old visible desktop current; they replace the bootstrap ring. Desktop names
may repeat on one monitor while guests are there; a guest desktop is selected by its id. Reason:
the owner chose it; no window is lost or merged, and nothing is renamed.
2026-12-09: destination changed to the primary monitor, shale-dsz.1.

### 2026-12-08: focus after close is most-recent-first (shale-fve.1, shale-fve.3)

When the focused window closes, focus goes to the most recently used visible window on the same
desktop, tiled or floating (one history search, #77). Position order is used only when the history
has no candidate. Reason: the owner chose it; it matches what the floating path already did.

### 2026-12-09: new windows open on the focused monitor; three pointer and focus keys (shale-fve.1, shale-fve.7)

A new window without a rule opens on the focused monitor, not on the pointer's monitor. This is
what the code does today. Reason: the owner chose it; the keyboard, not the pointer, says where
the user works. The focus rules are in [design notes](design-notes.md#focus-rules).

Three config keys are accepted, each a boolean with default off, which keeps today's behavior
(shale-fve.7):

- `focus_follows_pointer`: the pointer gives keyboard focus to a window it enters.
- `pointer_follows_focus`: the pointer moves to the center of a window when keyboard focus changes
  to it.
- `pointer_follows_monitor`: the pointer moves to the center of a monitor when it becomes the
  focused monitor.

Reason: the owner chose all three, none on by default; they are the bspwm options of the same names.

### 2026-12-08: behavioral gates run on every pull request without required checks (shale-bf9.2)

The check, contract and sanitize jobs run on every pull request and on main; a pull request merges
only when all three are green. GitHub required checks are not set: branch protection needs GitHub
Pro on a private repo. Reason: the merge rule in docs/review.md already gives the same gate.

### 2026-12-06: counted retry for the six Xwayland tests (shale-ill.2, shale-7ak, shale-tzy.1.9)

The six Xwayland tests in docs/known-issues.md run through `test/x11_retry.sh`: one rerun, a
`RETRY <name>` line in the log, the timeout doubled. No other test gets a retry. Reason: the
upstream wlroots xwm stall (shale-t4k) hit most CI runs once CI ran the pixel tests, and a hidden
retry would hide new flakes. Remove the retry when shale-t4k is fixed upstream.

### 2026-12-06: CI runs in the Nix dev shell (shale-ill.1)

CI has three parallel jobs (check, contract, sanitize) that run `make` targets in the same Nix dev
shell as the laptop and the VMs. The Arch container and `scripts/ci-container.sh` are gone, and so is
the detect job. The skip gate no longer allows a missing Pillow, grim, slurp or xdotool: that is an
environment fault and fails. `make analyze` reads only the changed C files on pull requests
(`BASE=origin/main`); main and the nightly run (`make check-full`) read all files. Reason: one
environment, no 30 s package install per job, and a PR wall time under one minute.

### 2026-11-22: isolated review before merge

Each code pull request gets one review by an agent with fresh context, which sees the diff, the
bd task and `docs/review.md`, not the author's reasoning. The orchestrator merges when CI is green
and no critical or high finding is open (user approval). Reason: a second reader catches what the
author is anchored past, and the merge no longer waits for the user.

### 2026-11-22: no line budget gate

The line budget in `make quick` (shale-tzy.2.12) is dropped. It fails each change that adds
lines, so it blocks normal feature work. Code size is not a defect; copied code is. The line
targets of 2026-11-20 are the direction of the cleanup, not limits. Each pull request still
reports its net line count. The copied-code cap (shale-tzy.2.13) stays.

### 2026-11-22: native responsibility

A feature is native only when it transforms real client surfaces in the scene, owns input or
focus atomically, must stay safe while the shell is dead, or needs state only the compositor
has. Other UI goes in the shell (Quickshell) on top of `shalec` and standard
protocols. No plugin runtime. Results: the Overview core stays native and is frozen at its
current modes; its UI extensions are closed (shale-2cc.4, .5, .8, .9, .10, .11). EasyMotion moves
to Quickshell, which also drops cairo and pango (shale-mux.17). The screenshot and clipboard
IPC wrappers are dropped (shale-7v6.6). The application rule catalogue goes to the user config
in the shell config (shale-7v6.5).
Also closed as YAGNI: Overview transition logging (shale-2cc.7) and richer events as a feature
of their own (shale-7v6.2). Hidden-window previews need no setting: a window is not suspended
while a capture session holds it (shale-2cc.13), so OBS window sources and shell previews stay
live across desktop switches. Tests: a test exists because a user-visible behavior or a promise
breaks without it; unit tests are for the mission-critical parts; no coverage target
(shale-tzy.1.29 to .1.31). A copied-code cap becomes a gate (shale-tzy.2.13); the user
approved the build change.

### 2026-11-22: pull request workflow

All changes go through pull requests: one task, one worktree, one branch and one pull request,
with CI on the self-hosted runners as the merge gate. The user merges. Reason: each change gets
its CI run and one revert point. The 100-column reformat (shale-tzy.2.1) merges first, before
any other code branch opens. A lean dig on the same day (12 read-only workers) estimated about
-3,400 lines in src/ and shalec/ and -730 in test/ from edits; its tasks have the label `lean`.
Neither tree.c nor surface.c needs a rewrite. Five bugs from the dig are shale-bf9.37 to
shale-bf9.41.

### 2026-11-20: line targets and lean rules (label lean)

The 32,000-line target of 2026-11-18 is too weak: the 100-column reformat
(shale-tzy.2.1) alone takes src/ and shalec/ from 37,727 to 34,652 lines. The new
targets are counted after the reformat, with `wc -l` over the tracked C files:
src/ and shalec/ at most 30,000 lines, then 27,000 after the review of tree.c and
surface.c (shale-tzy.7.23); test/ at most 20,000 (25,564 today). A rewrite is
allowed when it keeps every feature and removes lines. The targets are not a gate
(2026-11-22: no line budget gate).

Rules for every change: report the net line count; a new test uses the existing
table, matrix or harness and does not copy a setup block; product code keeps the
rule of three (shale-tzy.4.8 writes them into AGENTS.md and CONTRIBUTING.md).
Protocol XML comes from wayland-protocols and wlr-protocols, not copies in the repo
(shale-tzy.5.7). The user approved the wlr-protocols dependency on 2026-11-20. The
nixpkgs package is from 2022 and older than the copies, so a pinned wrap and a
flake source override give the same commit. The largest measured savings: protocol
XML about 3,300 lines, the IPC flag table about 1,300 (shale-tzy.6.16), one shared
test client library about 800 (shale-tzy.5.6).

### 2026-11-19: audit tasks (label audit-2026-11)

An audit of the code, with headless and sanitizer runs, found 40 new items. They
are in bd with the label `audit-2026-11`; each has the steps to reproduce, the
acceptance criteria and a done check. Six are P0 and go into M3, because monitor
loss can crash the compositor or leave the user with no usable focus:
two use-after-free crashes on unplug (shale-bf9.22, shale-bf9.23), focus left on a
removed monitor (shale-bf9.24, shale-bf9.25), the documented config example that
does not load (shale-43k.7), and the decision on what desktops do when a monitor
leaves and returns (shale-y9w.7). shale-bf9.21 (hotplug helpers and a fixed
headless identity) comes first: without it no test can reach the reconnect paths.

Two new epics hold work that had no home: shale-fve (one written focus rule) and
shale-dsz (what the primary monitor controls). Each starts with a decision task
(shale-fve.1, shale-dsz.1). No new config key or option is in scope until its
decision task has a dated entry here.

A second pass on the same day (blur, Xwayland, dead code, test harness, static
analysis) added 20 items with the same label. One is P0 and goes into M3: an X11
window that becomes override-redirect while mapped crashes the compositor
(shale-bf9.33). The blur speed tasks (shale-9nc.16 to shale-9nc.19) change no
config key; the one that changes a default is a decision task (shale-9nc.19).

### 2026-11-18: cleanup epic (shale-tzy)

The code is larger and harder to read than its features need: src/ and shalec/
have 37,727 lines of C, 39 functions have more than 100 lines, about 25 block
pairs are copies, and the tests wait with about 170 fixed sleeps. shale-tzy splits
the cleanup into 93 small tasks in nine groups: tests, gates, feature list from
code, docs, test layout, duplicates, long functions, headers, dead code. Each task
is one idea on its own branch and changes no IPC verb, JSON shape, config key or
Lua API. Target: src/ and shalec/ under 32,000 lines with no feature removed
(replaced on 2026-11-20, see above).
Code tasks wait for the 100-column reformat (shale-tzy.2.1), so the code is
formatted once. Reason: many small safe steps give a large gain without a rewrite.

### 2026-11-18: make replaces ./dev

The `Makefile` is the one entry point (`make help`), in the same shape as the other
projects. `make check` (the pre-push hook) runs `quick`, then `lint` and the unit
suite in parallel. The Clang static analyzer is slow, so it runs in `make analyze`
and in `make check-full`, not in `make check`. Reason: one command set for every
repo, and a fast merge gate.

### 2026-11-13: comment-block gate

`make check` (so CI and the pre-push hook) runs
`scripts/check-comment-blocks.py` on the formatted C sources. It applies the
definition-block rules in the [style guide](STYLE_GUIDE.md#definition-blocks):
documented members are spaced out, blocks are not mixed, and trailing notes do
not wrap. Reason: stacked doc comments between fields hide which field a note is
for.

### 2026-11-12: clang-tidy lint gate

`make check` (so CI and the pre-push hook) runs `make lint`: clang-tidy with
`.clang-tidy`, zero warnings, for src/, shalec/ and test/.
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
