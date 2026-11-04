# Live desktop idle-activity trace

Captured November 3, 2026; executable identity rechecked after resuming November 4. [Raw measurements](performance-idle-trace.json).

The live desktop is receiving recurring client updates, and its running compositor also emits redundant foreign-toplevel notifications. The rebuilt compositor can remain idle with a static client, but the running desktop has not loaded that binary.

## Live trace

A privileged GDB trace counted surface commits, their incoming buffer-damage regions, frame scheduling, and foreign-toplevel setters over 6.009 seconds. The debugger detached after capture. No session restart or live configuration changes were made. Debugger stops affect timing, so these counts identify activity sources rather than establish uninstrumented performance.

| Source | Observed work |
|---|---|
| Foreign-toplevel title setter | 2,456 calls; 2,394 repeated an unchanged title |
| Foreign-toplevel app-ID setter | 2,456 calls; all repeated an unchanged app ID |
| Quickshell bar (`quickshell-shell`) | 135 commits, each damaging its full 1920 × 38 buffer |
| Two Ghostty surfaces | 56 and 246 commits, each damaging its full 950 × 1150 buffer |
| Wallpaper and shadow | Three full-buffer commits each at 1920 × 1200 |
| Spacer and edge surfaces | Three commits each |
| Output frame handler / scene build-state entry | 343 / 309 calls |

The terminal damage was already full-buffer when observed in the surface-commit listener, before Shale's per-window content-effects listener. This does not establish how much terminal content actually changed. It also does not exclude further compositor damage amplification.

Shell IPC reported no open panel or launcher. No dashboard surface appeared in the captured commit stream, so dashboard graph animation does not explain this capture. Some input occurred during the trace; this is not a controlled idle workload.

Shale calls `shale_shell_update()` from the output frame handler, which updates foreign-toplevel metadata. The wlroots title/app-ID setters send events and schedule a `done` notification even for unchanged strings. The captured redundant calls therefore confirm a compositor notification flood. The bar also redraws frequently, but this trace does not quantify how many of those redraws the flood caused versus real title or statistics changes.

The slower, simultaneous shell-surface commits are consistent with the two-second geometry refresh in `services/Shale.qml`. That cause was not isolated experimentally. The live Quickshell configuration differs from the repository copy, and files may have changed since the shell loaded them.

## Running versus rebuilt compositor

The live process, PID 5702, still holds an older, deleted executable inode:

- Running SHA-256: `6d36e4274185457694ec1f49e5f3c26c6389b360207bc88cb73e38f66e22e814`
- Rebuilt SHA-256: `ef87a27b4a26e19bb5559319ab46b6a5b76a5a282dcea9f6d1e15bb9f36855d0`

The checkout already contains equality guards in `shale_foreign_toplevel_update()` that suppress unchanged metadata setters. This tracing task did not introduce that fix. Rebuilding has not replaced the code executing in the existing session.

## Isolated checks

Three fresh instances of the rebuilt Shale binary ran with a static 1920 × 1080 SHM client, live blur enabled, compositor opacity 1, and no Quickshell. After warm-up, each approximately one-second idle interval recorded **zero additional DRM render-engine time**. CPU ticks also did not increase, at the counter's 10 ms resolution. These short samples show that static-client rendering can stop; they do not establish full-session power consumption or quantify the notification fix's benefit.

`meson test -C build-release --print-errorlogs wayland_foreign-idle` passed. The test checks that rendering 30 frames does not resend unchanged title, app-ID, or done events, verifies a real title change is delivered, then checks another 30 frames.

The next full-session comparison requires loading the rebuilt compositor in a new session and repeating the surface/GPU measurements with quiet clients. The existing desktop was left running.
