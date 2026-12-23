# Testing

This page is the one entry point for tests. Status and open failures are in
`docs/roadmap.md`. Use `make` for every layer (`make help` lists the targets).
It enters `nix develop` when needed; `DEV=` uses the host tools.

| Layer | Command | Needs | Run time | In CI |
|---|---|---|---|---|
| Format, comments, docs and syntax gates | `make quick` | none | seconds | yes (every push) |
| Lint (clang-tidy, Nix, workflows) | `make lint` | a build | 10 s | yes |
| Static analyzer | `make analyze` | a build | 1 min | yes |
| Unit | `make test-unit` | none | 5 s | yes |
| Window model (`src/core`): the unit suite has the named cases and 40,000 random steps; this runs a million steps with sanitizers | `make test-core` | none | about 1 min | no |
| Contract (headless IPC and protocol) | `make test-contract` | software renderer, no display | 12 s | blocked (shale-bf9.17: no udmabuf on hosted runners) |
| Random walk (`test/contract/random_session.py`): one seed; `make test-contract` runs 6 and `make check-full` 40 more with sanitizers | `make test-random SEED=N` | as contract | 5 s | as contract |
| Random clients of the [event stream](stream.md) (`test/contract/stream_clients.py`): they come, stall, break and go; `make test-contract` runs one seed and `make check-full` 7 more with sanitizers | `meson test -C build shale:stream_clients_N` | as contract | 15 s | as contract |
| Unit and contract on the release build, which has wlroots and SceneFX in the binary | `make test-release` (in `check-full`) | as contract | 1 min | nightly |
| Compile of the release build, which `make promote` installs. `-O3` finds warnings that the debug build does not | `make build-release` | none | 25 s from nothing | yes |
| Merge gate: quick, lint, unit | `make check` | none | about 30 s | pre-push hook |
| Everything above, plus analyzer and sanitizers | `make check-full` | as contract | about 3 min | no |
| Sanitizers (ASan, UBSan): the unit suite, and one run of random stream clients that finds what shale does not free at its exit | `make sanitize` | none | 1 min | yes |
| Contracts and the stress suite on the sanitizer build: 40 random walks and 7 runs of random stream clients; fails on any sanitizer report | `make sanitize-contract` (in `check-full`) | as contract | 2 min | no |
| Render (blur pixel tests) | `make test-render` | working GLES render device | 1 min | no |
| Manual hardware pass | see [release checklist](release-checklist.md) | real TTY, DRM, input | hours | no |

Contracts run with `WLR_RENDERER_FORCE_SOFTWARE=1`; set it to 0 to use the GPU.
Each test runs through `test/support/isolate.sh`, with its own `/tmp`, network and X displays, so two
suites can run on one machine at once. It needs user namespaces: without them each test fails. A
build folder under `/tmp` does not work, because the tests do not see it.
A test that cannot run exits 77 and meson reports SKIP with a printed reason.
CI rejects each skip.
Run one test with `meson test -C build shale:<name> --print-errorlogs`.

Meson writes its whole environment to `meson-logs/testlog.txt` and `testlog.json`. The `make`
targets first remove each variable whose name ends in `_TOKEN`, `_PASSWORD`, `_SECRET` or `_KEY`;
a direct `meson test` does not. Unset them yourself before a direct run, and do not share its log.

Every file in `test/` has a class: registered in `test/meson.build`, helper, or
manual (run by hand: `paint_workflow.py`; the benchmark is [`make bench`](performance.md)). `test/tools/inventory.sh` prints the classes and
fails on a file with none; it runs as the `inventory` unit test.
`make run ARGS="--timeout SECONDS"` starts a real session that ends by itself.

## Pure logic and unit tests

```sh
meson compile -C build
meson test -C build --suite shale:unit --print-errorlogs
```

The current unit targets in `test/meson.build` are `parser`, `selector`, `tree`,
`animation`, `overview_layout`, `bindings`, `child` and `lua_config` (animation profiles only). They link the
shared Shale library; most do not require a renderer/session. Declaration/grammar
checks do not prove physical key dispatch, surface rendering or reload atomicity
for every invalid input.

The JSON investigation is review evidence,
not a registered regression suite. TD-05 calls for a direct JSON unit/fuzz target.

## Blur rendering regression

`meson test -C build blur_render --print-errorlogs` renders three tiled
transparent windows with the SceneFX GLES renderer. It compares small updates
and layout changes against a full repaint of the same scene, pixel for pixel.
The reference uses a separate output so full repaints cannot mask incremental
swapchain damage bugs. Coverage includes cursor blinking, overlapping windows,
stacking, blur strengths, cached background blur, output edges, fractional
scaling and rotation. A cursor update must damage less than half the output
(the three-window fixture currently reports 17.8%, versus 100% with whole blur
footprints). This measures final repaint damage, not GPU utilization; backdrop
sampling adds temporary work outside that region.

The partial live-blur patch preserves clean lower-scene sampling per layer,
restores temporary backdrop pixels outside the final damage, clamps pyramid
samples to each active level, and keeps noise interpolation stable across
partial/full repaints.
The same fixture also simulates a full-size terminal with small buffer damage
and independent client/window opacity. It compares composed alpha against a
single equivalent alpha value, requires local commit damage, verifies that
unchanged alpha does not request another frame, and checks that changing window
opacity still repaints correctly.
This test needs a working GLES/render-device environment and skips if the
renderer cannot initialize. The `render` suite also runs `blur_render_large`
at 1920×1080.

The fixture also models a full-screen RGBA shell above a translucent terminal.
It submits whole-buffer damage for changes inside an opaque card without
declaring an opaque region, as Qt Wayland does for a transparent window. Twelve
foreground updates must reuse both live-blur caches without rebuilding them.
Backdrop changes, movement and strength changes must invalidate the cache.
All pixel references explicitly disable blur caching.

`meson test -C build blur_render --test-args '1920 1200 --benchmark' -v`
compares cached and uncached whole-buffer redraws using the process's DRM render
engine counters. It updates both the shell and the terminal backdrop, so it
exercises cache invalidation as well as reuse. On the Iris Xe test machine this
measured 2.11 versus 2.57 GPU ms/frame over 120 updates. This is a controlled
fixture, not a measurement of the running desktop. `shalec query --perf` now includes cumulative
`blur_cache.hits` and `blur_cache.misses` so live reuse can be checked across
samples. Retained blur textures have a 64 MiB budget per output; allocation
failure and mixed wallpaper/live-blur scenes use the uncached path.

## Headless contracts

```sh
meson test -C build --suite shale:contract --print-errorlogs
meson test -C build shale:contract --print-errorlogs
```

The scripts create disposable runtime/config directories and real IPC sockets.
They start wlroots' headless backend with SceneFX's GLES renderer. A headless
backend does not eliminate the FX renderer's DRM/EGL requirements; provision a
working rendering environment. Pixman is not a supported substitute for the
SceneFX scene path. Report renderer setup failures explicitly.

When `wayland-client` is available, Meson registers:

- `parts_monitor`, `parts_ipc`, `parts_workspaces`: the subject fragments of `test/contract/parts/`, one compositor process for each family (families in `test/meson.build`);
- `multimonitor`, `three_monitor`;
- `replug` (`test/contract/replug.py`): four monitors with windows of each kind go and come back. A second session gets the
  same steps of a user and no dock, and at the end of a row both have the same state in the event stream. With a seed the
  steps are random: `replug.py 7 25` is seed 7 with 25 rounds;
- `floating_close`, `exit_check`;
- `commands`: what shale promises a script. A row is commands with their answer, the tree afterwards as a picture
  (`a|(b/c)`), the focus, the place and flags of a window, and the error of a mistake. Names stand for ids;
- `config_lines`, `config_files`, `config_random` (`test/contract/config_file.py`): what shale promises about `init.lua`.
  A row is the files, the exact errors and a picture of all that the config changed. `RANDOM_SEED` gives other files;
- `protocols`: what shale promises a client, one row for each protocol, plus windows, popups and open animations.
  `test/support/wire.py` is the client: it reads the XML of the protocols, so a row is a list of requests and events.
  A protocol error that the row does not name fails it, and at its end each row destroys all its objects;
- `repeat`: a binding that repeats while its key is held, one row for each option and each end. An idle timer of
  shale is the clock, so a late machine changes nothing;
- `capture_hidden`: a captured window goes on when it is hidden, in each way that takes its monitor away;
- `capture`, `security_context`;
- `preview`: a hidden window draws only while the Overview or a recording asks for it;
- `random_session_N` for six seeds, random steps on a live shale with Wayland and X11 windows. A failure prints its
  steps and the command that repeats it. The rules that hold after each step are at the top of the file;
- `lock`: each way in (key, binding, click, touch, pen, swipe, X11 grab, new window, layer, monitor) on the open
  session and in each state of the lock, with a picture of each monitor after it. `test/support/stage.py` moves the
  devices; `test/support/fake_input.c` adds a touch panel, a pen, a touchpad and a mouse, and `test/support/fake_libinput.c` their options;
- `private_PART`: a window with the rule `capture=off` on the monitor and in the picture of each capture protocol.
  `test/support/monitor_memory.c` tells the test where the pixels are that a monitor shows;
- `input_TABLE` for each table of `test/contract/input.py`: what each client gets from the pointer, the keyboard, a
  touch panel, a pen, a touchpad and a drag. A row is a name, the steps and the events. A new case is a new row;
- `layer_shell`, `cli`.

Every registered contract script that starts `shale` ends with
`shale_stop_and_check` (`test/support/lib.sh`). It sends `shalec wm -q`, waits
a bounded time (`SHALE_EXIT_TIMEOUT`, default 10 s) and fails on a timeout, a
death by signal or a non-zero exit status, then prints the last 50 log lines.
`exit_check` proves this with `test/support/exit_fixture.sh`, which
aborts or hangs after a real shale exits.

The shell and the Python sessions set `SHALE_CHECK_MODEL=1`. Shale then runs `shale_model_check` after each
IPC command, and after each turn of the event loop it looks for a change of a
[state record](architecture.md#state-records) that nobody marked. It logs the first broken link or the
changed field, and aborts.

Software GLES can be enabled with
`WLR_RENDERER_FORCE_SOFTWARE=1` in a provisioned environment; the sandbox may
deny device access or local Wayland peer credentials. This is still the SceneFX
GLES renderer, and does not substitute for DRM or physical-input acceptance.

When XCB is available, `xwayland` is registered; it also needs a usable
Xwayland executable/runtime. The contract framing fragment invokes Python 3.
Test binaries are supplied through `SHALE_BIN`, `SHALEC_BIN` and the relevant
client environment variables by Meson.

The main contract sources the fragments in `test/contract/parts/` in a deliberate
order. Each fragment shares shell globals and accumulated state. Workspace
checks follow ordinary subjects. A failure in this
parent suite does not imply that all fragments failed, but also cannot certify
the whole suite as passing.

Current scripts primarily assert IPC replies; TD-10 requires asserting the
compositor's own clean exit. Do not infer teardown correctness from `wm -q`
success alone.

## Manual helpers

The TTY and Wine scripts under `test/` are opt-in helpers
(see the class list above). They can start real sessions and should be run from
the intended TTY/seat. Syntax checking these scripts is not a hardware smoke
pass. Several still offer misleading Pixman options; see TD-24 before choosing
a renderer.

Historical effect/image/Lua smoke names appear in archived records but no longer
exist as current registered tests. Preserve their old evidence without claiming
it validates today's source. A nonblank screenshot proves capture/rendering
happened, not that blur, opacity or geometry is correct. TD-25 calls for targeted
image differentials and intermediate-frame checks.

## Documentation and syntax checks

```sh
make docs-check
```

It runs three scripts. `check-docs.py` verifies that every relative link in
`README.md`, `CONTRIBUTING.md`, `AGENTS.md` and `docs/` resolves.
`gen-reference.py --check` compares the names of IPC subjects, flags, Lua
functions and config keys in the code and the docs, both ways. `check-removed.sh`
looks for names of [removed features](removed.md). None proves behavior.

`make check` runs `clang-format --dry-run --Werror` and `make lint`
(clang-tidy, zero warnings) on the C sources, and `bash -n` on the shell
scripts. Use ShellCheck when it is available. Formatting and
lint results must be recorded honestly when tools are missing.

## CI and hardware

CI runs three jobs on the host toolchain (`DEV=`): `make quick lint analyze
test-unit`, `make test-contract` and `make sanitize`. The contract job cannot run
on hosted runners yet: their kernel has no `udmabuf` (shale-bf9.17).

Real lock clients, physical input, monitor identities/reconnect, VT resume,
portal/PipeWire/OBS/DMA-BUF, effect fidelity and full-workday soak are tracked in
the single hardware matrix in the project roadmap (`docs/roadmap.md`). NVIDIA was explicitly
re-scoped to a stable-release gate; do not revive a contradictory per-phase
hardware requirement from an old methodology page.

## Wayland implementation verification — 2026-10-14

The all-58 pass registers 17 unit and 62 contract tests; all 79 pass. Completion evidence records the exact command, source/test hashes and dependency identities. The [protocol catalogue](wayland-protocols.md) lists the state of every entry; remaining acceptance is separate from executed checks. The suite includes actual clients and composed captures, synthetic tablet/lease tests and a render-node DRM timeline test; it does not provide physical KMS, NVIDIA, tablet/touchpad, VR or portal/PipeWire acceptance.

## Timing baseline — 2026-12-08

A 32-core dev machine, `make test`. Unit: 30 tests, 5.0 s wall, 8.7 s summed. Contract: 96 tests, 23.7 s wall, 176.6 s summed. Wall time runs from the first start to the last end of the suite. Two tests report SKIP.

| Test | Seconds |
|---|---|
| contract - shale:screenshot | 20.8 |
| contract - shale:x11_overlay_menu | 10.5 |
| contract - shale:x11_overlay | 10.4 |
| contract - shale:x11_tool | 7.1 |
| contract - shale:wayland_content-crop | 3.7 |
| contract - shale:exit_check | 3.6 |
| contract - shale:parts_monitor | 3.3 |
| contract - shale:wayland_transient-animated | 3.3 |

Command (reads names and durations only): `python3 -c 'import json;rows=sorted((json.loads(l) for l in open("build-nix/meson-logs/testlog.json") if l.strip()),key=lambda r:-r["duration"]);print("\n".join("| %s | %.1f |"%(r["name"],r["duration"]) for r in rows[:10]))'`
