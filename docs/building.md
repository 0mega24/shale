# Build and install

`make help` lists every command.

## With Nix

`nix build` makes `result/bin/shale`. To work on shale use `make`: it enters `nix develop` by itself, and that shell has
every tool and library.

## Without Nix

```sh
scripts/install-deps.sh      # pacman or apt; --dry-run prints the commands
meson setup build
meson compile -C build
```

The first `meson setup` needs the network when a pin comes from its wrap. `make check DEV=` runs the make targets on the
host tools. They need `clang-format` and `clang-tidy` too.

| Distribution | wlroots | SceneFX | Extra step |
| --- | --- | --- | --- |
| Arch | `wlroots0.20` | from the wrap | In a new container: `pacman -Sy` first |
| Debian testing | `libwlroots-0.20-dev` | from the wrap: the package is too old | wlr-protocols from source, for the tests |
| Ubuntu 24.04 | from the wrap: the package is 0.17 | from the wrap | as Debian |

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
3. `make run` on a second TTY (Ctrl+Alt+F3): real outputs, touchpad, suspend and lock. The logs are `shale.log` and
   `shale-session.log` in `$XDG_RUNTIME_DIR`. Ctrl+Alt+F1 goes back.
4. `make promote`, then log out and in.

`make run` uses the host tools, because a real session needs the GPU drivers of the host. `ARGS="--timeout 60"` ends it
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
ln -sf "$opt"/bin/{shale,shalec,shale-doctor} ~/.local/bin/
ln -sf "$opt"/share/xdg-desktop-portal/shale-portals.conf ~/.local/share/xdg-desktop-portal/
ln -sf "$opt"/lib/systemd/user/shale-session.target ~/.local/share/systemd/user/   # with systemd
sudo ln -sf "$opt"/share/wayland-sessions/shale.desktop /usr/share/wayland-sessions/shale.desktop
```

The login manager must be able to read the folder: with a private home folder, copy `shale.desktop` instead of the link.
Remove an older `shale` from `/usr/local/bin`, because it comes first on `PATH`.

## NixOS

The module adds the login entry, `shale-session.target`, the portals with their routes, PipeWire, Xwayland, polkit, dconf
and gnome-keyring:

```nix
{
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
  # Runs before the session, for example to choose the GPU:
  programs.shale.extraSessionCommands = "export WLR_DRM_DEVICES=/dev/dri/card1";
}
```

Each part is the default of its usual NixOS option, so `services.gnome.gnome-keyring.enable = false` leaves one out.
`programs.shale.extraPackages` (`xdg-user-dirs`) is a list to replace. The login manager is your choice.

### The configuration in Nix

This module and `homeManagerModules.default` write `init.lua` from the same options: NixOS into `/etc/xdg/shale`, for users
without a config of their own, and home-manager into `~/.config/shale`.

```nix
programs.shale = {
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
```

| Option | Lua |
|---|---|
| `settings` | `config()`: every key of the [reference](configuration-and-features.md#runtime-configuration-keys) |
| `mirrors`, `scratchpads`, `layerAnimations` | the keys `mirror.*`, `scratchpad.profile_*` and `animation.layer.*` |
| `scopes` | `config_for()` |
| `inputs` | `input()` |
| `monitors`, `roles`, `groups`, `profiles`, `rules`, `binds`, `gestures`, `autostart`, `idle` | the function of that name |
| `extraLua`, `luaModules` | Lua at the end of `init.lua`, and files beside it |

An unknown name or a wrong type fails the evaluation, and the build runs `shale --check-config` on the result. A reload
(`SIGUSR1`) reads only the file of the user, so a change of the NixOS one needs a new login.

## wlroots and SceneFX

| Build | wlroots | SceneFX |
| --- | --- | --- |
| `make build` | the installed 0.20, else the wrap | the installed one if it is new enough, else the wrap; always the wrap when wlroots is |
| `make build-release` | the wrap, in the binary | the wrap, in the binary |
| Nix package | nixpkgs, with the patch | the revision of the wrap |

A release build has both in the binary, so an update of the system does not change an installed shale. Install it with
`meson install --skip-subprojects`, which leaves out their libraries and headers.

wlroots has one patch, `nix/wlroots-viewport-buffer-scale.patch` (the reason is in the
[decision record](roadmap.md#decision-record)). An installed wlroots does not have it, so a debug build outside Nix
closes a client with an odd buffer size. When a new pin has the fix, the build fails: then delete the patch,
`scripts/patch-wlroots.sh` and their callers.

SceneFX replaces `wlr_scene.c` of wlroots and has copies of some helpers under the same names. In one binary the order of
the archives would decide which one is used, and a mix corrupts memory. `scripts/separate-wlroots.sh` takes `wlr_scene.c`
out of the wlroots archive and renames the other shared names.

### Update a pin

`make check-deps` reports newer versions and whether the patch is still needed. With `ARGS=--build` it also compiles with
them and lists every error. The nightly does that too.

1. Change one pin: `subprojects/wlroots.wrap`, or `subprojects/scenefx.wrap` with the revision and hash in `flake.nix`.
   wlroots for the Nix package comes with `make nix-update`.
2. `make check`, then `make test-release`.
3. `make run` for the look, `make promote`, and log in again.

Tests that replace a function of wlroots with `LD_PRELOAD` cannot run on a release build, so two contracts skip that part.
