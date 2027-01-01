# Roadmap

This page records where shale is going, what is done, and why shale works as it does, for contributors. An id such as
`shale-t26a.14` refers to a task in the maintainer's private issue tracker, not to a GitHub issue.

The goal: shale is a stable, fast Wayland compositor for daily use. Together with a good desktop shell it replaces a desktop
environment. What people could want is there, and what is optional is off by default.

## Words

Workspace, subspace, monitor and node: the [style guide](STYLE_GUIDE.md#words) defines each one.

## Stages

| Stage | Outcome | Progress, 2026-12-25 |
|---|---|---|
| 0 Safe install | A bad build never becomes the next login. Portals, keyring and session components come with shale | Built. Left: switching both of the owner's machines, greetd on the laptop |
| 1 Clean tree | One job per folder, clear names, no copied blocks, tests sized to the risk | Done |
| B Core library | Placement rules without wlroots | Done |
| 2 Stream | One socket sends the full state, then every change | Done |
| 3 Lattice | The shell stops polling. Which-key and window labels work | Done; goes live with the switch |
| 4 Frames | A frame only animates, draws and reports | Done |
| 5 Live Lua | Hooks, plugins, calm reloads | Done |
| 6 Workspace model | Workspaces and subspaces replace desktops, groups and roles | Done. Left: a real dock |
| 7 Overview | All windows at a glance, live, drawn only on demand | Done. Left: the owner's check with OBS |
| 8 Old code removed | The old socket, verbs and terms are gone | Done |
| 9 Features | Each feature has a setting that is off by default | See [the requests](#requested-features) |
| 9a Effects | An effects renderer built for shale, in place of SceneFX | Done, checked on an RTX 5060. Left: checks on Intel and AMD graphics |
| 10 Release | An audit of all code, new measurements, then the hardware checks, once, on the final code | Audit, measurements and docs done. Now: 0.1.0-rc.3, then the hardware checks |

Bugs do not interrupt a stage, except for a crash, a lock that can be bypassed, lost data, a lost window or a click that reaches the
wrong window.

## What is left before 0.1.0

This is the only plan. It replaces two drafts from 22 December 2026, one that began with the event stream and one that began with
the workspace model. Everything in both is built, in this repository.

| Step | Check | bd |
|---|---|---|
| 1. Daily use runs an installed build, not the build folder. `make promote` starts the new build once without a screen, and keeps the last good one | Log in to a promoted build, run `make rollback`, log in again | shale-yubw |
| 2. Both of the owner's machines run the same release | `shale --version` and `shale-doctor` on each | shale-v13g |
| 3. The owner's key bindings, a few at a time | A day of use after each group | shale-v13g.1 |
| 4. Bugs from daily use, first the failed frames on the laptop screen | The log of one day has no `the kernel is busy` | shale-bz1, shale-abk6 |
| 5. Real hardware, once, on the final code | By hand: dock, lid, pen, touch, HDR, VRR, and screen sharing with a private window. Then the [release checklist](release-checklist.md) | shale-162m |
| 6. Release 0.1.0 | The checklist passes on the exact commit | shale-nj1 |

Steps 3 and 4 can run at the same time.

## Requested features

Each request of the owner has a row here, so that none gets lost between plans.

| Request | Progress | bd |
|---|---|---|
| Splits with more than two children | Done | shale-lj1r |
| Live Overview, three styles | Done | shale-40mn |
| Hidden windows keep drawing for OBS, and only then | Done. Left: a check with OBS | shale-2cc.13 |
| Private windows: show what is behind them, or black | Done | |
| Primary monitor for shells | Done | shale-jb9l |
| Where windows go when a monitor is unplugged | Done | shale-h52t |
| Underscan, rotation, tilt | Done | shale-ihjz.5 |
| Smooth zoom that follows the pointer | Done | shale-5gnv |
| Zoom of the whole desktop, over all monitors | Done. Left: real monitors | shale-ez8 |
| Gradient and animated borders, indicators for window states | Done | shale-t26a.13, .18 |
| Applications reopen after a login | Done as a Lua plugin | shale-t26a.12 |
| Swipes that follow the fingers, VRR, settings per device | Done. Left: a real touchpad | shale-t26a.3, shale-m0e, shale-484 |
| Labels and hints in the shell, key bindings in shale | Done | shale-p690.3 |
| Everything configurable in Nix | Done, including each new setting | |
| Desktop VMs with real monitors | Done; a nightly run waits for the owner | shale-d8ho |
| Scrolling columns that can be wider than the monitor | Done | shale-t26a.17 |
| Layouts in Lua | Done | shale-t26a.8 |
| One workspace across all monitors | Done | shale-t26a.15 |
| A canvas that pans sideways and up and down | Done. Left: a real touchpad | shale-t26a.19 |
| Scrolling columns across the monitors of a workspace | Done | shale-t26a.20 |
| A canvas across the monitors of a workspace | Done. Left: real monitors | shale-t26a.21 |
| HDR | Done, checked on an RTX 5060. Left: a look at a real HDR monitor | shale-t26a.14 |
| Benchmarks against other compositors | Done for sway and swayfx, on an RTX 5060 | shale-y41.9.2 |
| A workspace change by key slides or fades | Done | shale-9nc.12 |
| All tiles resize in the same frame | Done | shale-bf9.10 |
| Tabs: several windows in one cell | Done | shale-t26a.9 |
| A floating window snaps to an edge | Done | shale-t26a.10 |
| A key makes a window fill the monitor below the bars | Done | shale-t26a.22 |
| A key map, and an example for each optional feature | Done | shale-nj1.26 |
| Close small gaps between Lua, `shalec`, the stream and the rules | In progress | shale-t26a.26 |
| Remote desktop with Sunshine and Moonlight | Waiting for the owner | shale-azbh |
| No gap around a lone window | Done as a Lua plugin. No border there: on hold (owner) | shale-t26a.6 |
| Public release | The repository is public, now at 0.1.0-rc.3 | shale-nj1 |

## Decision record

Every decision that still explains the code or the plan, newest first. The [architecture](architecture.md) describes how shale
works, and [removed features](removed.md) lists what was removed.

### 2027-01-01: the zoom covers the whole desktop (owner, #592)

- The zoom of the whole desktop replaces the zoom of one monitor. There is one behavior and no setting to choose between them.
- `zoom.follow = "center"` keeps the pointer in the middle of the monitor nearest to the middle of the layout. On a tie it
  uses the primary monitor if that is one of them. It does not use the middle of the layout itself, because that point can
  fall on a bezel or a gap.
- Focus, new windows and key bindings follow the desktop content under the pointer, as without the zoom, because the zoom
  changes only the picture.

How it works: each monitor still draws its own scene. The last pass then composes each glass from the finished pictures of
all monitors.

Rejected: moving the scene view of each monitor. Every pan would then redraw the scene with its blurs.

### 2026-12-25: users install release tags, and main is for developers (owner, shale-nj1.27)

The tags separate the people who work on shale from the people who use it. `main` can be broken for a few minutes: a pull request
runs only the tests that it touches, and a merge that breaks another test is reverted ([CI](testing.md#ci)). `make release` tags
only a commit whose verdict is green, and the tag runs every check once more. The owner's machines install a tag like every other
user.

### 2026-12-24: the release waits until everything is built, tested and tidy (owner, shale-nj1)

Shale becomes public when it is complete: every feature in the table above built, tested, measured and made fast, and the code tidy
in its names, comments and files. There is no date. First the repository history is filtered in place (decided 2026-12-08). After
that, bugs are reported as GitHub issues, and CI moves off the private machines, because a public pull request must not run code on
them. No repository changes its visibility without the owner. NVIDIA must work for a stable release; for 0.1 its full pass on real
hardware can be missing, and the release notes say so.

### 2026-12-24: live blur stays the default for bars (owner, shale-9nc.19)

The blur behind a bar or a launcher follows what is actually on the monitor, including windows, not only the wallpaper. The cheaper
option, a wallpaper image that is blurred once, remains available as a rule: `rule("waybar", {blur_xray = "auto"})`. The reason to
make that the default was speed, and shale's renderer removed that reason: on an RTX 5060 both cost the same
([numbers](performance.md#rtx-5060-2026-12-24)).

### 2026-12-23: shale's own effects renderer replaces SceneFX (owner, shale-ihjz.2)

The prototype passed its gate. The border has the same width on all sides and along the arc at every scale, also on a rotated
monitor with underscan. At scales 1 and 2, the images on the software renderer are identical, except for the blur, which differs by
at most 3 of 255, and a translucent border over a shadow, where SceneFX drew a darker outer row. At the other scales SceneFX was
wrong. The noise in the blur is shale's own. When a floating window with the usual profile draws, the GPU needs a fifth of the time
on an RTX 5060 ([numbers](performance.md#the-renderer-of-shale-against-scenefx-2026-12-23)). It is not a second scene: shale's
renderer draws the effects, and wlroots still handles the hardware, the protocols and X11. The cost is a few private fields of the
wlroots scene, all in one file, with a check at startup and a test. If they become a problem, only the scene code of wlroots moves
into shale.

### 2026-12-23: `workspace()` lines replace roles, groups and desktop lists (owner, shale-h52t.4, shale-h52t.5)

One line names a workspace and, for each of its subspaces, the monitors in order of preference. It expresses everything that three
calls and their policies did, and core works with nothing else. Commands no longer create, name, move or remove workspaces: the
config is the only place for that, and a reload keeps the windows. There is no compatibility layer for the old calls
([what to write instead](removed.md)). An unknown monitor name is a warning, because it can be a connector. A monitor that no line
names is blank until someone opens a workspace there.

The subspaces of a disconnected monitor become guests beside the subspaces of a connected monitor, each with its own tree, so
nothing has to be taken apart when the monitor reconnects. Before, they merged into the other monitor's subspace.

### 2026-12-23: the Overview shows the workspaces (owner, shale-40mn)

Each workspace is a thumbnail of its monitor, as in niri, and opening the Overview and selecting a window are one zoom. The rows of
all windows remain as a second style. One setting, `overview.style`, selects among the three styles: `workspaces`, `windows` and
`switcher`. The bar stays above the Overview and works there, without a rule.

### 2026-12-22: an X11 click waits for X (owner, shale-89ym, shale-8l6a)

After a layout change a click could reach the wrong X11 window or none, because X receives moves and clicks through two sockets.
Shale now holds the press until X has applied the moves (#280; how it works: [architecture](architecture.md#x11-windows)). This
reverses the decision "leave it" in shale-8l6a, whose reason was that a hung X server would freeze shale: shale does not block, and a
press waits 2 s at most. A click right after a swap takes about 1 ms longer.

### 2026-12-22: what shale is built on (owner)

1. Shale is extended with Lua plugins and through the socket. Compiled plugins stay out: one crash would end the session.
2. The compositor supports a live Overview. A window on a hidden workspace draws only while something asks for its content.
   Standard capture protocols are enough, so there is no protocol of shale's own.
3. A removed feature is removed completely and gets an entry in [removed features](removed.md). Before 0.1 there is no transition
   period.
4. Tests follow the risk: full sessions and tables of variants, no unit test for every function. Every fix comes with a test that
   catches the bug.
5. yyjson is the JSON library of the event stream. Nix and the distributions package it, and a build without it links the pinned
   wrap into the binary.
6. shale uses upstream wlroots at a pinned tag. It carries one patch until upstream has the fix: a client with an odd buffer size
   and a viewport is not disconnected. A check reports when the patch can be dropped.
7. The session name is `shale`. Portals, keyring and the other session components are declared dependencies, on by default, and
   each can be turned off.
8. Everything that Lua or the socket can configure can also be set in a NixOS or home-manager config. The module writes Lua, and
   its options come from the table of settings.

### 2026-12-21: a mistake in a config item skips only that item (owner, shale-5zr, shale-ggm, shale-1hl)

A config with one setting that the running shale did not know was rejected as a whole, and starting with it gave a session without
key bindings, programs or monitors. Now a bad item is reported and skipped, and the rest applies, on a reload and at startup. On a
reload, a skipped item keeps its live value.

Some errors still affect the whole file. On a reload, a syntax or runtime error in `init.lua` itself, the 2 s limit and a memory
error keep the running config unchanged. At startup, a syntax or runtime error applies what was set before the error, and the 2 s
limit or a memory error starts shale with the default config. A reload runs the last good text of a module that broke. At startup,
an error in a module costs only that module, also in a call like `require("rules").setup()`, because a config can consist of only
such lines.

The config and shale are often updated separately, so the same errors must show before a new config is used: `shale --check-config`
loads the file with the real loader, without a display, so a Nix build can run it.

A `pcall` does not hide a broken module, or a broken file in the config folder that `dofile` runs. Both are reported once, and the
`pcall` still receives the error, so a config keeps its own fallback. A module that is not found is not reported.

### 2026-12-21: shale wakes the xwm after X traffic (shale-9yg)

With wlroots 0.20.3, 13 and 16 out of 72 clients that started Xwayland got no window. No test is retried for this. The xwm reads X
events only when its socket is readable, but every reply and every flush can move events from the socket into the xcb queue. Those
events then wait until other X traffic arrives. The reads and flushes are spread across wlroots, so shale does not track each one:
after a dispatch in which xcb read bytes, shale sends the xwm an event for no window, and the xwm reads its queue. A flush can also
consume this event, so shale sends another one for new bytes until the event reaches the xwm. An idle session sends nothing.
Xwayland still starts on demand. The rejected alternative was to start Xwayland with the session: it would then run even when no X11
application does, and the same reads and flushes would still happen later.

### 2026-12-09: new windows open on the focused monitor; three pointer and focus settings (shale-fve.1, shale-fve.7)

A new window without a rule opens on the focused monitor, not on the pointer's monitor. This is what the code does today. Reason:
the owner chose it; the keyboard, not the pointer, shows where the user works. The rules are in
[focus rules](architecture.md#focus-rules).

Three settings are accepted, each a boolean that is off by default, which keeps the current behavior (shale-fve.7):

- `focus_follows_pointer`: the pointer gives keyboard focus to a window that it enters.
- `pointer_follows_focus`: the pointer moves to the center of a window when keyboard focus moves to it.
- `pointer_follows_monitor`: the pointer moves to the center of a monitor when it becomes the focused monitor.

Reason: the owner chose all three, none on by default; they are the bspwm options of the same names.

### 2026-12-08: loading the config has a time limit, and without a monitor a placeholder keeps the windows

- Evaluating the config has a count hook with a limit of 2 s, and the JIT is off, because LuaJIT does not call hooks in compiled
  code (shale-43k.4).
- When the last monitor goes away, a placeholder keeps all windows (shale-y9w.6).
- The primary monitor gets the focus at startup and receives the windows of a monitor that goes away (shale-dsz.1, 2026-12-09).
  Since 2026-12-23 the `workspace()` lines decide the second.

### 2026-12-08: focus after a close goes to the most recently used window (shale-fve.1, shale-fve.3)

When the focused window closes, focus goes to the most recently used visible window on the same subspace, tiled or floating.
Position order is used only when the history has no candidate. Reason: the owner chose it; it matches what the code for floating
windows already did.

### 2026-11-22: what belongs in shale, and what belongs in a shell

A feature belongs in shale only when it changes real windows in the scene, owns input or focus in one step, must stay safe while the
shell is not running, or needs state that only the compositor has. Every other part of a desktop is a program on top of `shalec`,
the event stream and standard protocols: bars, labels over windows, screenshots, a clipboard history. So shale needs no cairo and no
pango. Rules for individual programs belong in the user's config.
