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
| Contract (headless IPC and protocol) | `make test-contract` | software renderer, no display | 20 s | blocked (shale-bf9.17: no udmabuf on hosted runners) |
| Merge gate: quick, lint, unit | `make check` | none | about 30 s | pre-push hook |
| Everything above, plus contract, analyzer, sanitizers | `make check-full` | as contract | about 3 min | no |
| Sanitizers (ASan, UBSan, unit) | `make sanitize` | none | 1 min | yes |
| Render (blur pixel tests) | `make test-render` | working GLES render device | 1 min | no |
| Manual hardware pass | see [release checklist](release-checklist.md) | real TTY, DRM, input | hours | no |

Contracts run with `WLR_RENDERER_FORCE_SOFTWARE=1`; set it to 0 to use the GPU.
A test that cannot run exits 77 and meson reports SKIP with a printed reason.
`wayland_legacy-drm` prints `SKIP: no usable DRM render node` in that case.
Run one test with `meson test -C build shale:<name> --print-errorlogs`.

Every file in `test/` has a class: registered in `test/meson.build`, helper, or
manual (benchmarks and TTY tools run by hand: `phase2_*`,
`perf_*`, `performance_*`, `memory_baseline.sh`, `baseline_sample.sh`,
`phase4_*`, `paint_workflow.py`). `test/inventory.sh` prints the classes and
fails on a file with none; it runs as the `inventory` unit test.
`make run ARGS="--timeout SECONDS"` starts a real session that ends by itself.

## Pure logic and unit tests

```sh
meson compile -C build
meson test -C build --suite shale:unit --print-errorlogs
```

The current unit targets in `test/meson.build` are `parser`, `selector`, `tree`,
`animation`, `overview_layout`, `bindings`, `child` and `lua_config`, plus
`session_lock` when Wayland client support is available. They link the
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

- `contract`, the shared-session subject fragments;
- `contract_multimonitor`, `contract_three_monitor`;
- `contract_restart_cleanup`, `contract_floating_close`, `exit_check_contract`;
- `screencopy_smoke`, `ext_image_copy_smoke`, `security_context_smoke`;
- `session_lock_contract`, a two-output real lock-protocol/capture regression;
- `layer_popup_parent`, `layer_shell_smoke`, `cli_contract`.

Every registered contract script that starts `shale` ends with
`shale_stop_and_check` (`test/contract/lib.sh`). It sends `shalec wm -q`, waits
a bounded time (`SHALE_EXIT_TIMEOUT`, default 10 s) and fails on a timeout, a
death by signal or a non-zero exit status, then prints the last 50 log lines.
`exit_check_contract` proves this with `test/fixtures/exit_fixture.sh`, which
aborts or hangs after a real shale exits.

The lock unit models presentation events without rendering. The lock contract
asserts pixels, locker crash/recovery, capture revocation, output configuration
and locked shutdown. See dated lock evidence
for its limits. Software GLES can be enabled with
`WLR_RENDERER_FORCE_SOFTWARE=1` in a provisioned environment; the sandbox may
deny device access or local Wayland peer credentials. This is still the SceneFX
GLES renderer, and does not substitute for DRM or physical-input acceptance.

When XCB is available, `contract_xwayland` is registered; it also needs a usable
Xwayland executable/runtime. The contract framing fragment invokes Python 3.
Test binaries are supplied through `SHALE_BIN`, `SHALEC_BIN` and the relevant
client environment variables by Meson.

The main contract sources the fragments in `test/contract/` in a deliberate
order. Each fragment shares shell globals and accumulated state. Workspace-group
checks follow ordinary subjects; hard restart runs last. A failure in this
parent suite does not imply that all fragments failed, but also cannot certify
the whole suite as passing.

Current scripts primarily assert IPC replies; TD-10 requires asserting the
compositor's own clean exit. Do not infer teardown correctness from `wm -q`
success alone.

## Manual helpers

The RSS, memory, perf, TTY and Xephyr scripts under `test/` are opt-in helpers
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
bash scripts/check-ipc-verb-coverage.sh
bash scripts/check-user-surface-coverage.sh
python3 scripts/check-docs.py
```

The first two check documented names and parser literals. The docs check
verifies that every relative link in `README.md`, `CONTRIBUTING.md`, `AGENTS.md`
and `docs/` resolves. None proves behavior or semantic correctness.

`make check` runs `clang-format --dry-run --Werror` and `make lint`
(clang-tidy, zero warnings) on the C sources, and `bash -n` on the shell
scripts. Use ShellCheck when it is available. Formatting and
lint results must be recorded honestly when tools are missing.

## CI and hardware

CI runs three jobs on the host toolchain (`DEV=`): `make quick lint analyze
test-unit`, `make test-contract` and `make sanitize`. The contract job cannot run
on hosted runners yet: their kernel has no `udmabuf` (shale-bf9.17).

The software renderer needs `/dev/udmabuf`. Where your user cannot open it (the dev
VMs: `root:kvm` 0660), `make test-contract-container` runs the same `meson test` in a
docker container that gets the device, the host `/nix` and the dev shell environment.
`ARGS=` takes test names or `meson test` options, for example
`make test-contract-container ARGS=wayland_virtual-pointer`.

Real lock clients, physical input, monitor identities/reconnect, VT resume,
portal/PipeWire/OBS/DMA-BUF, effect fidelity and full-workday soak are tracked in
the single hardware matrix in the project roadmap (`docs/roadmap.md`). NVIDIA was explicitly
re-scoped to a stable-release gate; do not revive a contradictory per-phase
hardware requirement from an old methodology page.

## Wayland implementation verification — 2026-10-14

The all-58 pass registers 17 unit and 62 contract tests; all 79 pass. Completion evidence records the exact command, source/test hashes and dependency identities. The [protocol catalogue](wayland-protocols.md) maps every entry to its code, protocol-specific log and commits, with remaining acceptance separated from executed checks. The suite includes actual clients and composed captures, synthetic tablet/lease tests and a render-node DRM timeline test; it does not provide physical KMS, NVIDIA, tablet/touchpad, VR or portal/PipeWire acceptance.
