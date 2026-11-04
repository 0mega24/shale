# Shale project status snapshot — 2026-11-03

This report accompanies the walkthrough. It does not replace the authoritative
[master record](../../.wiki/MASTER.md) or close any release gate.
Review basis: local HEAD `55cd8bb` (`fix(desktop): smooth idle fades, repair blur
and focus, and snapshot configs`, 2026-10-16), **plus the existing dirty worktree**.
The source version in `meson.build` is `0.1.0`; this is not a stability claim.
No runtime suites, compositor sessions or render jobs were started for this review.

## Assessment

Shale has broad compositor and desktop functionality implemented. Release
readiness is still unproven: the master record retains reliability and validation
debt, physical/application acceptance, and fresh-install gates. Substantial local
changes need a reproducible source baseline and a current full validation run.
Saved passing logs are evidence for their dated builds, not certification of
today's source.

## Implemented surfaces inspected

| Surface | Current source | Evidence limit |
| --- | --- | --- |
| Core and clients | BSP tree, focus/history, monitor/desktop rings, workspace groups, rules, scratchpads, xdg-shell and Xwayland | Migration, geometry and real application acceptance remain in the master backlog |
| Configuration/input | LuaJIT declarations, native bindings, idle policy, keyboard/pointer/touch/tablet paths; local keyboard move/drop feature | Complete semantic reload validation and physical-device/repeat acceptance are not established by this review |
| Rendering/navigation | SceneFX integration, effects and animation, Overview modes, EasyMotion; local cropping/opacity adapter | Real GPU fidelity/performance and Overview interaction gates remain |
| Desktop protocols | Capture, lock, clipboard/DnD, text input/input method, pointer constraints and other protocol integrations | The master's 58/58 catalogue claim concerns implementation coverage, not full conformance or hardware acceptance |
| Contributed desktop | Quickshell bar, launcher, panels, services, screenshot UI and separate PAM locker | Machine dependencies and personal configuration need adaptation; live lock background is proposed rather than shipped |
| Build/session | Meson, Nix dev shell, CLI, installed session launcher/desktop entry and portal configuration | Fresh login, installed artifact and real portal acceptance remain open |

Sources: [README](../../README.md), [build](../../meson.build),
[source list](../../src/meson.build), [Quickshell guide](../../contrib/quickshell/README.md),
[master record](../../.wiki/MASTER.md).

## Local changes that materially affect this walkthrough

The pre-existing worktree includes edits across input, outputs, IPC, Lua,
rendering, session lock, shell UI and tests. In particular:

- `src/scene_effects.c` moves opacity/cropping to Shale using public APIs;
  `subprojects/scenefx.wrap` selects unpatched upstream SceneFX. The old seven
  patch files are deleted locally. Blur-visible outputs use full redraws;
  the README documents the GPU tradeoff and child-corner limitation.
- `src/mirror.c` implements full/region output copying and locked-frame policy.
  `src/move_chord.c` adds keyboard tiled drag/drop through the shared drop path.
  Both have contract sources and Meson registration.
- `scripts/gen-reference.py`, `scripts/reference-page.html` and
  `contrib/reference-config.lua` provide the generated command/config reference
  and drift check.

These are source findings. Registration of a contract is not a claim that it was
executed against the current worktree. Existing user changes were preserved.

## Checks executed for this report

| Check | Result on 2026-11-03 |
| --- | --- |
| `bash scripts/check-ipc-verb-coverage.sh` | Pass; documented flag rows have parser matches |
| `bash scripts/check-user-surface-coverage.sh` | Pass; defaults, Lua globals, IPC subjects and events documented |
| `python3 scripts/check-wiki.py` | Pass; 45 documents, 518 local links, 43 migration entries; 84 optional workspace references skipped |
| `python3 scripts/gen-reference.py --check` | Pass; 101 IPC entries, 127 config keys |

These checks validate documentation coverage/integrity and reference drift.
They do not validate rendering, protocol behavior, lock isolation or performance.

## Existing runtime evidence, not rerun

The local `build/meson-logs/testlog.json` and `.txt`, last modified **2026-10-30**,
report **90 OK, 0 failures, 5 skips**. The skips are:

- `screenshot_workflow`
- `x11_overlay_input_render`
- `x11_popup_lifecycle`
- `wayland_urgency`
- `x11_tool_input_render`

The separate `build-release/meson-logs/testlog.json`, last modified
**2026-10-18**, reports **85 OK, 0 failures, 5 skips** with the same skipped names.
These untracked build-directory logs can change or disappear; this report records
what was inspected rather than treating them as permanent release evidence.
Source identity and dependency provenance for these exact runs were not
re-established. The master's older October 5, October 14 and desktop-repair
counts describe their own baselines and should not be mixed with these counts.

## Outstanding gates and practical next steps

Follow the master's existing order, reconciling each item against current source
and dated tests before declaring it fixed:

1. Restore trustworthy runtime gates for the exact candidate, including skipped
   application workflows where their dependencies are available. Contract CI in
   `.github/workflows/ci.yml` is still restricted to `workflow_dispatch`; normal
   pushes/PRs run units, formatting and documentation checks.
2. Address the retained IPC backpressure/framing and JSON correctness debt;
   complete typed configuration, semantic reload validation and state-load
   validation. Passing name/coverage checks do not close those issues.
3. Validate committed/pending geometry, monitor/role migration and Overview
   selection/live-preview behavior. Reconcile older master descriptions with
   later source changes, including dim fades and installed session integration.
4. Preserve fail-closed lock/capture behavior across physical input, locker death,
   monitor hotplug, mirrored outputs, suspend/resume and real portal/PipeWire use.
5. Validate a packaged candidate on a fresh login/install and target GPUs/devices,
   including the existing NVIDIA/Vulkan and full-workday acceptance gates.

Typical runtime validation commands, **not executed for this report**:

```sh
meson compile -C build
meson test -C build --suite shale:unit --print-errorlogs
meson test -C build --suite shale:contract --print-errorlogs
meson test -C build --suite shale:render --print-errorlogs
```

Use the renderer/device prerequisites in the
[testing reference](../../.wiki/reference/testing.md). Keep large builds under
`/data` and capture any scratch output in a task-specific `mktemp -d` directory.
The authoritative master is synchronized from its vault source; this report does
not edit that source or duplicate its backlog as a new execution plan.
