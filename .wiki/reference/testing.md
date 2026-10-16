# Testing reference

[MASTER.md](../MASTER.md) records results, open failures and required gates. This
page describes the current harness. Use `meson test -C build --list` to inventory
an actual configured build; optional libraries change registration.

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

The [JSON investigation](../evidence/json-parser-probe.c) is review evidence,
not a registered regression suite. TD-05 calls for a direct JSON unit/fuzz target.

## Blur rendering regression

`meson test -C build blur_render --print-errorlogs` renders three tiled
transparent windows with the SceneFX GLES renderer. It compares small updates
and layout changes against a full repaint of the same scene, pixel for pixel.
This test needs a working GLES/render-device environment and skips if the
renderer cannot initialize. It is registered in the `render` suite.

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
- `contract_restart_cleanup`, `contract_floating_close`;
- `screencopy_smoke`, `ext_image_copy_smoke`, `security_context_smoke`;
- `session_lock_contract`, a two-output real lock-protocol/capture regression.

The lock unit models presentation events without rendering. The lock contract
asserts pixels, locker crash/recovery, capture revocation, output configuration
and locked shutdown. See [dated lock evidence](../evidence/session-lock-fix-2026-10-05.md)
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

## Manual helpers and unregistered sources

`test/layer_shell_smoke.sh` and `test/layer_shell_client.c` exist but are not
registered/built by current `test/meson.build`. They need an explicit registration
or documented standalone build procedure before claiming automated coverage.

The RSS, memory, perf, TTY and Xephyr scripts under `test/` are opt-in helpers.
The debug/release daily-drive variants and `scripts/clean_launch.sh` can start
real sessions and should be run from the intended TTY/seat. Syntax checking
these scripts is not a hardware smoke pass. Several still offer misleading
Pixman options; see TD-24 before choosing a renderer.

Historical effect/image/Lua smoke names appear in archived records but no longer
exist as current registered tests. Preserve their old evidence without claiming
it validates today's source. A nonblank screenshot proves capture/rendering
happened, not that blur, opacity or geometry is correct. TD-25 calls for targeted
image differentials and intermediate-frame checks.

## Documentation and syntax checks

```sh
bash scripts/check-ipc-verb-coverage.sh
bash scripts/check-user-surface-coverage.sh
python3 scripts/check-wiki.py
```

The first two check documented names/parser literals. The wiki check validates
active local Markdown targets, archival notices/provenance, and absence of old
planning locations. None proves behavior or semantic correctness. The wiki check
also verifies upstream research links when the optional sibling `sources/` tree
is present; that tree is not part of a standalone Shale checkout.

Use `clang-format --dry-run --Werror` with the CI file set for C formatting,
`sh -n`/`bash -n` for shell syntax, and ShellCheck when available. Formatting and
lint results must be recorded honestly when tools are missing.

## CI and hardware

The existing workflow builds, formats, runs units and checks IPC verb presence
on normal pushes/PRs; contracts currently run on manual dispatch. The wiki
migration adds the reference/wikilink gates. Automatic renderer-capable contract
CI remains TD-11.

Real lock clients, physical input, monitor identities/reconnect, VT resume,
portal/PipeWire/OBS/DMA-BUF, effect fidelity and full-workday soak are tracked in
the single hardware matrix in [MASTER.md](../MASTER.md). NVIDIA was explicitly
re-scoped to a stable-release gate; do not revive a contradictory per-phase
hardware requirement from an old methodology page.

## Wayland implementation verification — 2026-10-14

The all-58 pass registers 17 unit and 62 contract tests; all 79 pass. [Completion evidence](../evidence/wayland/completion.txt) records the exact command, source/test hashes and dependency identities. The [protocol catalogue](wayland-protocols.md) maps every entry to its code, protocol-specific log and commits, with remaining acceptance separated from executed checks. The suite includes actual clients and composed captures, synthetic tablet/lease tests and a render-node DRM timeline test; it does not provide physical KMS, NVIDIA, tablet/touchpad, VR or portal/PipeWire acceptance.
