> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/release-readiness-v0.1.0.md`. Claims below are preserved history.

# Shale v0.1.0 release-readiness audit

Date: 2026-09-10

Shale is close to a usable public alpha, but it does not yet satisfy the
repository's current definition of a finished `0.1.0`. The compositor,
BSP model, IPC, Lua configuration, and most daily-driver functionality are
substantially implemented. Packaging, first-run behavior, documentation,
and real-system validation are now the main release work.

## Readiness summary

| Area | State |
|---|---|
| Core compositor, BSP, and IPC | Strong |
| Lua configuration and bindings | Strong; packaging and documentation remain |
| Multi-monitor and workspace groups | Implemented; real-hardware verification incomplete |
| Effects and animations | Functional; configure/resize synchronization remains a risk |
| Session and portal ecosystem | Partial and manually unverified |
| Factory-default session | Exists; not packaged or fully tested |
| Distribution packaging | Not started |
| Release documentation | Stale and internally inconsistent |
| Git release history | Usable but untidy; no release tag exists |

The recommended next milestone is `v0.1.0-alpha.1`, followed by daily-drive
and hardware validation before the stable `v0.1.0` tag.

## Existing release foundations

- Meson declares project version `0.1.0` and license `BSD-2-Clause`.
- `meson dist -C build --no-tests` produces a source archive successfully.
- All seven currently registered Shale unit suites pass.
- `scripts/check-ipc-verb-coverage.sh` passes.
- Shale has 84 compiled configuration defaults.
- A compiled-in minimal `init.lua` provides terminal, close, directional
  focus, and desktop-number bindings when no user or system config exists.
- Factory behavior is conservative: blur, shadows, corners, and animations
  are disabled; gaps are zero; Xwayland is enabled; and directional keyboard
  navigation is monitor-locked.

## Release blockers

### 1. Reconcile the `0.1.0` scope

`SCOPE.md` defines Overview / Mission Control as Core, while the roadmap says
it is not implemented. Phase 6 promotes screenshot and clipboard wrappers,
while `SCOPE.md` also describes them as later-stage work. The release contract
must be made unambiguous before deciding whether `0.1.0` is complete.

Recommended decision: move Overview, screenshot/clipboard convenience
wrappers, touchpad gestures, and other explicitly later-stage features to
`0.2.0`. Define `0.1.0` as the usable BSP compositor release rather than
holding it for several large independent features.

### 2. Build a safe installation and package path

Only the `shale` and `shalec` executables currently have project-owned Meson
install targets. There are no installed session files, system configuration,
manual pages, services, or distro packages. The Nix flake provides a
development shell but no package or application output.

The fallback-dependency build currently exposes roughly 397 install entries,
including files from nested dependencies. A naive `meson install` can
therefore install much more than Shale. Distribution packaging must build
against system dependencies with `--wrap-mode=nofallback`, or explicitly
prevent fallback subprojects from contributing install targets.

Required packaging work:

- Add project-owned Meson install rules for binaries, license, documentation,
  a Wayland session entry, and the portable default/example configuration.
- Add an Arch/BasaltOS `PKGBUILD`; Debian packaging remains nice-to-have.
- Turn the Nix flake into a package as well as a development shell if Nix is
  intended to be a supported installation method.
- Verify a package-only installation in a clean Arch VM and launch it through
  the intended session manager.

### 3. Define and test the factory-default session

The no-config path is real but not release-complete:

- `/etc/xdg/shale/init.lua` is in the lookup order, but Meson does not install
  it.
- The embedded default binds `Super+Return` directly to `foot`, so either
  `foot` must be a runtime dependency or terminal selection must have a
  portable fallback.
- A new monitor begins with one desktop while the fallback binds desktop
  numbers 1 through 9; missing-desktop behavior needs explicit first-run
  verification or the default needs to create the intended ring.
- Unknown or misspelled configuration keys are accepted silently.
- The compiled defaults now have a consolidated reference in
  `docs/configuration-and-features.md`, guarded by
  `scripts/check-user-surface-coverage.sh`; semantic type/range validation is
  still handled loosely by individual consumers.
- There is no package-level test that hides the developer's user config and
  proves that the installed/embedded defaults alone create a usable session.

Autostart commands and machine-specific monitor layouts must not be factory
defaults. Ship a small portable default and keep optional examples separate:

- `examples/effects.lua`
- `examples/autostart.lua`
- `examples/monitor-layout.lua`
- `examples/workspace-groups.lua`

The portable default should cover terminal launch, close, focus, move,
desktop creation/switching, and floating toggle. Every user-facing visual or
behavioral setting should have a sensible compiled default, a documented type
and range, and preferably validation that rejects misspelled or invalid keys.

### 4. Complete the monitor configuration surface

Current state:

- Position/alignment through absolute coordinates: IPC and Lua supported.
- Output mode: IPC and Lua supported.
- Output scale: IPC and persistent Lua monitor profiles supported (integer
  scaling for `0.1.0`).
- Rotation/transform: IPC and Lua support all eight Wayland output transforms.
- Enable/disable: exposed through Shale IPC and Lua profiles, with the final
  enabled output protected from disable.
- `wlr-output-management` accepts client-supplied output state structurally,
  but kanshi/wlr-randr behavior has not been verified on a real session.

The persistent Lua surface should support at least:

```lua
monitor("MAKE:MODEL:SERIAL", {
    pos = {0, 0},
    mode = "2560x1440@144",
    scale = 1,
    transform = "90",
    enabled = true,
})
```

Absolute coordinates are sufficient for `0.1.0`, but future helpers such as
`left_of`, `right_of`, `above`, `below`, and vertical/horizontal centering
would make layouts easier to express and more resilient to mode changes.

### 5. Close the validation gaps

Verification during this audit:

- Seven of seven unit suites passed.
- IPC documentation/parser verb coverage passed.
- The source distribution archive was generated successfully.
- Contract suites could not start in the audit environment because the
  SceneFX GLES renderer could not obtain a DRM file descriptor. This is an
  environment limitation rather than evidence of a Shale regression, but it
  means contracts were not revalidated by this audit.
- Local format validation could not run because `clang-format` was not
  installed.

Contract CI is currently restricted to manually dispatched workflows. It
should run automatically for release branches or pull requests in a runner
that can provide the required renderer environment.

Remaining manual release matrix:

- factory-default session with no user config;
- package install and session-manager launch in a clean VM;
- VT switch suspend/resume with the real multi-monitor layout preserved;
- physical disconnect/reconnect and identity restore;
- rotation, scale, alignment, and kanshi/wlr-randr application;
- tiled/floating/fullscreen transitions and restoration;
- mouse move selector behavior across valid locations and monitors;
- Xwayland and representative daily-driver application rules;
- swaylock/hyprlock;
- portal, screen sharing, and OBS/screencopy paths;
- blur, animation, and rendering checks on the intended NVIDIA
  triple-monitor system if that remains a stable-release requirement.

The highest remaining compositor architecture risk is configure/resize
synchronization. `docs/rendering-parity-audit-2026-09-10.md` records the
current immediate layout mutation, one-pixel configure trigger, and temporary
root-buffer scaling. This need not block an alpha if documented as a known
limitation, but stable-release testing must exercise it carefully.

### 6. Reconcile release documentation

The documentation currently contains conflicting or stale claims:

- `PROJECT_STATUS.md` describes an old dirty worktree and obsolete test
  counts.
- The roadmap describes Stage 4d as both planned and implemented.
- Older Phase 5 caveats describe fullscreen defects that later audit entries
  say were fixed; those fixes need revalidation and the summary needs updating.
- README still lists removed or superseded components such as `shale-hkd`.
- Several referenced PRDs and plans are absent from the repository.
- README lacks dependency, installation, first-run, configuration, and
  troubleshooting instructions.

Before release, choose one status ledger as authoritative, update it against
the current tree, and remove or restore every dead document reference.

### 7. Clean the source distribution

The generated source archive currently contains 158 entries and is about
1.9 MiB. It includes development debris:

- `screenshot-20260909-155046.png`, a 1.6 MiB debugging screenshot;
- `text`, a stray manual-testing note;
- the developer-oriented `.config` tree, which is not a portable installed
  default.

Remove these, relocate intentional evidence into documented assets, or exclude
them from the release archive. Both `shale` and `shalec` should also implement
a normal `--version` option tied to the Meson project version.

## Git history and release management

At the audit point the repository had 258 commits, no tags, and a clean
worktree. The history contains 18 `auto-snapshot` subjects, three `codex
attempt` subjects, two blank subjects, and other checkpoint-style commits.
The current history is already present on `origin/main`.

Do not make perfect historical cleanup a release blocker. Preserve the old
history and make the release preparation legible through focused commits:

1. `docs: reconcile v0.1 release scope and status`
2. `build: install session files and default configuration`
3. `feat(output): expose persistent scale and transform settings`
4. `test: add factory-default and package smoke coverage`
5. `docs: add installation, configuration, and migration guides`
6. `chore: prepare v0.1.0-alpha.1`

Add a changelog and an annotated `v0.1.0-alpha.1` tag. Daily-drive the exact
packaged artifact represented by that tag, then create `v0.1.0` only after
the fresh-install and hardware gates pass.

Rewriting the complete history is not recommended. If the repository has no
other consumers and the recent checkpoint cluster must be cleaned, create a
backup reference first and rewrite only that recent cluster, with explicit
coordination because updating `origin/main` would require a force-push.

## Recommended release sequence

1. Reconcile the `0.1.0` scope and update the status documents.
2. Clean the source distribution.
3. Implement safe Meson installation and an Arch/BasaltOS package.
4. Create and document the portable factory configuration.
5. Add persistent monitor scale, transform, and enable/disable controls.
6. Add `--version` to both binaries.
7. Automate contract CI and test a clean package installation.
8. Release and daily-drive `v0.1.0-alpha.1`.
9. Complete the real-hardware validation matrix.
10. Tag stable `v0.1.0`.
