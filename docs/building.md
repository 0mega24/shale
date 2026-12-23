# Building shale

## Install dependencies

With Nix, run `nix develop`. The dev shell has every tool and library, and
`make` enters it by itself when you are not in it.

### Without Nix

Run `scripts/install-deps.sh` (`--dry-run` prints the commands). It supports
pacman and apt, and the package lists are in the script: one for the build, one
for what a session needs (portals, Xwayland, PipeWire, polkit). It prints the
optional packages with the reason for each. Then build and test with plain Meson:

```sh
scripts/install-deps.sh
meson setup build
meson compile -C build
meson test -C build --suite shale:unit
```

Meson downloads the pinned SceneFX (`subprojects/scenefx.wrap`) when no
installed SceneFX has the required API, so the first `meson setup` needs
network access. To run the make targets on the host tools, use `DEV=`:
`make check DEV=`. They also need `clang-format` and `clang-tidy` (package
`clang`).

Verified on 2026-12-08 in clean `archlinux:latest` and `debian:testing`
containers (30 unit tests pass; `syncobj` skips without a DRM device):

| Distro | wlroots | SceneFX | Extra step |
| --- | --- | --- | --- |
| Arch | `wlroots0.20` 0.20.2 | wrap (no `scenefx0.5` package) | `pacman -Sy` first in a fresh container. |
| Debian testing | `libwlroots-0.20-dev` 0.20.2 | wrap (`libscenefx-0.5-dev` 0.5+ds-1 lacks the API) | Install wlr-protocols from source (below). |

Debian has no `wlr-protocols` package, and the unit tests need it. Install it
from source before `meson setup`:

```sh
git clone --depth 1 https://gitlab.freedesktop.org/wlroots/wlr-protocols.git
sudo make -C wlr-protocols install PREFIX=/usr
```

Ubuntu 24.04 packages only wlroots 0.17 (`libwlroots-dev`). The `wlroots.wrap`
fallback builds wlroots 0.20.3 from source. The wraps were verified on 2026-12-09 in a clean
`archlinux:latest` container with `meson setup build
--force-fallback-for=wlroots-0.20,wayland-protocols` (30 unit tests pass): wlroots
0.20.2 (d783533), wayland-protocols 1.50 (3eab2dc) and SceneFX (b96cb6c) all from
their wraps, system LuaJIT 2.1.1795877850.

LuaJIT is always the system library (pkg-config `luajit`); there is no wrap. yyjson, the JSON library of
the event stream, comes from its wrap when the system has none, and is then in the binary.

In a container, run the unit tests with an init process (`docker run --init`).
Without one, the shell is PID 1 and does not reap orphans, so `shale:child`
fails.

## Make targets

`make` or `make help` lists every target. The main ones:

| Target | Effect |
| --- | --- |
| `make build` | Debug build. |
| `make run` / `make run-release` | Build, then start shale (`ARGS="--timeout 60"`, `ARGS=--pixman`). |
| `make promote` / `make rollback` | Install the release build for the next login, or go back ([below](#install-for-your-own-login)). |
| `make test` | Unit and headless contract suites. `test-unit` and `test-contract` run one. `test-release` runs both on the release build. |
| `make quick` | No-compile checks: format, comment blocks, docs gates, shell syntax, spelling. |
| `make lint` | clang-tidy without the analyzer, plus the Nix and workflow linters. |
| `make check` | The merge gate: `quick`, then `lint`, the unit suite and `dupes-check` in parallel. |
| `make check-full` | `check`, plus the contracts, `test-release`, `analyze` (Clang static analyzer) and `sanitize`. |
| `make fix` | Format and apply automatic lint fixes. |
| `make hooks` | Set `core.hooksPath` to `.githooks`. |
| `make check-deps` | Report new wlroots and SceneFX versions ([below](#update-a-pin)). |
| `make clean` | Remove all build directories (host and Nix sets). |

Host and Nix builds never share a build directory. With the Nix toolchain make
uses `build-nix/`, `build-nix-release/` and `build-nix-asan/`. With `DEV=` on the
host it uses `build/`, `build-release/` and `build-asan/`.

Contracts always use the software renderer (`WLR_RENDERER_FORCE_SOFTWARE=1`), so
the result does not depend on the GPU.

Analysis targets write reports. They are not gates and always exit 0 on findings:

| Target | Tool | Report |
| --- | --- | --- |
| `make size` | wc, git | Line counts per area into `docs/size.md`. |
| `make complexity` | lizard | Functions over 100 lines or cyclomatic complexity 20. |
| `make dupes` | lizard | Duplicated code blocks in `src/`, `shalec/` and `test/`. |
| `make cppcheck` | cppcheck | Warnings and unused functions. |
| `make coverage` | gcovr | Line coverage of the unit and contract suites, HTML in `build-nix-cov/coverage/`. |
| `make iwyu` | include-what-you-use | Includes to add or remove (`FILES="src/tree.c"` for some files). |

One of them has a gate: `make dupes-check`, a part of `make check`, fails when the copied-code rate of
`src/` and `shalec/` is above `scripts/dupes-cap` (percent). Lower the cap when a cleanup merges.

## Run nested or on a TTY

`make run` uses the host toolchain and `build/`, because a real session needs the
host GPU drivers. Inside `nix develop` it uses `build-nix/`.

- Inside a running Wayland or X11 session, `make run` starts shale as a
  nested window. wlroots chooses the backend. It loads your `init.lua`, but
  `autostart()` and `idle()` do nothing and it has its own D-Bus session, so it
  cannot change the desktop around it. Programs in it read your config, but
  a new config file or folder that they make is lost at the next run. `WLR_WL_OUTPUTS=2 make run` opens two
  windows, one for each monitor; close one to unplug that monitor.
- On a TTY (no `WAYLAND_DISPLAY` or `DISPLAY`), it uses the DRM and libinput
  backends under `dbus-run-session`. Logs go to `$XDG_RUNTIME_DIR/shale.log`
  (shale) and `$XDG_RUNTIME_DIR/shale-session.log` (autostarted programs).
  Set `SHALE_LOG_FILE` or `SHALE_SESSION_LOG` to change them.
- `make run-release` uses the release build. `ARGS=--pixman` selects the pixman
  renderer.

Test a change without ending your session, in this order:

1. `make test`: headless, no window.
2. `make run`: nested, for the look, focus, keys and monitor unplug.
3. `make run` on a second TTY (Ctrl+Alt+F3, log in): real outputs, touchpad,
   suspend and lock. The first session keeps running; Ctrl+Alt+F1 goes back.
4. `make promote`, then log out and in.

## Install for your own login

`make promote` installs the release build into its own folder in `~/.local/opt/shale`
(`SHALE_INSTALL_ROOT` changes it) and points the link `current` at it. `previous` is the version
before. The next login starts `current`; a running session keeps its own folder. When the new build
rejects your config, nothing changes. `make rollback` swaps the two links. The newest three versions
stay, plus each one that a link names or a process runs.

Make these links once. They go through `current`, so a promote or a rollback changes all of them:

```sh
opt=~/.local/opt/shale/current
mkdir -p ~/.local/bin ~/.local/share/xdg-desktop-portal
ln -sf "$opt"/bin/{shale,shalec,shale-doctor} ~/.local/bin/
ln -sf "$opt"/share/xdg-desktop-portal/shale-portals.conf ~/.local/share/xdg-desktop-portal/
sudo ln -sf "$opt"/share/wayland-sessions/shale.desktop /usr/share/wayland-sessions/shale.desktop
```

With systemd, link the session target too:

```sh
mkdir -p ~/.local/share/systemd/user
ln -sf "$opt"/lib/systemd/user/shale-session.target ~/.local/share/systemd/user/
```

The login manager must be able to read the folder: with a private home folder, copy `shale.desktop`
instead of the link. Remove an older `shale` from `/usr/local/bin`, because it comes first on PATH.
On NixOS the generations do this job.

## Nix

```sh
make nix-build            # result/bin/shale
nix run . -- --version
make nix-check            # package build, unit suite and a NixOS login in a virtual machine
make nix-update           # update flake.lock
```

The flake builds SceneFX at the revision in `subprojects/scenefx.wrap`.
Change both pins together. LuaJIT, wlroots and the other libraries come from the
nixpkgs pin in `flake.lock`. `nix flake check` passed on 2026-12-09 with nixpkgs
0490633 (LuaJIT 2.1.1791890110, wlroots 0.20.2).

### NixOS

The flake has a module. It adds the login entry, `shale-session.target`, the portals with their
routes, PipeWire, Xwayland, polkit, dconf and gnome-keyring:

```nix
{
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
  # Runs before the session, for example to choose the GPU:
  programs.shale.extraSessionCommands = "export WLR_DRM_DEVICES=/dev/dri/card1";
}
```

Each part is the default of its usual NixOS option, so `services.gnome.gnome-keyring.enable = false`
leaves one out. `programs.shale.extraPackages` (`xdg-user-dirs`) is a list to replace. The login
manager is your choice. `nix flake check` logs in on a virtual machine and runs `shale-doctor`; it
needs KVM.

### The configuration in Nix

Both modules write `init.lua` from options, one shape for NixOS (`/etc/xdg/shale`, for users without
a config of their own) and home-manager (`~/.config/shale`):

```nix
{
  imports = [ inputs.shale.homeManagerModules.default ];
  programs.shale = {
    enable = true;
    settings = {
      window_gap = 8;
      blur.enabled = true;
    };
    monitors."DEL:U2720Q:ABC123".name = "desk";
    scopes.desk.window_gap = 12;
    rules = [ { pattern = "firefox:*:*"; desktop = "2"; } ];
    binds."super+Return" = "ghostty";
    autostart = [ "waybar" ];
    idle = [ { timeout_ms = 300000; action = "dim"; } ];
    luaModules.motion = ./motion.lua;
    extraLua = "require('motion').setup()";
  };
}
```

| Option | Lua |
|---|---|
| `settings` | `config()`: every key of the [reference](configuration-and-features.md#runtime-configuration-keys), `blur.enabled` as `blur.enabled` |
| `mirrors`, `scratchpads`, `layerAnimations` | the keys `mirror.*`, `scratchpad.profile_*` and `animation.layer.*` |
| `scopes` | `config_for()` |
| `inputs` | `input()` |
| `monitors`, `roles`, `groups`, `profiles`, `rules`, `binds`, `autostart`, `idle` | the function of that name |
| `extraLua`, `luaModules` | Lua at the end of `init.lua`, and files beside it |

An unknown name or a wrong type fails the evaluation, and the build runs `shale --check-config` on the
result. The settings and rule options come from `src/config.c` through `nix/config.json`; `ninja -C build
reference` writes that file and `make docs-check` fails when it is old. A hand-written `init.lua` works as
before: without the home-manager module nothing touches it. A reload (`SIGUSR1`) reads only the user's file,
so a change of the NixOS one needs a new login.

## Pre-push hook

`make hooks` sets `core.hooksPath` to `.githooks`. The `pre-push` hook runs
`make check` and blocks the push when it fails. To skip it for one push, set
`SHALE_SKIP_PREPUSH=1`.

## wlroots and SceneFX

| Build | wlroots | SceneFX |
| --- | --- | --- |
| `make build` | installed 0.20, else the wrap | installed one with `wlr_scene_blur_set_ignore_alpha_threshold`, else the wrap; always the wrap when wlroots is from the wrap |
| `make build-release` | the wrap, in the binary | the wrap, in the binary |
| Nix package | nixpkgs, with the patch | the revision of the wrap |

A release build links both statically, so an update of the system libraries does not change an
installed shale. Its first build compiles wlroots and takes longer. Install it with
`meson install --skip-subprojects`, which leaves out the libraries and headers of the wraps.

wlroots has one patch, `nix/wlroots-viewport-buffer-scale.patch` (the reason is in the
[decision record](roadmap.md#decision-record)). Nix applies it to the nixpkgs source, and
`scripts/patch-wlroots.sh` to the source of the wrap at each configure. When a new pin has the fix,
both fail: then delete the patch, the script and their callers. An installed wlroots does not have it,
so a debug build outside Nix closes a client with an odd buffer size.

SceneFX is unmodified. It replaces `wlr_scene.c` of wlroots and has copies of some helpers, under the
same names. In one binary the order of the archives would decide which one is used, and a mix corrupts
memory. `scripts/separate-wlroots.sh` therefore takes `wlr_scene.c` out of the wlroots archive and
renames the other shared names in it. The unit test `bundled_symbols` fails when a binary has the scene
code of wlroots.

### Update a pin

`make check-deps` reports newer versions and whether the wlroots patch is still needed.
`make check-deps ARGS=--build` also compiles with the newest wlroots of this series and SceneFX main,
and lists every error. The nightly runs it, and a failure there does not fail the nightly.

1. Change one pin: `subprojects/wlroots.wrap`, or `subprojects/scenefx.wrap` with the revision and
   hash in `flake.nix`. A new wlroots for the Nix package comes with `make nix-update`.
2. `make check`, then `make test-release`: unit tests and contracts on the pinned libraries.
3. `make run`: nested, for the look.
4. `make promote`, then log in again. `make rollback` goes back.

### Tests on a release build

Tests that replace a wlroots function with an `LD_PRELOAD` shim cannot run on a release build. Two
contracts skip that part there. Its screens keep the names of wlroots (`HEADLESS-1`), so a test asks shale
for a name. A pull request that changes the random session runs `make test-release`.

## Logging

Normal startup logs information, warnings and errors, each line as
`[LEVEL] YYYY-MM-DD HH:MM:SS.mmm message`. Run `shale -d` to enable verbose
Shale/wlroots logging and periodic frame-commit diagnostics; `query --perf`
remains available without debug logging. `shale -l FILE` also writes the log to
FILE, rotated to `FILE.old` at 5 MiB. `shale --help` and `--version` (also on
`shalec`) print usage and the version; unknown options exit with status 2.
