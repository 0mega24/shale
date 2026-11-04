# Live checks after loading the rebuilt compositor

November 4, 2026. [Raw measurements](performance-live-recheck.json).

The running compositor matches the rebuilt binary (SHA-256 `ef87a27b4a26e19bb5559319ab46b6a5b76a5a282dcea9f6d1e15bb9f36855d0`). The redundant foreign-toplevel notification flood is gone. Shale also stops rendering in the live session when client updates stop.

## Uninstrumented samples

Three six-second samples recorded Shale render-engine busy time of 33.69%, 30.27%, and 31.24%. Ghostty recorded 11.50%, 11.44%, and 12.13%; Quickshell recorded 0.57%, 0.60%, and 0.60%. The visible window was a near-fullscreen tiled Ghostty terminal, and no shell panel or launcher was open. This workload differs from the earlier capture, so these values do not establish a before/after regression.

## Surface trace

A separate 6.012-second debugger trace observed:

- 62 title-setter calls, none repeating an unchanged title; no app-ID-setter calls.
- 218 Ghostty commits, each with full 1908 × 1150 buffer damage at the surface-commit listener.
- 137 bar commits, each with full 1920 × 38 buffer damage.
- Three commits each from wallpaper, shadow, spacer, and edge surfaces.
- 356 output frame-handler calls and 303 scene build-state entries.

The full terminal damage is present before Shale's per-window content-effects listener. It does not prove that all terminal pixels visually changed. At scene build-state entry, 107 damage regions covered all 2,304,000 output pixels, 106 covered 2,194,200 pixels, 48 covered 2,267,160 pixels, and 42 covered the 72,960-pixel bar. These are incoming damage-ring regions, not final GPU fragment counts. Debugger stops perturb timing.

## Controlled live attribution

The GUI processes were paused briefly using SIGSTOP and always resumed using SIGCONT in `finally` blocks. Shale and programs inside the terminal were left running. Each sample lasted six seconds after a 0.75-second settling interval.

| Condition | Shale render-engine busy | Ghostty render-engine busy | Quickshell render-engine busy | Shale frame-handler calls |
|---|---:|---:|---:|---:|
| Before pause | 29.96% | 11.40% | 0.56% | 385 |
| Ghostty GUI paused | 3.44% | 0% | 0.36% | 98 |
| Ghostty resumed | 31.15% | 11.92% | 0.58% | 384 |
| Ghostty and Quickshell GUIs paused | **0%** | 0% | 0% | **0** |

Both GUIs were confirmed resumed after the checks. The dominant source of activity in this session is terminal updates. A smaller contribution remains with Quickshell active. Pausing both clients demonstrates that Shale does not independently keep rendering this static desktop.

This establishes that the notification flood is fixed and that the running compositor can stop rendering. It does not establish hardware power consumption, the cost of an ordinarily quiet terminal, or that full-buffer update costs are acceptable. Further work should address terminal update frequency/damage, compositor damage amplification, and shell redraw frequency. Individual shell widgets were not isolated in this check.
