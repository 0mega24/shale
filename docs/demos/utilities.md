# Programs

Shale installs five programs.

## shale

The compositor. Its options:

[shale --help](outputs/shale-help.console "show")

[shale --version](outputs/shale-version.console "show")

Shows: [`shale`](#shale), [`shale --help`](#shale), [`shale --version`](#shale), [`shale -s`](#shale), [`shale --no-hooks`](#shale)

## shale --check-config

Reads a config the way shale does and prints each error with its line, without starting a session. It checks names, types and the text of values, not every range: below, `opacity = 2` passes.

[shale --check-config](outputs/check-config.console "show")

Shows: [`shale --check-config`](#shale---check-config)

## shale-session

The launcher of a login: it sets the session environment, starts shale with a log in `$XDG_STATE_HOME`, and ends the session services afterwards. Run it from a text console, or choose Shale at the login screen:

```sh
shale-session
```

Shows: [`shale-session`](#shale-session)

## A debug log

`shale -d -l FILE` writes a debug log, here of a nested session that starts `foot`. Good to attach to a bug report.

[A nested shale starts with a debug log, and its last lines are printed](https://github.com/0mega24/shale/blob/media/session-web.mp4)

```sh
shale -d -l shale.log -s foot &
tail -n 5 shale.log
```

Shows: [`shale -d`](#a-debug-log), [`shale -l`](#a-debug-log), [`shale -s`](#shale)

## shale-doctor

Checks the parts of a session that shale does not start itself: portals, the keyring, the session bus. Good when screen sharing or a file dialog does not work.

[shale-doctor prints its report, PipeWire starts, and the next report has audio and screen share](https://github.com/0mega24/shale/blob/media/doctor-web.mp4)

```sh
shale-doctor
```

Shows: [`shale-doctor`](#shale-doctor)

## shale-keys

Prints the first keys and how to create a config. The terminal that opens in a session without a config runs it:

[shale-keys](outputs/shale-keys.console "show")

Shows: [`shale-keys`](#shale-keys)

## shalec query

`shalec` sends one command and prints the answer. `query` returns what the event stream does not have. These are real answers with two windows open:

[shalec query -T](outputs/query-tree.json "show")

[shalec query -T -n ID](outputs/query-node.json "show")

[shalec query --effects](outputs/query-effects.json "show")

[shalec query --blur](outputs/query-blur.json "show")

[shalec query --perf](outputs/query-perf.json "show")

[shalec query --layer-surfaces (no bar in this session)](outputs/query-layer-surfaces.json "show")

```sh
shalec query -T -m HEADLESS-1   # only what is on this monitor
shalec query -T -w 2            # only workspace 2
```

Shows: [`shalec`](#shalec-query), [`query --tree`](../ipc.md#query-for-what-the-event-stream-does-not-have),
[`query --devices`](../ipc.md#query-for-what-the-event-stream-does-not-have),
[`query --layer-surfaces`](../ipc.md#query-for-what-the-event-stream-does-not-have),
[`query -m`](../ipc.md#query-for-what-the-event-stream-does-not-have), [`query -w`](../ipc.md#query-for-what-the-event-stream-does-not-have),
[`query -n`](../ipc.md#query-for-what-the-event-stream-does-not-have), [`query --effects`](../ipc.md#query-for-what-the-event-stream-does-not-have),
[`query --perf`](../ipc.md#query-for-what-the-event-stream-does-not-have), [`query --blur`](../ipc.md#query-for-what-the-event-stream-does-not-have)

The video and wallpapers in the clips are from NASA. [The credits](../colors.md#wallpapers-and-video) name each one.
