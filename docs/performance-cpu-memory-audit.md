# CPU, allocation and logging audit

This follow-up found avoidable hot-path work beyond blur computation. Changes use upstream wlroots/SceneFX APIs and leave the running desktop untouched.

## Fixed

| Finding | Change |
|---|---|
| FIFO/timing surfaces allocated a `pacing_commit` for every commit, including ordinary commits after protocol-object destruction | Record only commits carrying a barrier or timestamp |
| The pacing applied handler scheduled a 1 ms timer after every commit, even with an empty queue; output latch also woke an empty queue | Wake only after tracked state changes when queued work remains |
| Sync tracking scanned the full tracked-buffer list for each scene buffer, once per output frame | Look up an owner-specific addon on the scene node; clean it up with the node or owner |
| Every IPC event built an allocated desktop report even without report subscribers; JSON was rebuilt per subscriber | Build reports only on demand and serialize each event once per requested format |
| Every rendered frame scheduled a workspace reconciliation idle callback | Reconcile on existing IPC/protocol state changes and explicitly schedule native urgency transitions; avoid repeated urgency border updates when the flag is unchanged |
| IME popup positioning searched the scene for a focused surface with no popups present | Return immediately for an empty popup list |
| Startup always enabled Shale and wlroots debug logs; periodic commit statistics logged at info level | Info/warnings/errors by default; `shale -d` enables debug logs and periodic commit diagnostics. IPC performance counters are unchanged |

These remove specific allocations, scans and wakeups. No aggregate CPU-percentage reduction is claimed without a matched workload on the new running session.

## Measurements and checks

The live session still used the older executable at capture time. A five-second log-growth sample added only **170 bytes / two lines** (one info and one debug). Active log spam was not the dominant problem in that sample. The default-debug policy did nevertheless allow verbose renderer output and synchronous file flushing during busier workflows.

A five-second CPU profile captured 68 hardware-cycle samples across the hybrid CPU's core/atom events, with no lost samples. Stacks included Mesa/SceneFX rendering and blur, texture import, DRM commits, and DRM timeline waiter setup/teardown. The sample is too small for precise function percentages or a claim of a runaway CPU loop. The raw temporary profile was removed after inspection.

[Memory/log measurements](performance-churn-results.json) came from `test/performance_churn.py`, running isolated headless GPU instances with blur enabled and animations disabled. After 20 map/unmap warm-up cycles, a further 100 cycles left RSS at **91,932 KiB throughout**, with **zero RSS growth** and private dirty memory fixed at **16,872 KiB**. PSS changed with shared-memory accounting. This is evidence for this lifecycle workload, not proof that every path is leak-free.

Default logging produced **17 info lines and zero debug lines** over startup, warm-up and 100 cycles. A separate `-d` run produced 17 info and 461 debug lines over startup, warm-up and five further cycles, confirming diagnostic output is still available. The runs have different cycle counts; these are not per-cycle log-rate or CPU benchmarks.

The new IPC unit test uses a linker-wrapped Shale string allocator and real socket pairs. It verifies zero string allocations without subscribers, one JSON serialization shared by two JSON subscribers alongside two terse subscribers, and correct on-demand report delivery. Sync tests check registration idempotence, owner teardown with live nodes, re-registration, and delayed real-DRM buffer release. Wire-level pacing checks cover genuine FIFO/timestamp constraints and 30 subsequent unconstrained commits after object destruction. Workspace urgency checks cover a native denied-activation path without relying on per-frame reconciliation.

Reproduce the lifecycle measurement with GPU-device access:

```sh
python3 test/performance_churn.py --build build-release --cycles 100 --warmup 20 --output /path/to/results.json
```

Temporary clients, logs and sockets are isolated and cleaned up by the runner.

## Remaining candidates

- Content transforms still visit the full surface hierarchy for each scene buffer, and a root commit can invoke effects both through root and per-buffer listeners. A lookup/coordinate refactor needs to preserve nested subsurface, viewport, crop, popup and animation behavior.
- GPU release waits allocate a record and register a timeline waiter for each sampled buffer. Profiling saw these paths. Removing them would be incorrect: they prevent clients from overwriting buffers still being read, including snapshot and multi-output consumers. Pooling or safe deduplication needs further measurement and fence-lifetime tests.
- Opacity/CSD reset-and-reapply damage amplification remains unresolved, as do client full-buffer damage reports and shell redraw frequency.
- General window-state, idle-inhibitor and animation scans still run when an output frame is handled. Event-driven conversion needs explicit invalidation coverage; this audit only removed the verified unnecessary workspace and empty-popup work.
- The failed-GPU-waiter fallback retains buffers until shutdown and logs an error. This is intentional safety behavior rather than a normal-path leak, but repeated waiter allocation failures can grow memory; it needs a tested recovery path rather than early buffer release.

Output-commit retries already use exponential backoff and logs at powers of two. Idle/animation timers are one-shot or disarmed when idle. No additional unconditional infinite spin loop was established in the inspected paths.

## Final validation

The optimized-build regression suite passed **98 tests**, with zero failures and zero skips. `git diff --check` passed. The executable is rebuilt on disk; the existing desktop process was neither restarted nor modified.
