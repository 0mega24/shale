# Release checklist

This page lists the steps for a release, for the maintainer. Do the steps in order, on the exact commit of the release.

## Blocking bugs

| Severity | Meaning |
| --- | --- |
| S1 critical | A security boundary is broken, data is lost, or the session crashes or freezes |
| S2 major | A core feature does not work, and there is no workaround |
| S3 minor | A feature is wrong, but there is a workaround |
| S4 cosmetic | A visual or text error without other effect |

Severity is the effect on the user, not the cost of the fix.

- [ ] No open S1 bug, and no open P0 or P1 for the release, in bd and in GitHub Issues.
- [ ] The release notes list the known S2 and S3 bugs.

## Version

- [ ] Set the version in `meson.build` and in `flake.nix`, as X.Y.Z or X.Y.Z-rc.N. `shale --version` and `shalec --version` print it.
- [ ] The install commands in `README.md` and in [Install](install.md) name the tag.
- [ ] In `CHANGELOG.md`, `[Unreleased]` becomes `[X.Y.Z] - YYYY-MM-DD`, and a new empty `[Unreleased]` goes above it.
- [ ] Commit: `chore(release): bump version to X.Y.Z`.

## Automated checks

- [ ] In a fresh clone on Arch: the targets of `make check-full`, one by one with `DEV=` (make stops at the first failure), the only run with the tools of a
      distribution. In a container, use `docker run --init --shm-size=4g --device /dev/udmabuf --security-opt seccomp=unconfined
      --security-opt systempaths=unconfined`, make `/dev/udmabuf` writable, and run as a normal user. These are not failures,
      anything else is:
  - The newer clang-format, clang-tidy and shellcheck complain about code that is correct for the pinned versions.
  - `shale:protocols` in `make test-contract` fails on `a buffer scale of 2 with an odd size`: the debug build uses the wlroots
    of Arch, without our patch. It must pass in `make test-release`.
  - `sanitize-contract` and `test-core` cannot link, because Arch has no static libubsan. The nightly runs them.
- [ ] The [revert gate](testing.md#ci) is green on the commit: see its `verdict` job.

## Manual checks on real hardware

Record the hardware, the driver, the commit and the result. A step that you cannot do is "not run", never a pass.

- [ ] **Fresh install** with an empty config on Arch with greetd: log in, open windows, switch workspaces.
- [ ] **Input**: key repeat, chains, release bindings, pointer drag, touchscreen, pen, and a touchpad with the gestures, the columns
      layout and the canvas. So far the tests only simulate the last three.
- [ ] **Lock and idle**: lock, unlock, a locker that crashes, dim, power off, suspend.
- [ ] **Monitors**: unplug, reconnect, another port, a workspace that waits and one that moves, scale, rotation, VT switch, kanshi,
      wlr-randr.
- [ ] **Drawing**: GTK, a terminal, a browser, dialogs, popups, Xwayland, blur, corners, shadows, animations, the Overview.
- [ ] **Capture**: grim; a monitor and a window in OBS, a browser and a video call, with the window hidden, resized and closed,
      during a hotplug, and while the session is locked.
- [ ] **One full working day**, then `make bench` against the last release ([performance](performance.md)).
- [ ] **Intel and AMD graphics**: the same steps on each. Since 25 December 2026 the maintainer runs shale on a laptop with Intel
      Iris Xe graphics. Shale has never run on AMD.
- [ ] **NVIDIA**: the same steps with the proprietary driver and three monitors. For 0.1, "not run" is allowed. Since
      25 December 2026 the maintainer runs shale on a desktop with an NVIDIA GPU.

## Publish

- [ ] The release's section in `CHANGELOG.md` lists the known bugs and the steps that were "not run", because the release page shows
      it.
- [ ] `make release VERSION=X.Y.Z`. It checks the version, the changelog, the tags in the install commands, and the verdict of this
      commit. When everything is right it creates the tag; otherwise it names what is missing and creates no tag.
- [ ] `git push origin vX.Y.Z`. The tag runs all checks once more, the nightly ones too, and then creates the release page.
- [ ] The Arch package: in `contrib/arch/PKGBUILD`, set `_version`, `pkgrel=1` and the wlroots version from
      `subprojects/wlroots.wrap`, then run `updpkgsums`. In a clean Arch container, run `makepkg -s` and `namcap` on the PKGBUILD and
      the package, install it, and start `WLR_BACKENDS=headless WLR_RENDERER_FORCE_SOFTWARE=1 shale`. No test does this, because it
      takes more than a minute. Commit the PKGBUILD to main. For the AUR, also run `makepkg --printsrcinfo > .SRCINFO`.

A fix for users is a new patch release from main. When main is not ready for users, create a branch `release/X.Y` at the tag and put
the fix on it. Each commit there gets its verdict as on main.
