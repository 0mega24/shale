# Release checklist

Do the steps in order, on the exact commit of the release.

## Bugs that block

| Severity | Meaning |
| --- | --- |
| S1 critical | A security boundary is broken, data is lost, or the session crashes or freezes |
| S2 major | A core feature does not work and there is no other way |
| S3 minor | A feature is wrong, but there is another way |
| S4 cosmetic | A visual or text error without an effect |

Severity is the effect on the user, not the cost of the fix.

- [ ] No open S1 bug, and no open P0 or P1 of the release, in bd and in GitHub Issues.
- [ ] The known S2 and S3 bugs are in the release notes.

## Version

- [ ] Set the version in `meson.build` and in `flake.nix`, X.Y.Z or X.Y.Z-rc.N. `shale --version` and `shalec --version` print it.
- [ ] The install commands in `README.md` and [building](building.md) name the tag.
- [ ] In `CHANGELOG.md`, `[Unreleased]` becomes `[X.Y.Z] - YYYY-MM-DD`, and a new empty `[Unreleased]` goes above it.
- [ ] Commit: `chore(release): bump version to X.Y.Z`.

## Checks

- [ ] In a fresh clone on Arch: `make check-full DEV=`, the only run with the tools of a distribution.
      Its newer clang-format and shellcheck complain about code that is right for the pinned ones: that is no failure, the rest is.
- [ ] The [revert gate](testing.md#ci) is green on the commit: its job `verdict`.

## By hand, on real hardware

Record the hardware, the driver, the commit and the result. A step that you cannot do is "not run", never a pass.

- [ ] **Fresh install** with an empty config on Arch with greetd: log in, open windows, change workspaces.
- [ ] **Input**: key repeat, chains, release binds, pointer drag, touch panel, pen, and a touchpad with the gestures, the row
      of columns and the canvas. So far the tests only pretend the last three.
- [ ] **Lock and idle**: lock, unlock, a locker that crashes, dim, power off, suspend.
- [ ] **Monitors**: unplug, replug, another port, a workspace that waits and one that moves, scale, rotation, VT switch, kanshi, wlr-randr.
- [ ] **Drawing**: GTK, a terminal, a browser, dialogs, popups, Xwayland, blur, corners, shadows, animations, Overview.
- [ ] **Capture**: grim; a monitor and a window in OBS, a browser and a video call, with the window hidden, resized and
      closed, with a hotplug, and while locked.
- [ ] **One full working day**, then `make bench` against the last release ([performance](performance.md)).
- [ ] **Intel and AMD**: the same on each. Since 25 December 2026 shale runs on one laptop with Intel Iris Xe graphics. It has never run on AMD.
- [ ] **NVIDIA**: the same with the proprietary driver and three monitors. For 0.1, "not run" is allowed. Since
      25 December 2026 shale runs on one desktop with NVIDIA.

## Publish

- [ ] The section in `CHANGELOG.md` has the known bugs and the steps that were "not run", because the release page shows it.
- [ ] `make release VERSION=X.Y.Z`. It looks at the version, the changelog, the tags in the install commands, and the verdict of this commit.
      When all is right it makes the tag, else it names what is missing and makes none.
- [ ] `git push origin vX.Y.Z`. The tag starts all checks once more, the nightly ones too, and then makes the release page.
- [ ] The package for Arch: set `_version`, `pkgrel=1` and the wlroots of `subprojects/wlroots.wrap` in `contrib/arch/PKGBUILD`, then
      `updpkgsums`. In a clean Arch container run `makepkg -s` and `namcap` on the PKGBUILD and the package, install it, and start
      `WLR_BACKENDS=headless WLR_RENDERER_FORCE_SOFTWARE=1 shale`. No test does this: it takes more than a minute. Commit it to main.
      For the AUR also `makepkg --printsrcinfo > .SRCINFO`.

A fix for users is a new patch release from main. When main is not fit for users, make a branch `release/X.Y` at the tag and put the fix on it.
Each commit there gets its verdict as on main.
