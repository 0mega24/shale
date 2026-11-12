# Release checklist

Use this list to cut 0.1 and later releases. Do the steps in order on the exact
release candidate commit. Release scope and milestones are in [the roadmap](roadmap.md).
Blocking bugs are defined in [triage](triage.md).

## 1. Scope

- [ ] Every task with the release milestone label is closed: `bd list --label milestone:m6 --status open` and the same for m1 to m5 show nothing.
- [ ] No open S1 bug: `bd list --label severity:s1 --status open` shows nothing.
- [ ] `docs/features.md` matches the release. The protocol table is current:
      `python3 scripts/sync-wayland-catalogue.py --features --check`.

## 2. Version

- [ ] Set the version in `meson.build` (`project(... version: ...)`).
- [ ] Set the same version in `flake.nix` (the shale package `version`).
- [ ] `shale --version` and `shalec --version` print the new version.
- [ ] Commit: `chore(release): bump version to X.Y.Z`.

## 3. Automated checks

Record each command, the commit and the result.

- [ ] `./dev setup` in a fresh clone (no build dirs, network for the SceneFX wrap).
- [ ] `./dev check --full` passes (build, format, unit, contracts, IPC and docs gates).
- [ ] `nix develop -c ./dev check --full` passes.
- [ ] `./dev sanitize` passes with no ASan or UBSan report.
- [ ] `nix build` and `nix flake check` pass.
- [ ] CI is green on the candidate commit.

## 4. Manual hardware pass

Run each gate on the exact package. For each gate record the hardware, driver,
build identity, command or workload, raw artifact location, result and limits.
A gate that you cannot run is "not run" with the missing prerequisite. It is never a pass.

- [ ] **Factory session and package**: empty user config, package-only install, launch from the
      session manager, basic window and desktop workflow (shale-43k.5, shale-y41.6).
- [ ] **Input, idle and lock**: physical keyboard repeat, replay, chains and release; pointer drag and
      cancel; touch and tablet; idle recovery; real lock, unlock and locker crash
      (shale-y41.1, shale-y41.2, shale-y41.4).
- [ ] **Multi-monitor**: physical disconnect, reconnect and port move; role park, collapse, move and
      restore; floating and fullscreen reachability; scale and rotation; VT switch, suspend and
      resume; kanshi and wlr-randr (shale-y41.8).
- [ ] **Rendering**: GTK, Ghostty, browser, dialogs, popups and Xwayland; requested and committed size;
      blur, corners, shadows, animation and Overview; intermediate and settled frames (shale-y41.3).
- [ ] **Capture and portal**: grim; OBS, browser and video-call monitor and window capture; cursor modes;
      obscured and hidden windows; resize and close; sustained SHM and DMA-BUF; hotplug, scale,
      transform and lock (shale-y41.7).
- [ ] **Performance and soak**: comparable optimized CPU, RSS, PSS, GPU and frame data; a clean perf trace;
      the idle fast path; one full working day with profiles, reload, autostart, idle, apps and
      capture (shale-y41.9, shale-y41.10).
- [ ] **NVIDIA**: proprietary driver, three monitors, TTY session, effects and monitor checks.
      Required for a stable release. For 0.1, record the result or "not run" in the release notes.
- [ ] **Fresh install**: install and source manifests; docs and man pages are enough without
      earlier context; the exact package passes on a fresh Arch install with greetd (shale-y41.10).

## 5. Changelog and docs

- [ ] In `CHANGELOG.md`, rename `[Unreleased]` to `[X.Y.Z] - YYYY-MM-DD` and add a new empty `[Unreleased]`.
- [ ] Add known S2 and S3 bugs and "not run" gates to the release notes.
- [ ] Add a dated entry in the decision record in `docs/roadmap.md` if scope changed.
- [ ] `python3 scripts/check-docs.py` passes.
- [ ] Commit: `docs(release): changelog for X.Y.Z`.

## 6. Tag and publish

- [ ] `git tag -a vX.Y.Z -m "shale X.Y.Z"` on the release commit.
- [ ] `git push origin main vX.Y.Z`.
- [ ] Publish the release notes (changelog section, known bugs, "not run" gates, install steps).
- [ ] Update the status lines in `docs/roadmap.md` and close the milestone tasks in bd.
