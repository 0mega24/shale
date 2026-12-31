# Install

There are four ways to install shale, and each adds a **Shale** entry to your login manager:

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
inputs.shale.url = "github:0mega24/shale/v0.1.0-rc.3";   # for a newer release change the tag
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

## From source

On Arch and Debian testing:

```sh
git clone --branch v0.1.0-rc.3 https://github.com/0mega24/shale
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
[development setup](building.md#development-setup) applies. A running session keeps its own folder. If the new build rejects your
config, or does not start in a short test without a screen, nothing changes. `make rollback` returns to the previous version,
and a second rollback undoes the first. The newest three versions are kept, plus every version still in use.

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
