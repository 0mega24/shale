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

- [ ] Set the version in `meson.build` and in `flake.nix`. `shale --version` and `shalec --version` print it.
- [ ] In `CHANGELOG.md`, `[Unreleased]` becomes `[X.Y.Z] - YYYY-MM-DD`, and a new empty `[Unreleased]` goes above it.
- [ ] Commit: `chore(release): bump version to X.Y.Z`.

## Checks

- [ ] In a fresh clone: `make check-full`, `make check-full DEV=` and `make nix-check`.
- [ ] CI is green on the commit.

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
- [ ] **Intel and AMD**: the same on each. The renderer has never run on either so far.
- [ ] **NVIDIA**: the same with the proprietary driver and three monitors. For 0.1, "not run" is allowed. So far single features were
      checked on one RTX 5060, no full day.

## Publish

- [ ] `git tag -a vX.Y.Z -m "shale X.Y.Z"`, then `git push origin main vX.Y.Z`.
- [ ] Publish the notes: the changelog, the known bugs, the steps that were "not run", how to install.
