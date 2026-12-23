# Known issues (tools and workflow)

Gotchas for contributors and agents: build, test, tooling. Product bugs and debt go in issues.

- The fail-closed session lock is not validated on physical outputs. Source and contract tests pass, but swaylock and hyprlock were not crashed on real hardware, so desktop cover and input and capture lock are unproven through hotplug and client death. Tracked in shale-y41.1 (P0). No workaround: do not rely on the lock as a security boundary yet.
- Headless contracts in a sandbox can fail with `no DRM FD available`. Use `WLR_RENDERER_FORCE_SOFTWARE=1` outside the sandbox.
- With the software renderer, a window capture whose width is not a multiple of 8 pixels can crash the compositor in Mesa. The udmabuf allocator of wlroots does not align the rows (`TODO: align?` in `render/allocator/udmabuf.c`), and llvmpipe reads them with aligned instructions. A GPU gets its buffers from GBM. A test that records a window gives it such a width.
- `.gitignore` hides `.claude/`, `/prd-*.md`, `/plan-*.md`, `docs/whats-next-plan-*.md` and `/temper.txt`. `git status` does not show them.
- SceneFX `main` after `b96cb6c` (commit `248f696`, gradients) moves `wlr_scene_rect.color` into `fill.solid_color`. Bumping the pin past it needs `src/fx.c` and the idle/session-lock tests ported first.
- clang-tidy may not be on the host PATH. Run `make lint` (it enters nix develop) (CI pins clang-tidy 21.1.6 from PyPI).
- The pre-push hook runs make check (make enters nix develop). Skip once with SHALE_SKIP_PREPUSH=1. Host and Nix use separate build dirs (build*/ vs build-nix*/).
- LeakSanitizer: `test/lsan.supp` holds upstream-library leaks only (wlroots 0.20.2 tablet pad groups). `make sanitize` sets LSAN_OPTIONS. Remove an entry after the upstream fix; never suppress a shale function.
- Use wlroots 0.20.3 or newer. On 0.20.2 an X11 window sometimes never appears (upstream fix ee497c4c, "xwm: fix association/map race"). 0.20.3 does not fix all of it: events in the queue of xcb are not read until other X traffic comes (`x11_event_handler` in `xwayland/xwm.c`). Shale wakes the xwm for these (`wake_xwm` in `src/xwayland.c`, shale-9yg). Remove that when wlroots reads the queue itself.
