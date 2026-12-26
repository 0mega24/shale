# Testing

This page explains the test layers of shale, which test belongs where, and what CI runs, for contributors. `make` runs every layer,
and `make help` lists the targets. It enters `nix develop` when needed; `DEV=` uses the tools of the host instead.

| Layer | Command | Run time | When CI runs it |
|---|---|---|---|
| Format, comments, docs, spelling, shell syntax | `make quick` | seconds | pull request |
| Lint: clang-tidy, Nix, workflows, scripts | `make lint` | 10 s | pull request |
| Unit | `make test-unit` | 5 s | pull request |
| **Merge gate**: the three layers above, the limit on copied code, and the contracts that the change touches | `make check` | 30 s | pull request, and the pre-push hook |
| Contracts: a real shale without a monitor | `make test-contract` | 1 min | main |
| Random walks: the seeds that are not among the contracts | `make test-stress` | 2 min | main |
| Static analyzer | `make analyze` | 1 min | main |
| Address and undefined-behavior sanitizers: the unit suite, and a session that must free everything it allocated | `make sanitize` | 1 min | main |
| Release build, whose `-O3` finds warnings that the debug build misses | `make build-release` | 25 s | main |
| Nix: the modules, the example config, and a login in a virtual machine (needs KVM) | `make nix-check` | 100 s | main, and nightly |
| Random steps of the window model: a million with sanitizers, and five million without | `make test-core` | 2 min | nightly |
| Everything above except Nix, plus the suites on the release build, and the contracts and random walks with sanitizers | `make check-full` | 6 min | nightly |
| Pixels of the blur and the effects, and explicit sync with the driver, on the GPU of the machine | `make test-render` | 1 min | never |
| By hand on real hardware | [release checklist](release-checklist.md) | hours | never |

The run times are from 16 otherwise idle cores. To run one test:

```sh
nix develop -c meson test -C build-nix shale:zoom_places --print-errorlogs
```

`make analyze BASE=origin/main` reads only the C files that changed and those that include a changed header. A change to
`src/shale.h` covers most of the tree.

**Secrets.** Meson writes its whole environment to `meson-logs/testlog.txt` and `testlog.json`. The `make` targets first remove each
variable whose name ends in `_TOKEN`, `_PASSWORD`, `_SECRET` or `_KEY`; a direct `meson test` does not. Unset them before a direct
run, and do not share its log.

**Requirements.** Each test runs through `test/support/isolate.sh`, with its own `/tmp`, network and X displays, so two suites can
run on one machine at once. This needs user namespaces: without them every test fails. A build folder under `/tmp` does not work,
because the tests cannot see it. A test that cannot run exits with 77, and Meson reports it as skipped, with the reason. CI accepts
no skipped test.

## Where each test belongs

Tests follow the risk. A test exists because something that a user sees, or a promise, would break without it. A fix comes with a
test that fails without the fix, and a new row in an existing table is better than a new file.

| Folder | Contents |
|---|---|
| `test/unit/` | Logic without a session: the command parser (also with random bytes), selectors, the tree, key bindings, animations, the JSON reader and writer. `test/unit/core/` tests the window model with named cases and random steps |
| `test/contract/` | What shale promises to a user, a script or a client, tested on a real shale |
| `test/clients/` | The Wayland and X11 programs that the contracts drive |
| `test/support/` | The session, the test stage with its devices, and small libraries that replace hardware |
| `test/tools/` | Tests of the scripts, the installed files and the docs checks |

`test/tools/inventory.sh` fails on any file in `test/` that no test uses.

## Contracts

A contract is a Python test built on `test/support/session.py`: one shale on the wlroots headless backend with shale's own renderer,
and its clients. It never sleeps for a fixed time: `wait` checks again after each event, `until` polls for what no event reports,
such as a file, and only a hang has a time limit. At the end the session sends `wm -q`. A crash or any exit status other than 0
fails the test and prints the end of the log.

Most files are tables. A row has a name, the steps, and what must be true after them, so a new case is a new row. A table that
takes more than 20 s is split into `parts` in `test/meson.build`, which run in parallel as `NAME_part_0` and so on; `share()` assigns
each part its rows. A file run by hand runs all rows.

| Files | What they promise |
|---|---|
| `commands`, `cli`, `stream_*` | The answer to each command, the tree after it as a diagram (`a\|(b/c)`), and the state and every change in the [event stream](stream.md) |
| `config_file`, `first_config`, `calm_reload`, `lua_*` | What a config sets, the exact text of each error, what a reload keeps, and the default config |
| `monitors`, `replug`, `places`, `dock_walk` | Where windows and the focus are when monitors disconnect and reconnect |
| `input`, `keyboard_move`, `repeat`, `zoom`, `tilt` | What each client receives from a pointer, a keyboard, a touchscreen, a pen, a touchpad and a drag |
| `protocols` | Each Wayland protocol, request by request. A protocol error that the row does not name fails the row |
| `lock`, `private` | Nothing gets past the lock, and no capture shows a private window |
| `resize_frames` | Each frame between two sizes: neighbors change together, text is not stretched, a video does not show twice or too large, and no client hangs |
| `scroll_layout`, `canvas`, `overview_*`, `border_*`, `blur_cache`, `hdr` | The pixels and the positions of each feature |
| `xwayland`, `x11_*` | X11 windows, and an X server that hangs or exits |
| `gpu_reset`, `failed_commit`, `cursor_plane`, `vrr` | What hardware does wrong, or does in its own way |

**Random walks** find what no table covers. `make test-random SEED=N` runs one: random steps on a live shale with Wayland and X11
windows, and invariants that must hold after each step (`random_session.py`). A failure prints its steps and the command that
repeats it. `stream_clients.py` does the same with stream clients that connect, stall, break and disconnect. `make test-contract`
runs a few seeds, `make test-stress` runs 47 more, and `make check-full` runs those with sanitizers.

**Model self-checks.** A test session sets `SHALE_CHECK_MODEL=1`. Shale then checks every link in its state after each command,
and after each turn of the event loop it looks for a change to a [state record](architecture.md#state-records) that nobody marked.
The first mistake ends the session.

**Missing hardware.** A library in `test/support/` replaces a wlroots or driver function with `LD_PRELOAD`: monitors with an EDID, a
refused commit, VRR, HDR, a pen, a touchscreen, a GPU reset. The release build links wlroots into the binary, so these tests run on
the debug build only.

**The renderer.** The contracts draw with the Mesa software renderer (`WLR_RENDERER_FORCE_SOFTWARE=1`), with the same code as on a
GPU, so the pixels are the same on every machine. Set the variable to 0 to use the GPU. Pixman does not work: it draws none of
shale's effects. Each shale draws in its own thread, and all tests share the compiled shaders in `build-nix/shader-cache`.

## What the tests do not cover

A test on the headless backend says nothing about the kernel driver, a real panel, a touchpad, suspend or a portal. The
[release checklist](release-checklist.md) has these steps, for real hardware. `make bench` and `make bench ARGS=--effects`
[measure performance](performance.md); they are reports, not gates.

## Docs checks

`make docs-check` is part of `make quick`:

- `check-docs.py`: each link and heading exists, and [the index](README.md) lists every page.
- `gen-reference.py --check`: the code and the docs name the same commands, flags, Lua functions and settings, with the same
  defaults. `ninja -C build-nix reference` regenerates `contrib/reference-config.lua` and `nix/config.json`.
- `check-removed.sh`: no name of a [removed feature](removed.md) is left.

## CI

CI runs the make targets in the Nix shell, so a green local run means a green CI run. The contracts need `/dev/udmabuf`, where
wlroots puts the images when there is no GPU. The jobs run on GitHub's hosted runners, which have 4 CPUs, so the long suites are
split: one job runs `make test-contract SLICE=1/6 TEST_TIME=3` with `MESON_TESTTHREADS=8`. The runners have no Nix. They mount the
development shell as an image from the cache ([ci-shell.sh](../scripts/ci-shell.sh)). Only main writes a cache that other runs read.

**Merge gate** (`ci-passed`), on each pull request: `make check`. clang-tidy reads the changed files, and only the contracts that the
change touches run. [`test/touches`](../test/touches) decides which: a row has a path and its tests, and the first row that matches a
file applies. A file without a matching row runs all contracts. The run prints each file with its row. After a change to
`test/touches`, `python3 scripts/pick-tests.py build-nix --check` reports a wrong name in it.

**Revert gate**, on each commit to main and to a `release/*` branch, one commit after another: all contracts, all random walks, the
sanitizers, the analyzer on all files, the release build and `make nix-check`. A failed test runs once more, alone.

| Second run | Result |
|---|---|
| Green | The test is flaky. The merge stays on main, and the issue `flaky: NAME` counts the failure. |
| Red | CI reverts the merge with `revert(scope): title (#N)` and says so in the pull request. The revert gets the check `ci-passed` without a test, because `main` takes no commit without it. The branch of the pull request stays: the work continues in a new pull request. |

CI reverts nothing when main was already red before the merge, when a later merge changed the same lines, when the red commit is
itself such a revert, or when a runner broke. The first line of the `verdict` job says which case applied: `green`, `flaky`,
`a test broke` or `the runner broke`. GitHub does not let a job push a change to `.github/workflows`, so a person reverts such a
merge.

The nightly run is all of `make check-full` in parallel jobs, `make nix-check`, and a build against the newest wlroots. `ci_gates`
fails when a target of `make check-full`, or a slice of one, is in no job. A release tag starts the same run, and creates the
release page when the run is green ([checklist](release-checklist.md#publish)).
