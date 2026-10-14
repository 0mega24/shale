> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../../MASTER.md). Original location: `docs/archive/phase5-design-v1.md`. Claims below are preserved history.

# Phase 5 design notes

This records the starting decisions for Phase 5 before replacing the current
single-monitor/single-desktop stand-ins.

## Memory baseline

Use `test/memory_baseline.sh` before and after large Phase 5 state changes.
Compare PSS and private memory first; raw RSS includes shared renderer and
driver mappings.

Current baseline on this host is recorded in `docs/phase-audit.md`.

## Monitor and desktop graph

Follow bspwm's ownership model while adapting lifetime to wlroots:

- `shale_monitor` owns an ordered desktop list and a focused desktop pointer.
- `shale_desktop` owns its BSP root and focused node.
- `shale_server` owns the ordered monitor list and focused monitor pointer.
- Commands should resolve to coordinates: monitor, desktop, node.
- The current `server->monitor` and `server->desktop` fields are Phase 3
  stand-ins; Phase 5 should migrate call sites toward focused monitor and
  focused desktop helpers before adding command behavior.

bspwm reference points:

- `monitor_t`: `desk`, `desk_head`, `desk_tail`, `prev`, `next`, `rectangle`.
- `desktop_t`: `root`, `focus`, `prev`, `next`, `layout`.
- `coordinates_t`: monitor, desktop, node.
- Monitors are ordered by rectangle; desktops are ordered per monitor.

Shale-specific differences:

- A wlroots `wlr_output` can disappear independently of the logical
  monitor/desktop state. `shale_output` remains the physical output wrapper;
  `shale_monitor` is the logical workspace owner attached to an output while
  that output is present.
- Hot-plug policy must decide where desktops move when an output disappears
  before removing any monitor state.
- Scratchpad windows stay outside the BSP tree; Phase 5 adds rule capture and
  promotion into the focused desktop, not a bspwm-style scratch node flag.

## External output configuration

`arandr` is X11/XRandR-specific and is not a Wayland solution for Shale.

Phase 5 should support two paths:

- Direct IPC: `shalec monitor --mode`, `--scale`, and `--pos` for explicit
  manual configuration and test scripts.
- Wayland ecosystem integration: implement `wlr-output-management` so tools
  such as `kanshi` and `wdisplays` can configure monitor position, mode,
  scale, and enable/disable state.

Until `wlr-output-management` exists, second-monitor setup is expected to use
the direct `shalec monitor` commands.
