# Build and develop

This page is for people who work on shale. [Install](install.md) explains how to install it.

## Development setup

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

## Try a change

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

## wlroots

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

### Update a pin

`make check-deps` reports newer versions and whether the patch is still needed. With `ARGS=--build` it also compiles against
them and lists every error. The nightly CI run does that too.

1. Change `subprojects/wlroots.wrap`. `make nix-update` updates wlroots for the Nix package.
2. Run `make check`, then `make test-release`, and compare [what each effect costs the GPU](performance.md#what-each-effect-costs-the-gpu).
3. Use `make run` to check the look, then `make promote`, and log in again.

Tests that replace a wlroots function with `LD_PRELOAD` cannot run on a release build, so those contract tests skip that part.

## Known issues of the build and the tests

- `no DRM FD available`, for example in a sandbox: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- Tests that record a window, or give a monitor another mode, need sizes that are a multiple of 4; with other sizes the software
  renderer [can crash](known-issues.md#wlroots-and-drivers).
- `test/support/lsan.supp` is only for leaks in dependencies. Remove an entry once the dependency is fixed, and never suppress a
  function of shale.

## Host this site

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
