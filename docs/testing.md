# Testing methodology

Shale is a compositor: most of its surface area is either pure logic (the
BSP tree, the IPC parser) that unit-tests cleanly, or rendering/input
behavior that only means something when a real (or headless) Wayland
session is running. This document splits testing into four layers and maps
each layer to the phases in `docs/roadmap.md`.

## Layer 1 — unit tests

Scope: anything that doesn't need a compositor session to exercise —
`tree.c` operations, the IPC argument parser, selector resolution, config
key/value parsing, rule pattern matching.

- Run via `meson test`, one test binary per module (`test_tree`,
  `test_parser`, `test_selector`, and, once rule matching exists,
  `test_rule`). `test_bindings` and `test_lua_config` (Phase 4 Stage 4a)
  are also Layer 1 tests.
- No live compositor session in this layer; pure tree/parser code should be
  structured so it doesn't require a live `wl_display` to construct a tree
  and run operations on it. Some test binaries still link the shared shale
  library and therefore transitively link wlroots.
- Every tree operation in `docs/ipc.md`'s `node` table (rotate, flip/mirror,
  circulate, balance, equalize, presel) gets a direct unit test
  before Phase 2 is considered done.
- The IPC parser is tested against the full `docs/ipc.md` grammar,
  including malformed input (missing args, unknown subject/verb, bad
  selector syntax) to confirm it returns `status = 1` rather than crashing.

Runs on every commit, part of CI, expected to take seconds.

## Layer 2 — headless compositor integration tests

Scope: anything that needs a real event loop and scene graph, but not a
real display or hardware GPU — IPC round-trips, tree-to-scene wiring, multi-output
behavior, hotkey dispatch.

- Driven by wlroots' headless backend (`WLR_BACKENDS=headless`) plus
  SceneFX's GLES renderer (`WLR_RENDERER=gles2`). On CI this requires Mesa
  llvmpipe or another software EGL/GLES path; wlroots' Pixman renderer is not
  valid for the SceneFX 0.5 scene path.
- A test harness starts `shale` headless with N virtual outputs, connects
  to `$XDG_RUNTIME_DIR/shale-socket` as a real `shalec`-shaped client, and
  drives it purely over IPC — this doubles as the IPC contract test for
  `docs/ipc.md`: every subject/verb pair in that document gets a scripted
  round-trip (send request, assert response status and payload shape).
  A wlroots headless client library (or a minimal hand-rolled xdg-shell
  client) provides the virtual windows the tree operates on.
- `subscribe` is tested by opening a second connection, driving a state
  change over the first, and asserting the expected event line (both
  terse and `--json` modes) arrives on the second within a timeout.
- Hot-plug (Phase 5) is tested by adding/removing headless outputs at
  runtime and asserting the desktop rings and `query -M` output update
  correctly.
- N virtual outputs: `wlr_backend_autocreate`'s headless default only ever
  creates one output, and there's no confirmed wlroots-side env var for more
  in the pinned wlroots 0.20 version, so `shale` itself reads
  `SHALE_HEADLESS_EXTRA_OUTPUTS=<N>` at startup and calls
  `wlr_headless_add_output` that many extra times (`src/main.c`) -- set it
  before launching `$SHALE_BIN` in a contract script to get a real
  multi-monitor compositor to drive over IPC. `shale:contract` keeps the
  default single-output contract surface; `shale:contract_multimonitor`
  uses this env var for focused Phase 5 monitor and node-transfer coverage.
  No effect on non-headless backends.

Runs on every commit, part of CI, expected to take under a minute.

### Memory baseline

Before adding long-lived Phase 5 state, capture a headless compositor memory
baseline with:

```
test/memory_baseline.sh --renderer gles2
```

Compare PSS first. RSS includes shared renderer and driver mappings, so a
GLES run can look large even when Shale's private heap is small. For v2,
GLES/llvmpipe is the software-rendered baseline because SceneFX owns the
render pass.

## Layer 3 — render & effects verification

Scope: the Phase 6 effects pipeline, where correctness is partly visual.

- Damage-tracking verification: v1's shale-owned `damage_runs`/
  `damage_skips` counters are being removed as `query --effects` is
  rewritten around SceneFX-backed state.
- Reference-image diffing: render a fixed scene (known window layout, known
  effect config) via the GLES/llvmpipe path, capture with
  `wlr-screencopy`, and compare against a checked-in reference PNG with a
  perceptual diff threshold. Catches shader regressions without requiring a
  GPU in CI. Until Shale implements `wlr-screencopy-v1`, `grim` cannot
  capture from Shale directly; use the nested Xephyr/ImageMagick smoke below
  for local screenshots.
- Headless effects smoke: `shale:effects_gles_smoke` starts the compositor
  with the headless backend and GLES renderer, maps a real xdg-shell client,
  and verifies effective per-window metadata plus the v2 SceneFX-backed
  `query --effects` object. It replaces the old v1 Pixman/counter smoke.
- Headless layer-shell smoke: `shale:layer_shell_smoke` maps a real
  layer-shell top panel with an exclusive zone, maps a real xdg-shell client,
  and verifies the managed desktop uses and then restores the reserved area.
  It also repeats the check on a two-output headless compositor to make sure
  the exclusive zone applies to the intended output only.
- Nested visual smoke:
  `meson test -C build shale:effects_visual_xephyr_smoke` starts Shale inside
  a disposable Xephyr display with the GLES renderer, maps a real
  `alacritty` Wayland client, captures the Xephyr window with ImageMagick
  `import`, and rejects empty screenshots. Set `SHALE_VISUAL_KEEP=1` when
  running the script directly to keep the captured PNG for inspection. The
  test skips when no outer X display or screenshot tooling is available.
- GPU-specific passes (dual-kawase blur, SDF corners on GLES2/Vulkan) are
  re-verified manually on real hardware per the hardware matrix below,
  since CI runs only the headless software EGL/GLES path.
- Frame-timing sanity: a scripted session (open/tile/close N windows with
  every effect enabled) should hold a target frame budget on reference
  hardware; regressions here are a manual bisection, not an automated gate,
  until there's a stable enough baseline to assert against.

Runs on every commit for the software-fallback diff; GPU passes are
verified manually before each phase's exit criteria are signed off.

## Layer 4 — manual QA

Scope: everything that only shows up with real input devices, real
monitors, and real driver behavior — this is where `docs/roadmap.md`'s
per-phase exit criteria actually get checked off.

### Hardware matrix

Every phase from Phase 1 onward gets exercised on:

| Environment | Why it's in the matrix |
|---|---|
| Nested inside sway/gnome | fastest iteration loop, catches logic bugs early |
| Bare DRM/TTY, Mesa (Intel/AMD) | the common-case target, most users land here |
| Bare DRM/TTY, NVIDIA proprietary | wlroots' least-tested path; blur passes are the likeliest thing to hit driver quirks, so this is a Phase 1 checkbox, not a Phase 8 discovery |
| Multi-monitor (3+ outputs) | desktop-ring-per-monitor and hot-plug logic (Phase 5) |

### Per-phase manual checklist

Before a phase in `docs/roadmap.md` is marked done, walk its exit-criteria
list by hand on at least the nested and bare-DRM/Mesa environments, and on
NVIDIA proprietary from Phase 1 onward. Record any driver-specific
workaround directly in the source file it affects, not in this document.

### Daily-drive soak

Starting at Phase 4's first daily-drive milestone, every subsequent phase
adds a soak requirement: run shale as the actual login session for at least
one full working day before considering the phase's manual QA complete.
This is the cheapest way to catch state leaks, focus-history bugs, and
memory growth that scripted tests don't reach.

For Phase 4's real `init.lua` soak, run `test/phase4_bspc_path.sh` first
and prepend the printed wrapper directory to the `PATH` inherited by
`shale`. If `init.lua` binds shell out to `bspc`, a shell alias is not
inherited by `sh -c` hotkey execution, so `bspc` must be a real wrapper or
symlink that resolves to `shalec` on `$PATH`.

For a real-TTY Phase 4 launch, use `test/phase4_tty_daily_drive.sh`. It
builds the current tree, creates the `bspc` wrapper, applies the minimal
Phase 4-safe config from `test/phase4_daily_startup.sh` (binds are set
live over IPC by that script; `~/.config/shale/init.lua`, if present, is
also loaded by `shale` itself at startup), installs emergency quit
bindings, and runs under a timeout by default. Keep SSH or another
already-open terminal available
for `shalec wm -q`; do not rely on switching VTs after launch on machines
where Ctrl+Alt+Fn is known not to work under the DRM session.
The startup also installs a direct `Super+Alt+Return` fallback for
`scratchpad toggle`; the default scratchpad command uses app id
`shale-scratch`, which is the app id Shale's Phase 4 scratchpad capture
recognizes.

## CI

- The initial CI target is GitHub Actions. The default `ci` workflow uses an
  Arch container with the distro `wlroots0.20` package when available, with
  `subprojects/wlroots.wrap` providing the pinned wlroots 0.20.0 fallback
  for local and CI environments that do not ship that pkg-config dependency.
- Every push and pull request runs `meson setup`, `meson compile`, and the
  parser/selector/tree/bindings/lua_config tests. This is the unprivileged
  Phase 0 CI skeleton.
- `shale:contract` is present as a manual `workflow_dispatch` job because it
  creates a real headless Wayland compositor socket. It should be promoted to
  a default PR gate only after the chosen runner is known to allow that
  socket setup reliably.
- The eventual CI matrix should build shale against the pinned wlroots
  version from `meson.build` on the oldest and newest distro images the
  project supports (mirrors sway/wlroots' own CI shape).
- GPU-dependent verification and Layer 4 manual QA are not CI gates — they're
  phase-exit gates, tracked against `docs/roadmap.md`.
- `docs/ipc.md` is the source of truth for Layer 2's contract tests: any
  change to the command surface in that document should land alongside the
  corresponding contract-test update in the same PR.
