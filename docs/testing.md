# Testing

`make` runs every layer, and `make help` lists the targets. It enters `nix develop` when needed; `DEV=` uses the tools of the host.

| Layer | Command | Run time | When CI runs it |
|---|---|---|---|
| Format, comments, docs, spelling, shell syntax | `make quick` | seconds | pull request |
| Lint: clang-tidy, Nix, workflows, scripts | `make lint` | 10 s | pull request |
| Unit | `make test-unit` | 5 s | pull request |
| **Merge gate**: the three above, the cap on copied code, and the contracts of what changed | `make check` | 30 s | pull request, and the pre-push hook |
| Contracts: a real shale without a monitor | `make test-contract` | 1 min | main |
| Random walks: the seeds that are not among the contracts | `make test-stress` | 2 min | main |
| Static analyzer | `make analyze` | 1 min | main |
| Address and undefined behavior sanitizer: the unit suite, and a session that must free all it took | `make sanitize` | 1 min | main |
| Release build, whose `-O3` finds warnings that the debug build does not | `make build-release` | 25 s | main |
| Nix: the modules, the example config, and a login in a virtual machine (needs KVM) | `make nix-check` | 100 s | main, and each night |
| Random steps of the window model: a million with sanitizers, and five million without | `make test-core` | 2 min | each night |
| All of the above but Nix, the suites on the release build, and the contracts and random walks with sanitizers | `make check-full` | 6 min | each night |
| Pixels of the blur and the effects, and explicit sync with the driver, on the GPU of the machine | `make test-render` | 1 min | no |
| By hand on real hardware | [release checklist](release-checklist.md) | hours | no |

The run times are from 16 cores that do nothing else. One test alone:

```sh
nix develop -c meson test -C build-nix shale:zoom_places --print-errorlogs
```

**Secrets.** Meson writes its whole environment to `meson-logs/testlog.txt` and `testlog.json`. The `make` targets first remove
each variable whose name ends in `_TOKEN`, `_PASSWORD`, `_SECRET` or `_KEY`; a direct `meson test` does not. Unset them before
a direct run, and do not share its log.

**What a test may need.** Each test runs through `test/support/isolate.sh`, with its own `/tmp`, network and X displays, so two suites
can run on one machine at once. It needs user namespaces: without them each test fails. A build folder under `/tmp`
does not work, because the tests do not see it. A test that cannot run exits with 77, and meson reports it as skipped with
the reason. CI accepts no skip.

## Which test for what

Tests follow the risk. A test is there because something that a user sees, or a promise, breaks without it. A fix comes
with a test that fails without it, and a row in a table that exists is better than a new file.

| Folder | What is in it |
|---|---|
| `test/unit/` | Logic without a session: the parser of the commands (also with random bytes), selectors, the tree, binds, animations, the JSON reader and writer. `test/unit/core/` has the window model with named cases and random steps |
| `test/contract/` | What shale promises to a user, a script or a client, on a real shale |
| `test/clients/` | The Wayland and X11 programs that the contracts drive |
| `test/support/` | The session, the stage with its devices, and small libraries that stand in for hardware |
| `test/tools/` | Tests of the scripts, the installed files and the gates of the docs |

`test/tools/inventory.sh` fails on a file in `test/` that no test uses.

## Contracts

A contract is Python on `test/support/session.py`: one shale on the headless backend of wlroots with our own renderer, and its
clients. It never sleeps for a fixed time: `wait` looks again after each event, `until` asks again for what no event tells, such
as a file, and only a hang has a limit. At the end the session
sends `wm -q`. A crash or another exit status than 0 fails the test and prints the end of the log.

Most files are tables. A row has a name, the steps, and what must be true after them, so a new case is a new row.
A table that takes more than 20 s is cut in `parts` in `test/meson.build`, which run beside each other as `NAME_part_0` and on;
`share()` gives each its rows. The file run by hand does all of them.

| Files | The promise |
|---|---|
| `commands`, `cli`, `stream_*` | The answer of each command, the tree after it as a picture (`a\|(b/c)`), and the state and each change in the [event stream](stream.md) |
| `config_file`, `first_config`, `calm_reload`, `lua_*` | What a config sets, the exact text of each error, what a reload keeps, and the config that shale has by itself |
| `monitors`, `replug`, `places`, `dock_walk` | Where windows and the focus are when monitors come and go |
| `input`, `keyboard_move`, `repeat`, `zoom`, `tilt` | What each client gets from a pointer, a keyboard, a touch panel, a pen, a touchpad and a drag |
| `protocols` | Each Wayland protocol, request by request. A protocol error that the row does not name fails it |
| `lock`, `private` | Nothing gets past the lock, and no picture shows a private window |
| `resize_frames` | Each frame between two sizes: neighbours change together, text is not stretched, a film does not show twice or too large, and no client hangs |
| `scroll_layout`, `canvas`, `overview_*`, `border_*`, `blur_cache`, `hdr` | The pixels and the places of each feature |
| `xwayland`, `x11_*` | X11 windows, and an X server that hangs or ends |
| `gpu_reset`, `failed_commit`, `cursor_plane`, `vrr` | What hardware does wrong, or does in its own way |

**Random walks** find what no table has. `make test-random SEED=N` runs one: random steps on a live shale with Wayland and X11
windows, and rules that hold after each step (`random_session.py`). A failure prints its steps and the command that repeats it.
`stream_clients.py` does the same with clients of the stream that come, stall, break and go. `make test-contract` runs a few
seeds, `make test-stress` 47 more, and `make check-full` runs those with sanitizers.

**The model checks itself.** A test session sets `SHALE_CHECK_MODEL=1`. Shale then checks every link of its state after each command, and
after each turn of the event loop it looks for a change of a [state record](architecture.md#state-records) that nobody
marked. The first mistake ends it.

**Hardware that is not there.** A library in `test/support/` replaces a function of wlroots or of a driver with `LD_PRELOAD`: monitors with
an EDID, a refused commit, VRR, HDR, a pen, a touch panel, a reset of the GPU. The release build has wlroots in the binary, so
these tests run on the debug build only.

**The renderer.** The contracts draw on the software renderer of Mesa (`WLR_RENDERER_FORCE_SOFTWARE=1`), with the same code as on a card, so
the pixels are the same on each machine. Set it to 0 to use the GPU. Pixman does not work: it draws none of our effects.
Each shale draws in its own thread, and all tests share the compiled shaders in `build-nix/shader-cache`.

## What the tests do not show

A test on the headless backend says nothing about the kernel driver, a real panel, a touchpad, a suspend or a portal. The
[release checklist](release-checklist.md) has these steps, for real hardware. `make bench` and `make bench ARGS=--effects`
[measure the speed](performance.md); they are reports, not gates.

## The docs

`make analyze BASE=origin/main` reads the C files that changed and those that include a changed header. A change of `src/shale.h` is most of the tree.

`make docs-check` is part of `make quick`:

- `check-docs.py`: each link and heading exists, and [the index](README.md) has each page.
- `gen-reference.py --check`: the code and the docs name the same commands, flags, Lua calls and settings, with the same defaults.
  `ninja -C build-nix reference` writes `contrib/reference-config.lua` and `nix/config.json` again.
- `check-removed.sh`: no name of a [removed feature](removed.md) is left.

## CI

CI runs the make targets in the Nix shell, so a green run at home means a green run there. The contracts need `/dev/udmabuf`,
where wlroots puts the pictures when there is no GPU.

**Merge gate** (`ci-passed`), on each pull request: `make check`. clang-tidy reads the changed files, and the contracts are those
that the change touches. [`test/touches`](../test/touches) says which: a row has a path and its tests, and the first row that fits
a file counts. A file without a row runs all of them. The run prints each file with its row. After a change of `test/touches`,
`python3 scripts/pick-tests.py build-nix --check` says if a name in it is wrong.

**Revert gate**, on each commit of main and of a branch `release/*`, one after another: all contracts, all random walks, the sanitizers, the
analyzer on all files, the release build and `make nix-check`. What is red runs once more, alone.

| The second time | What happens |
|---|---|
| Green | The test is flaky. Main stays, and the issue `flaky: NAME` counts it. |
| Red | CI takes the merge back with `revert(scope): title (#N)` and says so in the pull request. Its branch stays: the work goes on in a new pull request. |

CI takes nothing back when main was red before, when a later merge has changed the same lines, when the red commit is such a revert
itself, or when a runner broke. The job `verdict` says in its first line which of these it was: `green`, `flaky`, `a test broke` or
`the runner broke`. GitHub lets no job push a change of `.github/workflows`, so a person takes such a merge back.

The nightly run is all of `make check-full` in jobs side by side, `make nix-check`, and a build with the newest wlroots. `ci_gates` fails
when a target of `make check-full` is in no job, or a slice of it. A release tag starts the same run, and makes the release page when it is
green ([checklist](release-checklist.md#publish)).
