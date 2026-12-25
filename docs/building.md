# Build and install

This page explains how to install shale, and then how to build it for development. There are four ways to install shale, and
each adds a **Shale** entry to your login manager:

- a [package for Arch](#arch);
- the [NixOS module](#nixos);
- an [install from source for all users](#from-source);
- a [per-user install](#per-user-install) that you can roll back.

After that, read the [first steps](first-steps.md).

Use a tagged [release](https://github.com/0mega24/shale/releases) (`vX.Y.Z`). A release is published only after the full test
suite passes. `main` is the development version for people who work on shale, and it can break at any time.

## Arch

In an empty folder:

```sh
curl -O https://raw.githubusercontent.com/0mega24/shale/main/contrib/arch/PKGBUILD
makepkg -si
```

This builds the newest release and installs it as the package `shale`, with the pinned wlroots built into the binary. pacman
then lists the optional dependencies: a terminal, a launcher, and what audio, screen sharing and X11 applications need. Install
the ones you want with `pacman -S --asdeps`. After a new release, the same two commands update shale, and `pacman -Rs shale`
removes it.

## NixOS

Add the flake to your inputs:

```nix
inputs.shale.url = "github:0mega24/shale/v0.1.0-rc.2";   # for a newer release change the tag
```

A module receives `inputs` as an argument only when `nixosSystem` has the line `specialArgs = { inherit inputs; };`.

The module adds the login entry, `shale-session.target`, the portals and their routing, PipeWire, Xwayland, polkit, dconf and
gnome-keyring. You choose the terminal and the launcher:

```nix
{ pkgs, inputs, ... }: {
  imports = [ inputs.shale.nixosModules.default ];
  programs.shale.enable = true;
  environment.systemPackages = [ pkgs.foot pkgs.fuzzel ];
  # Runs before the session, for example to choose the GPU:
  programs.shale.extraSessionCommands = "export WLR_DRM_DEVICES=/dev/dri/card1";
}
```

Each component is the default of its usual NixOS option, so `services.gnome.gnome-keyring.enable = false` leaves gnome-keyring
out. `programs.shale.extraPackages` (default: `xdg-user-dirs`) is a list that you replace. The login manager is your choice.

With Nix on any system, `nix build` builds `result/bin/shale`. To log in to it, use the NixOS module.

### The configuration in Nix

This module and `homeManagerModules.default` write `init.lua` from the same options. The NixOS module writes it to
`/etc/xdg/shale`, for users without a config of their own; home-manager writes it to `~/.config/shale`. For home-manager,
import `inputs.shale.homeManagerModules.default` there, set `programs.shale.enable = true` there too, and pass `inputs` with
`extraSpecialArgs`.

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
| `settings` | `config()`: every setting in the [reference](settings.md) |
| `mirrors`, `scratchpads`, `layerAnimations` | the settings `mirror.*`, `scratchpad.command.*` and `animation.layer.*` |
| `scopes` | `config_for()` |
| `inputs` | `input()` |
| `monitors`, `workspaces`, `animations`, `rules`, `binds`, `gestures`, `autostart`, `idle` | the function of that name |
| `hooks`, `commands` | `on()` and `command()` |
| `plugins` | `plugin()`: Lua plugin folders, by name |
| `extraLua`, `luaModules` | Lua appended to `init.lua`, and module files next to it |
| `extendFirstConfig` | `dofile()` of the default config, before everything else |

**Key bindings:** once you define a single bind (one from an example counts), none of the default key bindings apply,
including the ones that open a terminal, close a window and quit. Only Super+Tab still opens the Overview. Set
`extendFirstConfig = true` to keep the default config; your settings and binds take precedence over it.

An unknown name or a wrong type fails the evaluation, and the build runs `shale --check-config` on the result. A reload
(`SIGUSR1`) reads only the user's file, so a change to the NixOS config takes effect at the next login.

### Host this site

The flake also has the docs and demos site, the one built from these pages. `nix build .#docs` writes it as static files
for `https://docs.omega24.dev/shale/`; the arguments `url` and `base` of the package change that, as in
`docs.override { base = "/"; }`. The module `nixosModules.site` serves the site at `/` with nginx. It is separate from the
compositor's module, so a server gets no compositor:

```nix
{
  imports = [ inputs.shale.nixosModules.site ];
  services.shale-site = {
    enable = true;
    url = "https://docs.example.org";
    hostName = "docs.example.org";
    listenAddress = "0.0.0.0";
    port = 80;
    openFirewall = true;
  };
}
```

| Option | Default | What it does |
|---|---|---|
| `enable` | `false` | Serve the site |
| `package` | the site of this flake | The site to serve |
| `media` | `null` | A folder with the clips, served at `/media/`; with `null` the pages load them from GitHub |
| `url` | `null` | The public address, such as `https://docs.example.org`, for canonical links and the sitemap; with `null` the pages name none |
| `hostName` | `localhost` | The name of the nginx virtual host |
| `listenAddress` | `127.0.0.1` | The address that nginx listens on |
| `port` | `8080` | The port that nginx listens on |
| `openFirewall` | `false` | Open `port` in the firewall |

The clips are on the branch `media` of the repository. To serve them from your host, check that branch out and give the
folder to `media`. A path outside the Nix store stays where it is, so a new clip needs no rebuild:

```sh
git clone --branch media --depth 1 https://github.com/0mega24/shale /srv/shale-media
```

```nix
services.shale-site.media = "/srv/shale-media";
```

The pages play `NAME-web.av1.mp4` or `NAME-web.mp4` and show `NAME-still.jpg` before a clip plays; the folder needs only
these. The site's own files keep their names until they change, so nginx lets browsers keep them for a year; the clips for a week.
For TLS, use the usual nginx options of the same host. They replace the module's `listen` list:

```nix
services.nginx.virtualHosts."docs.example.org" = {
  enableACME = true;
  forceSSL = true;
  listen = [
    { addr = "0.0.0.0"; port = 80; }
    { addr = "0.0.0.0"; port = 443; ssl = true; }
  ];
};
security.acme.acceptTerms = true;
networking.firewall.allowedTCPPorts = [ 443 ];
```

## From source

On Arch and Debian testing:

```sh
git clone --branch v0.1.0-rc.2 https://github.com/0mega24/shale
cd shale
scripts/install-deps.sh      # pacman or apt; --dry-run prints the commands
meson setup build --buildtype=release --force-fallback-for=wlroots-0.20
meson compile -C build
sudo meson install -C build --skip-subprojects
```

Meson installs shale under `/usr/local`. To choose another location, pass `--prefix` to `meson setup`; then see
[which files to link](session-integration.md#requirements). `sudo ninja -C build uninstall` removes shale again.

`meson setup` needs network access the first time, to download the pinned wlroots version. wlroots is built into the shale
binary, so system updates do not change an installed shale.

| Installed file | Purpose |
|---|---|
| `bin/shale`, `bin/shalec` | The compositor and its command-line client |
| `bin/shale-session`, `share/wayland-sessions/shale.desktop` | Start shale from a text console or from a login manager |
| `bin/shale-doctor` | Reports what the session is missing |
| `bin/shale-keys` | Prints the default key bindings in the terminal that opens when you have no config |
| `share/shale/` | The default config, the examples, a file with every setting, and the Lua plugins |
| `share/man/man1/` | The manual pages for `shale` and `shalec` |
| `share/xdg-desktop-portal/`, `lib/systemd/user/` | Which portals the session uses, and the session's systemd target |

## Per-user install

`make promote`, run in a clone, installs the release build into a new folder in `~/.local/opt/shale` (or
`SHALE_INSTALL_ROOT`) and points the link `current` at it for the next login. It builds with the host's tools, so the
[development setup](#development-setup) applies. A running session keeps its own folder. If the new build rejects your
config, nothing changes. `make rollback` returns to the previous version, and a second rollback undoes the first. The newest
three versions are kept, plus every version still in use.

Create these symbolic links once. They point through `current`, so upgrades and rollbacks need no change to them:

```sh
opt=~/.local/opt/shale/current
mkdir -p ~/.local/bin ~/.local/share/xdg-desktop-portal ~/.local/share/systemd/user
ln -sf "$opt"/bin/{shale,shalec,shale-doctor,shale-keys} ~/.local/bin/
ln -sf "$opt"/share/xdg-desktop-portal/shale-portals.conf ~/.local/share/xdg-desktop-portal/
ln -sf "$opt"/lib/systemd/user/shale-session.target ~/.local/share/systemd/user/   # with systemd
sudo ln -sf "$opt"/share/wayland-sessions/shale.desktop /usr/share/wayland-sessions/shale.desktop
```

The login manager must be able to read the folder. If your home folder is private, copy `shale.desktop` instead of linking it.
Remove any older `shale` from `/usr/local/bin`, because that folder comes first on `PATH`.

## Development

The rest of this page is for people who work on shale.

### Development setup

Use `make`: it enters `nix develop` by itself, and that shell has every tool and library. `make help` lists the targets.

Without Nix, `meson setup build` and `meson compile -C build` make a debug build, and `make check DEV=` runs the make targets
with the host's tools. That also needs `clang-format`, `clang-tidy`, `typos`, `shellcheck`, `ruff`, `actionlint`, `zizmor` and
`lizard` (from PyPI). The code is formatted with `clang-format` 21, as in `nix develop`; a newer version formats some lines
differently.

| Distribution | wlroots for a debug build | Extra needs of the tests |
| --- | --- | --- |
| Arch | `wlroots0.20` | Nothing more. In a new container, run `pacman -Sy` first |
| Debian testing | `libwlroots-0.20-dev` | wlr-protocols from source; without it, the contract tests are skipped |
| Ubuntu 24.04 | From the wrap, because the package is 0.17 | wlr-protocols from source; without it, the contract tests are skipped |

```sh
git clone --depth 1 https://gitlab.freedesktop.org/wlroots/wlr-protocols.git
sudo make -C wlr-protocols install PREFIX=/usr
```

Builds always use the system's LuaJIT. In a container, run the tests under an init process (`docker run --init`), or
`shale:child` fails.

Nix builds go to `build-nix*/` and host builds to `build*/`, so they never mix.

### Try a change

1. `make test` runs the tests headless, without a window.
2. `make run`, in a Wayland or X11 session, opens shale as a window with your config, but without `autostart()` and `idle()`,
   and with its own D-Bus session. A config file that a program creates there is lost at the next run.
   `WLR_WL_OUTPUTS=2 make run` opens two monitors; close one to unplug it.
3. `make run` on a second text console (Ctrl+Alt+F3) tests real monitors, touchpad, suspend and lock. The logs are
   `shale.log` and `shale-session.log` in `$XDG_RUNTIME_DIR`. Ctrl+Alt+F1 switches back.
4. `make promote`, then log out and in again.

`make run` and `make promote` use the host's tools, because a real session needs the host's GPU drivers. NixOS has no such
tools: there, `nix run` opens the window with your whole config, including `autostart()` and `idle()`. `ARGS="--timeout 60"`
ends it after a minute, and `make run-release` uses the release build.

### wlroots

| Build | wlroots |
| --- | --- |
| `make build` | The installed 0.20, otherwise the wrap |
| `make build-release` | The wrap, built into the binary |
| Nix package | nixpkgs, with the patch |

A release build contains wlroots, so system updates do not change an installed shale. Install it with
`meson install --skip-subprojects`, which leaves out the wlroots library and headers.

wlroots has one patch, `nix/wlroots-viewport-buffer-scale.patch` (the reason is in the
[decision record](roadmap.md#decision-record)). An installed wlroots does not have it, so a debug build outside Nix
disconnects clients that use an odd buffer size. `make check-deps` reports when a new pin includes the fix; then delete the
patch, `scripts/patch-wlroots.sh` and their callers.

Shale's renderer uses some private fields of the wlroots scene. `src/render/fx/handover.c` lists them, and the unit test `fx`
fails when a new wlroots version handles them differently
([architecture](architecture.md#our-effects-on-the-scene-of-wlroots)).

#### Update a pin

`make check-deps` reports newer versions and whether the patch is still needed. With `ARGS=--build` it also compiles against
them and lists every error. The nightly CI run does that too.

1. Change `subprojects/wlroots.wrap`. `make nix-update` updates wlroots for the Nix package.
2. Run `make check`, then `make test-release`, and compare [what each effect costs the GPU](performance.md#what-each-effect-costs-the-gpu).
3. Use `make run` to check the look, then `make promote`, and log in again.

Tests that replace a wlroots function with `LD_PRELOAD` cannot run on a release build, so those contract tests skip that part.
