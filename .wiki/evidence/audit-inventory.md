# Audit coverage and reproducibility

Review date: 2026-10-05. Baseline: `4da24f3`. This inventory covers the project-owned tracked repository, including tests, scripts, configuration examples, CI, build definitions and documentation. Generated builds and downloaded subprojects were excluded. Sibling `sources/` repositories are research dependencies, not Shale code to refactor.

## Method and limits

All tracked project source/support files were inventoried and searched for duplication candidates, naming inconsistencies, TODO/FIXME/HACK markers, unsafe conversion/serialization, error handling and unfinished paths. Manual inspection followed ownership and calls across compositor lifecycle, tree/workspaces, input/bindings/idle, Lua configuration, IPC/state, rendering/Overview, capture/security, build/packaging and test harnesses. This is a repository-wide static audit plus selected runtime checks, not a claim that every path was dynamically exercised or every line independently proven correct.

Large modules and shared utilities were compared for repeated implementation. No substantive TODO/FIXME/HACK markers were found; missing work was inferred from source behavior, test registration and reconciled historical plans. Marker absence is not completeness. Current findings and check results appear only in [MASTER.md](../MASTER.md).

Checks: eight unit suites, nine headless contract suites, a targeted main-contract rerun, the two documentation coverage scripts, syntax checks for 44 shell scripts, and the direct JSON probe. No physical GPU/input/hotplug, portal/OBS, sanitizer, clean dependency build or package-install claim is made. Do not archive raw Meson test logs: they contain inherited environment values. Preserve sanitized output and explicit build provenance instead.

## Source and support inventory

122 tracked source/support files at the baseline. Links point to the current locations.

### (root)

- [flake.nix](../../flake.nix)
- [meson.build](../../meson.build)

### .config

- [.config/autostart.lua](../../.config/autostart.lua)
- [.config/config.lua](../../.config/config.lua)
- [.config/idle.lua](../../.config/idle.lua)
- [.config/init.lua](../../.config/init.lua)
- [.config/keybinds.lua](../../.config/keybinds.lua)
- [.config/rules.lua](../../.config/rules.lua)

### .github

- [.github/workflows/ci.yml](../../.github/workflows/ci.yml)

### contrib

- [contrib/user-config/autostart.lua](../../contrib/user-config/autostart.lua)
- [contrib/user-config/config.lua](../../contrib/user-config/config.lua)
- [contrib/user-config/idle.lua](../../contrib/user-config/idle.lua)
- [contrib/user-config/init.lua](../../contrib/user-config/init.lua)
- [contrib/user-config/keybinds.lua](../../contrib/user-config/keybinds.lua)
- [contrib/user-config/monitors.lua](../../contrib/user-config/monitors.lua)
- [contrib/user-config/rules.lua](../../contrib/user-config/rules.lua)

### scripts

- [scripts/check-ipc-verb-coverage.sh](../../scripts/check-ipc-verb-coverage.sh)
- [scripts/check-user-surface-coverage.sh](../../scripts/check-user-surface-coverage.sh)
- [scripts/clean_launch.sh](../../scripts/clean_launch.sh)

### shalec

- [shalec/main.c](../../shalec/main.c)
- [shalec/meson.build](../../shalec/meson.build)

### src

- [src/animation.c](../../src/animation.c)
- [src/animation_profile.c](../../src/animation_profile.c)
- [src/child.c](../../src/child.c)
- [src/config.c](../../src/config.c)
- [src/config_lua.c](../../src/config_lua.c)
- [src/easymotion.c](../../src/easymotion.c)
- [src/fx.c](../../src/fx.c)
- [src/history.c](../../src/history.c)
- [src/idle.c](../../src/idle.c)
- [src/input.c](../../src/input.c)
- [src/ipc.h](../../src/ipc.h)
- [src/ipc/dispatch.c](../../src/ipc/dispatch.c)
- [src/ipc/json_parse.c](../../src/ipc/json_parse.c)
- [src/ipc/json_parse.h](../../src/ipc/json_parse.h)
- [src/ipc/parse.c](../../src/ipc/parse.c)
- [src/ipc/query.c](../../src/ipc/query.c)
- [src/ipc/selector.c](../../src/ipc/selector.c)
- [src/ipc/server.c](../../src/ipc/server.c)
- [src/ipc/state.c](../../src/ipc/state.c)
- [src/ipc/subscribe.c](../../src/ipc/subscribe.c)
- [src/keybind.c](../../src/keybind.c)
- [src/layer.c](../../src/layer.c)
- [src/log.c](../../src/log.c)
- [src/log.h](../../src/log.h)
- [src/main.c](../../src/main.c)
- [src/meson.build](../../src/meson.build)
- [src/monitor.c](../../src/monitor.c)
- [src/monitor_profile.c](../../src/monitor_profile.c)
- [src/output.c](../../src/output.c)
- [src/output_management.c](../../src/output_management.c)
- [src/overview.c](../../src/overview.c)
- [src/overview_layout.c](../../src/overview_layout.c)
- [src/overview_layout.h](../../src/overview_layout.h)
- [src/rule.c](../../src/rule.c)
- [src/scratchpad.c](../../src/scratchpad.c)
- [src/seat.c](../../src/seat.c)
- [src/session_lock.c](../../src/session_lock.c)
- [src/shale.h](../../src/shale.h)
- [src/surface.c](../../src/surface.c)
- [src/tablet.c](../../src/tablet.c)
- [src/touch.c](../../src/touch.c)
- [src/tree.c](../../src/tree.c)
- [src/workspace_group.c](../../src/workspace_group.c)
- [src/xwayland.c](../../src/xwayland.c)

### test

- [test/baseline_sample.sh](../../test/baseline_sample.sh)
- [test/contract/client_kill.sh](../../test/contract/client_kill.sh)
- [test/contract/config.sh](../../test/contract/config.sh)
- [test/contract/desktop.sh](../../test/contract/desktop.sh)
- [test/contract/framing.sh](../../test/contract/framing.sh)
- [test/contract/group.sh](../../test/contract/group.sh)
- [test/contract/lib.sh](../../test/contract/lib.sh)
- [test/contract/monitor.sh](../../test/contract/monitor.sh)
- [test/contract/monitor_hotplug.sh](../../test/contract/monitor_hotplug.sh)
- [test/contract/node.sh](../../test/contract/node.sh)
- [test/contract/overview.sh](../../test/contract/overview.sh)
- [test/contract/query.sh](../../test/contract/query.sh)
- [test/contract/rule.sh](../../test/contract/rule.sh)
- [test/contract/scratchpad.sh](../../test/contract/scratchpad.sh)
- [test/contract/subscribe.sh](../../test/contract/subscribe.sh)
- [test/contract/transient.sh](../../test/contract/transient.sh)
- [test/contract/unknown.sh](../../test/contract/unknown.sh)
- [test/contract/waybar.sh](../../test/contract/waybar.sh)
- [test/contract/wm.sh](../../test/contract/wm.sh)
- [test/contract/wm_restart_hard.sh](../../test/contract/wm_restart_hard.sh)
- [test/contract_floating_close.sh](../../test/contract_floating_close.sh)
- [test/contract_multimonitor.sh](../../test/contract_multimonitor.sh)
- [test/contract_restart_cleanup.sh](../../test/contract_restart_cleanup.sh)
- [test/contract_test.sh](../../test/contract_test.sh)
- [test/contract_three_monitor.sh](../../test/contract_three_monitor.sh)
- [test/contract_xwayland.sh](../../test/contract_xwayland.sh)
- [test/ext_image_copy_client.c](../../test/ext_image_copy_client.c)
- [test/ext_image_copy_smoke.sh](../../test/ext_image_copy_smoke.sh)
- [test/headless_client.c](../../test/headless_client.c)
- [test/layer_shell_client.c](../../test/layer_shell_client.c)
- [test/layer_shell_smoke.sh](../../test/layer_shell_smoke.sh)
- [test/memory_baseline.sh](../../test/memory_baseline.sh)
- [test/meson.build](../../test/meson.build)
- [test/perf_capture_release.sh](../../test/perf_capture_release.sh)
- [test/phase1_three_windows_rss.sh](../../test/phase1_three_windows_rss.sh)
- [test/phase2_open_close_rss.sh](../../test/phase2_open_close_rss.sh)
- [test/phase4_bspc_path.sh](../../test/phase4_bspc_path.sh)
- [test/phase4_daily_startup.sh](../../test/phase4_daily_startup.sh)
- [test/phase4_tty_daily_drive.sh](../../test/phase4_tty_daily_drive.sh)
- [test/phase4_tty_daily_drive_release.sh](../../test/phase4_tty_daily_drive_release.sh)
- [test/phase4_xephyr_smoke.sh](../../test/phase4_xephyr_smoke.sh)
- [test/screencopy_client.c](../../test/screencopy_client.c)
- [test/screencopy_smoke.sh](../../test/screencopy_smoke.sh)
- [test/security_context_client.c](../../test/security_context_client.c)
- [test/security_context_smoke.sh](../../test/security_context_smoke.sh)
- [test/test_animation.c](../../test/test_animation.c)
- [test/test_bindings.c](../../test/test_bindings.c)
- [test/test_child.c](../../test/test_child.c)
- [test/test_lua_config.c](../../test/test_lua_config.c)
- [test/test_overview_layout.c](../../test/test_overview_layout.c)
- [test/test_parser.c](../../test/test_parser.c)
- [test/test_selector.c](../../test/test_selector.c)
- [test/test_tree.c](../../test/test_tree.c)
- [test/tree_geom_check.py](../../test/tree_geom_check.py)
- [test/tty_smoke.sh](../../test/tty_smoke.sh)
- [test/tty_smoke_demo.sh](../../test/tty_smoke_demo.sh)
- [test/x11_client.c](../../test/x11_client.c)

## Original document inventory

All tracked Markdown status, scope, plans, design/API references and research were read and reconciled. Historical originals and prior testing/QA records remain accessible rather than being discarded. The README now points to the master; CONTRIBUTING remains contributor guidance.

- [CONTRIBUTING.md](../../CONTRIBUTING.md)
- [FX_CODE_TRACE.md](../../.wiki/research/FX_CODE_TRACE.md)
- [PROJECT_STATUS.md](../../.wiki/archive/PROJECT_STATUS.md)
- [README.md](../../README.md)
- [RENDERING_FX_IMPLEMENTATION_GUIDE.md](../../.wiki/research/RENDERING_FX_IMPLEMENTATION_GUIDE.md)
- [SCOPE.md](../../.wiki/archive/SCOPE.md)
- [SOURCE_MANIFEST.md](../../.wiki/research/SOURCE_MANIFEST.md)
- [WM_EFFECTS_AND_ANIMATIONS.md](../../.wiki/research/WM_EFFECTS_AND_ANIMATIONS.md)
- [docs/STYLE_GUIDE.md](../../.wiki/reference/STYLE_GUIDE.md)
- [docs/architecture.md](../../.wiki/reference/architecture.md)
- [docs/archive/phase-audit-v1.md](../../.wiki/archive/docs/archive/phase-audit-v1.md)
- [docs/archive/phase5-design-v1.md](../../.wiki/archive/docs/archive/phase5-design-v1.md)
- [docs/audit.md](../../.wiki/archive/docs/audit.md)
- [docs/configuration-and-features.md](../../.wiki/reference/configuration-and-features.md)
- [docs/design-notes.md](../../.wiki/reference/design-notes.md)
- [docs/execution-plan-2026-07-27.md](../../.wiki/archive/docs/execution-plan-2026-07-27.md)
- [docs/ipc.md](../../.wiki/reference/ipc.md)
- [docs/manual-qa.md](../../.wiki/archive/docs/manual-qa.md)
- [docs/overview-spike.md](../../.wiki/archive/docs/overview-spike.md)
- [docs/perf-baseline-protocol.md](../../.wiki/reference/perf-baseline-protocol.md)
- [docs/perf-plan-2026-07-29.md](../../.wiki/archive/docs/perf-plan-2026-07-29.md)
- [docs/phase-audit.md](../../.wiki/archive/docs/phase-audit.md)
- [docs/prd-overview-mission-control.md](../../.wiki/archive/docs/prd-overview-mission-control.md)
- [docs/project-summary-2026-07-26.md](../../.wiki/archive/docs/project-summary-2026-07-26.md)
- [docs/release-readiness-v0.1.0.md](../../.wiki/archive/docs/release-readiness-v0.1.0.md)
- [docs/rendering-parity-audit-2026-09-10.md](../../.wiki/archive/docs/rendering-parity-audit-2026-09-10.md)
- [docs/roadmap.md](../../.wiki/archive/docs/roadmap.md)
- [docs/screen-capture.md](../../.wiki/reference/screen-capture.md)
- [docs/testing.md](../../.wiki/archive/docs/testing.md)
- [specs/IMPACT_LATEST.md](../../.wiki/archive/specs/IMPACT_LATEST.md)

## Parser probe

From the repository root:

```sh
cc -std=c11 -D_POSIX_C_SOURCE=200809L -Isrc -Isrc/ipc .wiki/evidence/json-parser-probe.c src/ipc/json_parse.c src/log.c -lm -o /tmp/shale-json-probe
/tmp/shale-json-probe
```

The probe prints acceptance, finite-number state and decoded string bytes/length. TD-05 explains the observed failures. It is audit evidence, not a registered regression test; replace it with meaningful parser tests when fixing that item.
