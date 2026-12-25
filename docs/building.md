# Build and install

Four ways lead to a login entry **Shale**: a [package for Arch](#arch), the [NixOS module](#nixos), an install [for all users](#without-nix),
and one [for your own login](#install-for-your-own-login) that you can roll back. After that, read the [first steps](first-steps.md).

Take a [release](https://github.com/0mega24/shale/releases), a tag `vX.Y.Z`: it gets its page there after a green run of all tests. `main` is
the development version, for those who work on shale, and it can be broken at any time.

## Arch

In an empty folder:

```sh
curl -O https://raw.githubusercontent.com/0mega24/shale/main/contrib/arch/PKGBUILD
makepkg -si
```

This builds the newest release and installs it as the package `shale`, with the pinned wlroots in the binary. pacman then names
the optional packages: a terminal, a launcher, and what sound, screen sharing and X11 programs need. Install those that you want with
`pacman -S --asdeps`. After a new release the same two commands update it, and `pacman -Rs shale` takes it away.

## Without Nix

On Arch and Debian testing:

```sh
git clone --branch v0.1.0-rc.1 https://github.com/0mega24/shale
cd shale
scripts/install-deps.sh      # pacman or apt; --dry-run prints the commands
meson setup build --buildtype=release --force-fallback-for=wlroots-0.20
meson compile -C build
sudo meson install -C build --skip-subprojects
```

This goes to `/usr/local`; `meson setup --prefix` takes another folder ([what to link then](session-integration.md#what-it-needs)).
`sudo ninja -C build uninstall` takes it away again. `meson setup` needs the network once: wlroots comes in its pinned
version and goes into the binary, so an update of the system does not change an installed shale.

| Installed | What it is |
|---|---|
| `bin/shale`, `bin/shalec` | The compositor and its command line |
| `bin/shale-session`, `share/wayland-sessions/shale.desktop` | The start from a console and from a login manager |
| `bin/shale-doctor` | Says what a session misses |
| `bin/shale-keys` | Says the first keys, in the terminal that opens without a config |
| `share/shale/` | The first config, the examples, a file with every setting, and the plugins |
| `share/man/man1/` | The manual pages `shale` and `shalec` |
| `share/xdg-desktop-portal/`, `lib/systemd/user/` | Which portals the session uses, and its target for systemd |

## With Nix

`nix build` makes `result/bin/shale`. To log in to it, use the [NixOS module](#nixos).

## Work on shale

Use `make`: it enters `nix develop` by itself, and that shell has every tool and library. `make help` lists the commands. Without Nix,
`meson setup build` and `meson compile -C build` make a debug build, and `make check DEV=` runs the make targets on the
host tools. That one also needs `clang-format`, `clang-tidy`, `typos`, `shellcheck`, `ruff`, `actionlint`, `zizmor` and `lizard`
(from PyPI). The code has the format of `clang-format` 21, as in `nix develop`: a newer one asks for other lines.

| Distribution | wlroots of a debug build | For the tests |
| --- | --- | --- |
| Arch | `wlroots0.20` | nothing more. In a new container: `pacman -Sy` first |
| Debian testing | `libwlroots-0.20-dev` | wlr-protocols from source, else the contracts are left out |
| Ubuntu 24.04 | from the wrap: the package is 0.17 | as Debian |

```sh
git clone --depth 1 https://gitlab.freedesktop.org/wlroots/wlr-protocols.git
sudo make -C wlr-protocols install PREFIX=/usr
```

LuaJIT is always the one of the system. In a container start the tests under an init (`docker run --init`), or
`shale:child` fails.

Builds with Nix are in `build-nix*/` and builds of the host in `build*/`, so they never mix.

## Try a change

1. `make test`: headless, no window.
2. `make run`: in a Wayland or X11 session, shale opens as a window with your config, but without `autostart()` and
   `idle()`, and with a D-Bus session of its own. A config file that a program makes there is lost at the next run.
   `WLR_WL_OUTPUTS=2 make run` opens two monitors; close one to unplug it.
3. `make run` on a second TTY (Ctrl+Alt+F3): real monitors, touchpad, suspend and lock. The logs are `shale.log` and
   `shale-session.log` in `$XDG_RUNTIME_DIR`. Ctrl+Alt+F1 goes back.
4. `make promote`, then log out and in.

`make run` and `make promote` use the host tools, because a real session needs the GPU drivers of the host. NixOS has no such tools:
there `nix run` opens the window, with your whole config, also its `autostart()` and `idle()`. `ARGS="--timeout 60"` ends it
after a minute, and `make run-release` takes the release build.

## Install for your own login

`make promote` installs the release build into a new folder in `~/.local/opt/shale` (or `SHALE_INSTALL_ROOT`) and points
the link `current` at it, for the next login. A running session keeps its own folder. When the new build rejects your
config, nothing changes. `make rollback` goes to the version before, and a second one undoes that. The newest three stay,
and each one that is in use.

Make these links once. They go through `current`, so they never change:

```sh
opt=~/.local/opt/shale/current
mkdir -p ~/.local/bin ~/.local/share/xdg-desktop-portal ~/.local/share/systemd/user
ln -sf "$opt"/bin/{shale,shalec,shale-doctor,shale-keys} ~/.local/bin/
ln -sf "$opt"/share/xdg-desktop-portal/shale-portals.conf ~/.local/share/xdg-desktop-portal/
ln -sf "$opt"/lib/systemd/user/shale-session.target ~/.local/share/systemd/user/   # with systemd
sudo ln -sf "$opt"/share/wayland-sessions/shale.desktop /usr/share/wayland-sessions/shale.desktop
```

The login manager must be able to read the folder: with a private home folder, copy `shale.desktop` instead of the link.
Remove an older `shale` from `/usr/local/bin`, because it comes first on `PATH`.

## NixOS

Add the flake to your inputs:

```nix
inputs.shale.url = "github:0mega24/shale/v0.1.0-rc.1";   # for a newer release change the tag
```

A module gets `inputs` as an argument only when `nixosSystem` has the line `specialArgs = { inherit inputs; };`.

The module adds the login entry, `shale-session.target`, the portals with their routes, PipeWire, Xwayland, polkit, dconf
and gnome-keyring. A terminal and a launcher are yours to choose:

```nix
{ pkgs, inputs, ... }: {
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
  environment.systemPackages = [ pkgs.foot pkgs.fuzzel ];
  # Runs before the session, for example to choose the GPU:
  programs.shale.extraSessionCommands = "export WLR_DRM_DEVICES=/dev/dri/card1";
}
```

Each part is the default of its usual NixOS option, so `services.gnome.gnome-keyring.enable = false` leaves one out.
`programs.shale.extraPackages` (`xdg-user-dirs`) is a list to replace. The login manager is your choice.

### The configuration in Nix

This module and `homeManagerModules.default` write `init.lua` from the same options: NixOS into `/etc/xdg/shale`, for users
without a config of their own, and home-manager into `~/.config/shale`. For home-manager import
`inputs.shale.homeManagerModules.default` there, with `programs.shale.enable = true` too, and give it `inputs` with `extraSpecialArgs`.

```nix
programs.shale = {
  settings = {
    outer_gap = 8;
    blur.enabled = true;
  };
  monitors."DEL:U2720Q:ABC123".name = "desk";
  scopes.desk.outer_gap = 12;
  rules = [ { pattern = "firefox:*:*"; workspace = "2"; } ];
  binds."super+Return" = "ghostty";
  autostart = [ "waybar" ];
  idle = [ { timeout_ms = 300000; action = "dim"; } ];
  luaModules.motion = ./motion.lua;
  extraLua = "require('motion').setup()";
};
```

| Option | Lua |
|---|---|
| `settings` | `config()`: every key of the [reference](settings.md) |
| `mirrors`, `scratchpads`, `layerAnimations` | the keys `mirror.*`, `scratchpad.command.*` and `animation.layer.*` |
| `scopes` | `config_for()` |
| `inputs` | `input()` |
| `monitors`, `workspaces`, `animations`, `rules`, `binds`, `gestures`, `autostart`, `idle` | the function of that name |
| `hooks`, `commands` | `on()` and `command()` |
| `plugins` | `plugin()`: folders of Lua by name |
| `extraLua`, `luaModules` | Lua at the end of `init.lua`, and files beside it |
| `extendFirstConfig` | `dofile()` of the first config, above all others |

**The keys:** with one bind of your own, also one from an example, only your binds are there, and none of the first config: no key for a
terminal, to close a window or to quit. `extendFirstConfig = true` keeps the first config, and your settings and binds win over it.

An unknown name or a wrong type fails the evaluation, and the build runs `shale --check-config` on the result. A reload
(`SIGUSR1`) reads only the file of the user, so a change of the NixOS one needs a new login.

## wlroots

| Build | wlroots |
| --- | --- |
| `make build` | the installed 0.20, else the wrap |
| `make build-release` | the wrap, in the binary |
| Nix package | nixpkgs, with the patch |

A release build has it in the binary, so an update of the system does not change an installed shale. Install it with
`meson install --skip-subprojects`, which leaves out its library and headers.

wlroots has one patch, `nix/wlroots-viewport-buffer-scale.patch` (the reason is in the
[decision record](roadmap.md#decision-record)). An installed wlroots does not have it, so a debug build outside Nix
closes a client with an odd buffer size. `make check-deps` says when a new pin has the fix: then delete the patch,
`scripts/patch-wlroots.sh` and their callers.

The renderer of shale uses some private fields of the wlroots scene. `src/render/fx/handover.c` lists them, and the unit
test `fx` fails when a new wlroots treats them in another way
([architecture](architecture.md#our-effects-on-the-scene-of-wlroots)).

### Update a pin

`make check-deps` reports newer versions and whether the patch is still needed. With `ARGS=--build` it also compiles with
them and lists every error. The nightly does that too.

1. Change `subprojects/wlroots.wrap`. wlroots for the Nix package comes with `make nix-update`.
2. `make check`, then `make test-release`, and [compare the pictures](performance.md#what-each-effect-costs-the-gpu).
3. `make run` for the look, `make promote`, and log in again.

Tests that replace a function of wlroots with `LD_PRELOAD` cannot run on a release build, so those contracts skip that part.
