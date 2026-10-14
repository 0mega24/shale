> Reference only. Current scope, implementation status, debt, and gates are maintained in [MASTER.md](../MASTER.md).

# Numeric Baseline Protocol (sway / swayfx / bspwm+picom / shale)

Measurement method for TD-13 in [MASTER.md](../MASTER.md). Defines one fixed
workload and one fixed set of metrics so the four systems produce numbers
that are actually comparable, run on the same machine (Iris Xe GPU).

This protocol has to be *run*, by hand, on real hardware for each of the
four targets -- it cannot be executed from a sandboxed/headless dev shell
(no DRM/logind seat, no GPU). Tools referenced here (`test/perf_capture_release.sh`,
`test/baseline_sample.sh`) exist and were smoke-checked (`sh -n`) but their
actual output has not been captured yet; that capture is still open.

## Workload (identical steps, all four systems)

1. Boot straight to the compositor (or `startx`/exec into bspwm for the X11
   leg), no other windows open. Let it sit idle 60s before sampling
   "idle" numbers -- covers any first-frame/backdrop-cache warmup cost.
2. Open 4 terminal windows (`alacritty` or whatever's already the daily
   driver), tile them.
3. Toggle blur on all 4 (skip for sway, which has no blur).
4. Move focus between all 4 with the keyboard 10 times.
5. Open and close one floating window 5 times.
6. Launch `rofi` (or the system's launcher), dismiss it, 3 times.
7. Take one screenshot (`grim` on Wayland targets, `maim`/`scrot` on
   bspwm+picom).
8. Close all windows, return to idle, wait 60s.

## Metrics to capture per system

- **Idle CPU%**: `test/baseline_sample.sh <system>-idle <proc> 60 2` during
  step 1's wait and step 8's wait.
- **Active CPU%**: same script, `<system>-active`, running continuously
  through steps 2-7.
- **Steady-state RSS**: the `rss_kb` column from the idle-phase CSV
  (`baseline_sample.sh` reports avg/max already).
- **GPU busy%**: `intel_gpu_top -J -s 1000 > gpu-<system>.jsonl` running
  for the whole session in parallel; idle-phase busy% should be
  ~0 (damage-based rendering doing no work), active-phase is the number
  that matters for comparison.
- **shale only** -- CPU-side frame timing: `shalec query --perf` every few
  seconds (already wired into `test/perf_capture_release.sh`'s
  `perf_status.log`), and optionally a full `perf record -g` capture
  (`test/perf_capture_release.sh --mode perf`) for a call-graph breakdown
  if shale's numbers come out worse than swayfx's.

## Per-system notes

- **sway**: `swaymsg` has no blur/corner-radius, so blur-toggle steps are
  skipped; still run the rest identically. Process name for
  `baseline_sample.sh` is `sway`.
- **swayfx**: process name `sway` (swayfx is a fork, binary usually still
  named `sway` unless built/installed alongside stock sway under a
  different name -- check `which sway` resolves to the swayfx build before
  sampling). Same blur-toggle steps as shale.
- **bspwm+picom**: two processes to sample and add together --
  `baseline_sample.sh bspwm-idle bspwm ...` and
  `baseline_sample.sh picom-idle picom ...`. This is the felt/subjective
  bar per `.wiki/archive/docs/perf-plan-2026-07-29.md`, not an apples-to-apples
  architectural comparison (X11 vs Wayland, separate compositor process) --
  record it anyway since it's what the user's regression report is
  measuring against.
- **shale**: use `test/perf_capture_release.sh --mode none` for the plain
  CPU/RSS/GPU baseline run (no profiler overhead skewing the numbers),
  and a separate `--mode perf` run afterward if shale's baseline run comes
  out worse than swayfx's and a call-graph is needed to find out why.
  Always the `build-release` tree (`-O2 -g`), never `build/` -- see
  "Build configuration" in `.wiki/archive/docs/perf-plan-2026-07-29.md` for why the debug
  tree isn't comparable to the others' release builds.

## Recording results

Store raw CSV/JSONL in `.wiki/evidence/<date>/` for small sanitized captures, or
in a documented external artifact directory for larger runs. Record the four
systems' idle/active CPU, RSS/PSS, GPU utilization and frame timing with workload,
build/driver identity and limitations in TD-13 of [MASTER.md](../MASTER.md).
Do not update the archived perf plan as a parallel ledger.
