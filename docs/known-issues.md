# Known issues (tools and workflow)

Gotchas for contributors and agents: build, test, tooling. Product bugs and debt go in issues.

- The fail-closed session lock is not validated on physical outputs. Source and contract tests pass, but swaylock and hyprlock were not crashed on real hardware, so desktop cover and input and capture lock are unproven through hotplug and client death. Tracked in shale-y41.1 (P0). No workaround: do not rely on the lock as a security boundary yet.
- Headless contracts in a sandbox can fail with `no DRM FD available`. Use `WLR_RENDERER_FORCE_SOFTWARE=1` outside the sandbox.
- `.gitignore` hides `.claude/`, `/prd-*.md`, `/plan-*.md`, `docs/whats-next-plan-*.md` and `/temper.txt`. `git status` does not show them.
- SceneFX `main` after `b96cb6c` (commit `248f696`, gradients) moves `wlr_scene_rect.color` into `fill.solid_color`. Bumping the pin past it needs `src/fx.c` and the idle/session-lock tests ported first.
- clang-tidy may not be on the host PATH. Run `make lint` (it enters nix develop) (CI pins clang-tidy 21.1.6 from PyPI).
- The pre-push hook runs make check (make enters nix develop). Skip once with SHALE_SKIP_PREPUSH=1. Host and Nix use separate build dirs (build*/ vs build-nix*/).
- LeakSanitizer: `test/lsan.supp` holds upstream-library leaks only (wlroots 0.20.2 tablet pad groups). `make sanitize` sets LSAN_OPTIONS. Remove an entry after the upstream fix; never suppress a shale function.
- The Xwayland tests (`contract_xwayland`, `contract_xwayland_startup`, `x11_tool_input_render`, `x11_overlay_input_render`, `x11_popup_lifecycle`, `screenshot_workflow`) flake under CPU load (shale-37h, upstream wlroots 0.20.2). `xwayland_surface_associate()` runs from the Wayland side and blocks on X property replies; X events that arrive meanwhile stay in xcb's queue until more X traffic wakes the xwm. Signs: "XStep never entered the tree after it stopped being override-redirect", or a mapped X11 client missing from `query -T` or `query --windows` (XProbe, about 1 run in 20 under load). `test/x11_retry.sh` reruns only these six tests once and prints `RETRY <name>` (decisions 2026-12-06: shale-ill.2, shale-7ak, shale-tzy.1.9; CI hit the stall in most runs once it ran the pixel tests). Do not add other retries or test nudges. Upstream fix tracked in shale-t4k.
