# Roadmap

Where shale goes, what is done, and why it is as it is. An id such as `shale-t26a.14` is a task in the tracker of the
maintainer.

Shale is a stable, fast Wayland compositor for daily use. With a good shell it replaces a desktop
environment. What people could want is there, and what is optional is off by default.

## Words

Workspace, subspace, monitor and node: the [style guide](STYLE_GUIDE.md#words) says what each one means.

## Stages

| Stage | Outcome | State, 2026-12-25 |
|---|---|---|
| 0 Safe install | A bad build is never the next login. Portals, keyring and session parts come with shale | Built. Left: the switch of both machines, greetd on the laptop |
| 1 Clean tree | One job per folder, clear names, no copied blocks, tests sized to risk | Done |
| B Core library | Placement rules without wlroots | Done |
| 2 Stream | One socket gives the full state, then each change | Done |
| 3 Lattice | The shell stops polling. Which-key and window labels work | Done, goes live with the switch |
| 4 Frames | A frame only animates, draws and reports | Done |
| 5 Live Lua | Hooks, plugins, calm reloads | Done |
| 6 Workspace model | Workspaces and subspaces replace desktops, groups and roles | Done. Left: a real dock |
| 7 Expose | All windows at a glance, live, drawn only on demand | Done. Left: the owner's look at OBS |
| 8 Old code leaves | Old socket, verbs and words are gone | Done |
| 9 Features | Each has an option that is off by default | See [the wishes](#what-the-owner-asked-for) |
| 9a Effects | An effects renderer built for shale, in place of SceneFX | Done, checked on an RTX 5060. Left: Intel and AMD |
| 10 Release | An audit of all code, new measurements, then the hardware checks, once, on the final code | Audit, measurements and docs done. Now: 0.1.0-rc.1, then the hardware checks |

Bugs do not interrupt a stage, except a crash, an open lock, lost data, a lost window or a click in the wrong window.

## What the owner asked for

Each wish has a line here, so that none is lost between plans.

| Wish | State | bd |
|---|---|---|
| Splits with more than two children | Done | shale-lj1r |
| Live Overview, three styles | Done | shale-40mn |
| Hidden windows go on for OBS, and only then | Done, look at OBS left | shale-2cc.13 |
| Private windows: show what is behind, or black | Done | |
| Primary monitor for shells | Done | shale-jb9l |
| Where the windows go at an unplug | Done | shale-h52t |
| Underscan, turn, tilt | Done | shale-ihjz.5 |
| Smooth zoom that follows the pointer | Done | shale-5gnv |
| Gradient and moving borders, marks for a state | Done | shale-t26a.13, .18 |
| Apps come back after a login | Done as a plugin | shale-t26a.12 |
| Swipes that follow the finger, VRR, settings per device | Done. Left: a real touchpad | shale-t26a.3, shale-m0e, shale-484 |
| Labels and hints in the shell, keys in shale | Done | shale-p690.3 |
| All of it in Nix | Done, each new option too | |
| Desktop VMs with real monitors | Done, a nightly run waits for the owner | shale-d8ho |
| Columns that are wider than the monitor | Done | shale-t26a.17 |
| Layouts in Lua | Done | shale-t26a.8 |
| One workspace over all monitors | Done | shale-t26a.15 |
| An endless canvas, sideways and up and down | Done. Left: a real touchpad | shale-t26a.19 |
| The same over the monitors of a workspace | Done | shale-t26a.20 |
| A canvas over the monitors of a workspace | Done. Left: real monitors | shale-t26a.21 |
| HDR | Done, checked on an RTX 5060. Left: a look at a real HDR monitor | shale-t26a.14 |
| Benchmarks against other compositors | Done for sway and swayfx, on an RTX 5060 | shale-y41.9.2 |
| A picture that slides or fades at a change of workspace by key | Done | shale-9nc.12 |
| All tiles change in the same frame | Done | shale-bf9.10 |
| Tabs: several windows in one cell | Done | shale-t26a.9 |
| A floating window snaps to an edge | Done | shale-t26a.10 |
| A key lets a window fill the monitor below the bars | Done | shale-t26a.22 |
| A key map, and an example for each optional feature | Done | shale-nj1.26 |
| Small gaps between Lua, `shalec`, the stream and the rules | In work | shale-t26a.26 |
| Remote desktop with Sunshine and Moonlight | Waits for the owner | shale-azbh |
| No gap around a lone window | Done as a plugin. No border there: on hold (owner) | shale-t26a.6 |
| Public release | In preparation, first 0.1.0-rc.1 | shale-nj1 |

## Decision record

Each decision that still explains the code or the plan, the newest first. How shale works is in the
[architecture](architecture.md), and what left is in [removed features](removed.md).

### 2026-12-25: users take a release tag, and main is for developers (owner, shale-nj1.27)

The tags are the border between those who work on shale and those who use it. `main` can be broken for some minutes: a pull request
runs only the tests that it touches, and a merge that breaks another one is taken back ([CI](testing.md#ci)). `make release` tags only a
commit whose verdict is green, and the tag runs everything once more. The machines of the owner take a tag as every user does.

### 2026-12-24: the release waits until everything is built, tested and tidy (owner, shale-nj1)

Shale becomes public when it is complete: all features of the table above, tested, measured and made fast, and the code
tidy, with its names, comments and files. There is no date. The history of the repo is filtered in place first
(decided 2026-12-08). Bugs then come as GitHub issues, and CI leaves the
private machines, because a public pull request must not run code on them. No repo changes its visibility without the owner. NVIDIA must work for a
stable release; for 0.1 its full pass on real hardware can be missing, and the notes say so.

### 2026-12-24: live blur stays the default of a bar (owner, shale-9nc.19)

The blur behind a bar or a launcher follows what is really on the monitor, windows too, and not only the wallpaper. The cheaper
way, a picture of the wallpaper that is blurred once, stays a rule: `rule("waybar", {blur_xray = "auto"})`. The reason to
turn that around was speed, and the renderer of shale took it away: on an RTX 5060 both cost the same
([numbers](performance.md#rtx-5060-2026-12-24)).

### 2026-12-23: the own effects renderer goes in, SceneFX leaves (owner, shale-ihjz.2)

The prototype met its gate. The border is equally wide on all sides and along the arc at each scale, and also on a turned
monitor with underscan. At scale 1 and 2 the pictures are equal on the software renderer, but for the blur, by 3 of 255 at most, and a translucent
border over a shadow, where SceneFX had a darker outer row. At the other scales SceneFX was wrong. The noise in the blur is our own. When a floating window of the usual
profile draws, the GPU needs a fifth of the time on an RTX 5060 ([numbers](performance.md#the-renderer-of-shale-against-scenefx-2026-12-23)). It is not a second scene: ours
draws the effects first, and wlroots stays for the hardware, the protocols and X11. The price is some private fields of
the wlroots scene, all in one file with a check at the start and a test. If they become a problem, only the scene code of
wlroots moves into shale.

### 2026-12-23: `workspace()` lines replace roles, groups and desktop lists (owner, shale-h52t.4, shale-h52t.5)

One line has a workspace and, for each of its subspaces, the monitors in order of preference. It says all that three
calls and their policies said, and core works with nothing else. Commands no longer make, name, move or remove
workspaces: the config is the one place, and a reload keeps the windows. There is no bridge from the old calls
([what to write instead](removed.md)). A monitor name that nothing knows is a warning, because it can be a connector. A monitor that
no line names is blank until somebody opens a workspace there.

The subspaces of a monitor that is away are guests beside those of the other one, each with its own tree, so nothing has to be
taken apart when it returns. Before, they merged into the other one.

### 2026-12-23: The Overview is the workspaces (owner, shale-40mn)

Each workspace is a small copy of its monitor, as in niri, and the open and the choice are one zoom. The lines of all
windows stay as a second style. One setting has the three forms, `overview.style`: `workspaces`, `windows` and
`switcher`. The bar is above the Overview and works, without a rule.

### 2026-12-22: an X11 click waits for X (owner, shale-89ym, shale-8l6a)

After a layout change a click could reach the wrong X11 window or none, because X takes moves and
clicks from two sockets. Shale now holds the press until X has done the moves (#280, how it works:
[architecture](architecture.md)). This reverses "leave it" in shale-8l6a, whose reason was that a hung
X would freeze shale: shale does not block, and a press waits 2 s at most. A click straight after a
swap takes about 1 ms longer.

### 2026-12-22: what shale is built on (owner)

1. Shale is extended by Lua plugins and the socket. Native plugins stay out: one crash would end the session.
2. The compositor supports a live expose. A window of a hidden workspace draws only while something asks for it. Standard
   capture protocols are enough, so there is no protocol of our own.
3. A removed feature leaves completely and gets an entry in [removed features](removed.md). Before 0.1 there is no
   transition period.
4. Tests follow risk: full sessions and tables of variants, no unit test per function. A fix is caught by a test.
5. yyjson is the JSON of the event stream. Nix and the distributions have it, and a build without it takes the pinned wrap
   into the binary.
6. wlroots is upstream at a pinned tag. It carries one patch until upstream has the fix: a client with an odd buffer size and a
   viewport is not closed. A check reports when the patch can go.
7. The session name is `shale`. Portals, keyring and the other session parts are declared dependencies, on by default and
   each one switchable.
8. Everything that Lua or the socket can configure can also be set in a NixOS or home-manager config. The module writes Lua
   and its options come from the config table.

### 2026-12-21: a mistake in the config costs only its own line (owner, shale-5zr, shale-ggm, shale-1hl)

A config with one key that the running shale did not know was refused whole, and a start with it gave a session without
binds, programs or monitors. Now a bad item is reported and skipped, and the rest applies, on a reload and at the start. A skipped item keeps
its live value on a reload. Only the limit of 2 s and a memory error reject a file whole. A reload runs the last good
text of a module that broke, and at the start an error in a module costs only that module, also in a call like
`require("rules").setup()`, because a config can be only such lines.

The config and shale are often updated apart, so the same errors must show before a new one is used: `shale --check-config` loads the
file with the real loader, without a display, so a Nix build can run it.

A `pcall` does not hide a broken module, or a broken file of the config folder that `dofile` runs. Both are reported once, and the
`pcall` still gets the error, so a config keeps its own fallback. A module that is not found stays silent.

### 2026-12-21: shale wakes the xwm after X traffic (shale-9yg)

With wlroots 0.20.3, 13 and 16 of 72 clients that started Xwayland got no window. No test gets a retry for it. The xwm reads X events
only when its socket is readable, but each reply and each flush can move events from the socket to
the queue of xcb. The events then wait until other X traffic comes. The reads and flushes are in many
places in wlroots, so shale does not follow each one: after a dispatch in which xcb read bytes, it
sends the xwm an event for no window, and the xwm reads its queue. A flush can take this event too,
so shale sends one more for new bytes until the event arrives in the xwm. An idle session sends
nothing. Xwayland stays lazy. The rejected choice was to start Xwayland with the session: it then
runs also when no X11 application does, and the same reads and flushes occur later too.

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

### 2026-12-08: a load of the config has a time limit, and no monitor means a placeholder

- Evaluation of the config has a count hook with a limit of 2 s, and the JIT is off, because LuaJIT does not
  call hooks in compiled code (shale-43k.4).
- When the last monitor goes away, a placeholder keeps all windows (shale-y9w.6).
- The primary monitor is the one that gets the focus at the start, and the windows of a monitor that goes (shale-dsz.1,
  2026-12-09). Since 2026-12-23 the `workspace()` lines decide the second.

### 2026-12-08: focus after close is most-recent-first (shale-fve.1, shale-fve.3)

When the focused window closes, focus goes to the most recently used visible window on the same
subspace, tiled or floating. Position order is used only when the history
has no candidate. Reason: the owner chose it; it matches what the floating path already did.

### 2026-11-22: what is native, and what belongs in a shell

A feature is native only when it changes real windows in the scene, owns input or focus in one step, must stay safe while the
shell is dead, or needs state that only the compositor has. Every other part of a desktop is a program on top of
`shalec`, the event stream and standard protocols: bars, labels over windows, screenshots, a clipboard history. So shale
needs no cairo and no pango. The rules for single programs belong in the config of a user.
