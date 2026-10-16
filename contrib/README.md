# Current desktop configuration

`user-config/` is a snapshot of `~/.config/shale/`, and `quickshell/` is a
snapshot of `~/.config/quickshell/`, copied on 2026-10-16. The config files,
scripts, executable permissions, icons, settings and integration notes are
preserved. Quickshell's `.runtime/` cache and Python bytecode are excluded;
install Quickshell on each device. Its launcher falls back to `/usr/bin/qs`.

From the repository root, after backing up any existing configuration:

```sh
config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
mkdir -p "$config_home/shale" "$config_home/quickshell"
cp -a contrib/user-config/. "$config_home/shale/"
cp -a contrib/quickshell/. "$config_home/quickshell/"
```

Install Shale and `shalec`, or put `build/src/` and `build/shalec/` on the
session's `PATH`. The shell's `scripts/shalec` also checks
`~/projects/shale/build/shalec/shalec` as a fallback.

Before using this snapshot on another device:

- Adapt `user-config/monitors.lua` to its display identities and modes
  (`shalec query -M --json`).
- Update `quickshell/settings.json`'s wallpaper and wallpaper directory paths.
  The referenced `~/.config/assets/` images live outside these two configs and
  are not included.
- Review the terminal, application shortcuts and autostart commands in the
  Shale config. The SSH autostart references `~/.ssh/id_ed25519`; no key is
  bundled.
- Install the dependencies listed in [the Quickshell README](quickshell/README.md).
  Its PAM policy references `/etc/pam.d/system-auth`; adapt it to the target
  distribution and verify unlocking before starting the shell with this
  snapshot's `idleLock: true` setting.

Copying these files does not start a session or change the current device's
live configuration. To start the copied shell inside Shale, run
`"$config_home/quickshell/scripts/shellctl" start`; the Shale autostart config
also starts it on the next session.
