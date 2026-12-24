# Roadmap

bd owns each task. This page owns the order of the stages and the decision record.

Shale is a stable, fast Wayland compositor for daily use. With a good shell it replaces a desktop
environment. What people could want is there, and what is optional is off by default.

## Words

Workspace, subspace, monitor and node: the [style guide](STYLE_GUIDE.md#words) says what each one means.

## Stages

A stage ends when its "done when" holds. Each stage is a bd epic.

| Stage | Outcome | State, 2026-12-24 |
|---|---|---|
| 0 Safe install | A bad build is never the next login. Portals, keyring and session parts come with shale | Built. Left: the switch of both machines, greetd on the laptop |
| 1 Clean tree | One job per folder, clear names, no copied blocks, tests sized to risk | Done |
| B Core library | Placement rules without wlroots | Done |
| 2 Stream | One socket gives the full state, then each change | Done |
| 3 Lattice | The shell stops polling. Which-key and window labels work | Done, goes live with the switch |
| 4 Frames | A frame only animates, draws and reports | Done. Left: the default blur of a bar |
| 5 Live Lua | Hooks, plugins, calm reloads | Done. Left: a new `autostart` line in a reload |
| 6 Workspace model | Workspaces and subspaces replace desktops, groups and roles | Done. Left: a real dock |
| 7 Expose | All windows at a glance, live, drawn only on demand | Done. Left: the owner's look at OBS |
| 8 Old code leaves | Old socket, verbs and words are gone | Done. Left: hints of the move mode in the shell |
| 9 Features | Each has an option that is off by default | See below |
| 9a Effects | An effects renderer built for shale, in place of SceneFX | Done |
| 10 Release | An audit of all code, new measurements, then the hardware checks, once, on the final code | Audit runs |

Bugs do not interrupt a stage, except a crash, an open lock, lost data, a lost window or a click in the wrong window.

## What the owner asked for

Each wish has a line here, so that none is lost between plans.

| Wish | State | bd |
|---|---|---|
| Splits with more than two children | Done | shale-lj1r |
| Live Overview, three arrangements | Done | shale-40mn |
| Hidden windows go on for OBS, and only then | Done, look at OBS left | shale-2cc.13 |
| Private windows: show what is behind, or black | Done | |
| Primary monitor for shells | Done | shale-jb9l |
| Where the windows go at an unplug | Done | shale-h52t |
| Underscan, turn, tilt | Done | shale-ihjz.5 |
| Smooth zoom that follows the pointer | Done | shale-5gnv |
| Gradient and moving borders, marks for a state | Done | shale-t26a.13, .18 |
| Apps come back after a login | Done as a plugin | shale-t26a.12 |
| Swipes that follow the finger, VRR, settings per device | Done | shale-t26a.3, shale-m0e, shale-484 |
| Labels and hints in the shell, keys in shale | Labels done, hints of the move mode left | shale-p690.3 |
| All of it in Nix | Done, each new option too | |
| Desktop VMs with real monitors | Done, a nightly run waits for the owner | shale-d8ho |
| A row of columns that scrolls | In work | shale-t26a.17 |
| Layouts in Lua | In work | shale-t26a.8 |
| One workspace over all monitors | In work | shale-t26a.15 |
| An endless canvas, sideways and up and down | Planned, next | shale-t26a.19 |
| HDR | First version, test on the card | shale-t26a.14 |
| Benchmarks against other compositors | Planned | shale-y41.9.2 |
| A picture that slides or fades at a change of workspace by key | Planned | shale-9nc.12 |
| All tiles change in the same frame | Planned | shale-bf9.10 |
| Remote desktop with Sunshine and Moonlight | Waits for the owner | shale-azbh |
| Tabs, windows that snap to an edge, no border for a lone window | On hold (owner) | shale-t26a.9, .10 |
| Public release | On hold (owner) | shale-nj1 |

## Decision record

Each scope or gate change has a dated entry here. How shale works is in the [architecture](architecture.md).

### 2026-12-23: the own effects renderer goes in, SceneFX leaves (owner, shale-ihjz.2)

The prototype met its gate. The border is equally wide on all sides and along the arc at each scale, and also on a turned
monitor with underscan. At scale 1 and 2 the pictures are equal on the software renderer, but for the blur, by 3 of 255 at most, and a translucent
border over a shadow, where SceneFX had a darker outer row. At the other scales SceneFX was wrong. The noise in the blur is our own. When a floating window of the usual
profile draws, the GPU needs a fifth of the time on an RTX 5060 ([numbers](performance.md#rtx-5060-2026-12-23)). It is not a second scene: ours
draws the effects first, and wlroots stays for the hardware, the protocols and X11. The price is some private fields of
the wlroots scene, all in one file with a check at the start and a test. If they become a problem, only the scene code of
wlroots moves into shale.

### 2026-12-23: `workspace()` lines replace roles, groups and desktop lists (owner, shale-h52t.5)

One line has a workspace and, for each of its sections, the screens in order of preference. It says all that three
calls and their policies said, and core works with nothing else. Commands no longer make, name, move or remove
workspaces: the config is the one place, and a reload keeps the windows. There is no bridge from the old calls,
because the owner is the only user ([what to write instead](removed.md)). A screen name that nothing knows is a warning,
because it can be a port. A screen that no line names is blank until somebody opens a workspace there.

### 2026-12-23: core decides which desktop is on which screen (owner, shale-h52t.4)

A list of screens for each desktop replaces the hand over, the merge and the return. The desktops of a monitor
that is away are guests beside those of the other one, each with its own tree, so nothing has to be taken
apart when it returns. Before, the desktops moved to the other monitor (shale-y9w.7) or merged into its own (shale-y9w.17).
Also new: `desktop -f` shows the whole workspace on all its screens, `desktop -s` swaps the windows and not the
names, an unlisted screen is blank, and `move_to_fallback` is `collapse` until it leaves.

### 2026-12-23: The Overview is the workspaces (owner, shale-40mn)

Each workspace is a small copy of its monitor, as in niri, and the open and the choice are one zoom. The rows of all
windows stay as a second arrangement. One setting has the three forms, `overview.arrangement`: `workspaces`, `rows` and
`switch`. The bar is above the Overview and works, without a rule.

### 2026-12-22: an X11 click waits for X (owner, shale-89ym, shale-8l6a)

After a layout change a click could reach the wrong X11 window or none, because X takes moves and
clicks from two sockets. Shale now holds the press until X has done the moves (#280, how it works:
[architecture](architecture.md)). This reverses "leave it" in shale-8l6a, whose reason was that a hung
X would freeze shale: shale does not block, and a press waits 2 s at most. A click straight after a
swap takes about 1 ms longer.

### 2026-12-22: rebuild in stages (owner)

1. The event stream comes before the new model, because it breaks nothing and shows what the model
   switch changes. The model comes before 0.1. This reverses the order of 2026-12-08.
2. Breaking changes to the config and the socket are fine. There is no transition period.
3. A removed feature leaves completely and gets an entry in `docs/removed.md`.
4. Shale is extended by Lua plugins and the socket. Native plugins stay out: one crash would end
   the session. This replaces "no plugin runtime".
5. The compositor supports a live expose. A window of a hidden workspace draws only while something
   asks for it. This replaces the freeze of Overview and the rule against repainting hidden windows.
   Standard capture protocols are enough, so there is no custom protocol.
6. Tests follow risk: full sessions and tables of variants, no unit test per function.
7. A fix is caught by a test. A row in a table is better than a new file.
8. yyjson is a new dependency, for the JSON of the event stream. Nix and the distributions have it. A build
   without it takes the pinned wrap (0.12.0) into the binary.
9. wlroots carries one patch until upstream has the fix: a client with an odd buffer size and a
   viewport is not closed. It is the only exception to "no patches". Shale builds pinned wlroots
   and SceneFX on every machine, and a check reports when the patch can go.
10. Shale gets its own effects renderer after stage 7, cut from the MIT code of SceneFX to the
    effects that the config offers. It starts with a measurement and a prototype. If the prototype
    is not faster, SceneFX stays. Until then all SceneFX calls stay in one folder.
11. The session name is `shale`. Portals, keyring and the other session parts are declared
    dependencies, on by default and each one switchable.
12. Everything that Lua or the socket can configure can also be set in a NixOS or home-manager
    config. The module writes Lua and its options come from the config table.

### 2026-12-08: scope cuts and open decisions after the scope audit

An outside audit of the plan and the code (2026-12-08) found that the 0.1 path waited on work that
does not block a first release, and that bd gate edges, not code, made the order. Owner decisions:

1. EasyMotion moves to the Quickshell shell before 0.1 (shale-mux.17). The `easymotion` verb and
   its keys do not ship. shale-mux.8 then only bounds the Overview action parser.
2. `wm --load-state` is removed. It cannot restore the tree and repeats `init.lua`. The state dump
   stays. shale-bf9.8 and shale-bf9.32 close with it.
3. Committed and pending geometry (shale-bf9.10), shale-mux.1, shale-9nc.10 and the comparison
   with sway, swayfx and bspwm (shale-y41.9.2) move after 0.1. The bf9.10 acceptance is an S4
   cosmetic issue ([severity](release-checklist.md#bugs-that-block)). A wrong frame on real hardware gets its own bug.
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
focus.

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
(`xwayland.enabled`). New code without a relogin is not planned; the
[architecture](architecture.md#start-children-and-shutdown) says what it would need.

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

### 2026-12-08: focus after close is most-recent-first (shale-fve.1, shale-fve.3)

When the focused window closes, focus goes to the most recently used visible window on the same
desktop, tiled or floating (one history search, #77). Position order is used only when the history
has no candidate. Reason: the owner chose it; it matches what the floating path already did.

### 2026-12-09: new windows open on the focused monitor; three pointer and focus keys (shale-fve.1, shale-fve.7)

A new window without a rule opens on the focused monitor, not on the pointer's monitor. This is
what the code does today. Reason: the owner chose it; the keyboard, not the pointer, says where
the user works. The rules are in [focus rules](architecture.md#focus-rules).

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
feature status in bd, the hardware matrix in the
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
