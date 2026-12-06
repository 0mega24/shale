# Known issues (tools and workflow)

Gotchas for agents: build, test, tooling. Product bugs and debt go in bd.

- Headless contracts in a sandbox can fail with `no DRM FD available`. Use `WLR_RENDERER_FORCE_SOFTWARE=1` outside the sandbox.
- `.gitignore` hides `.claude/`, `/prd-*.md`, `/plan-*.md`, `docs/whats-next-plan-*.md` and `/temper.txt`. `git status` does not show them.
- SceneFX `main` after `b96cb6c` (commit `248f696`, gradients) moves `wlr_scene_rect.color` into `fill.solid_color`. Bumping the pin past it needs `src/fx.c` and the idle/session-lock tests ported first.
- clang-tidy is not on the Artix host PATH. Run `make lint` (it enters nix develop) (CI pins clang-tidy 21.1.6 from PyPI).
- The pre-push hook runs make check (make enters nix develop). Skip once with SHALE_SKIP_PREPUSH=1. Host and Nix use separate build dirs (build*/ vs build-nix*/).
- LeakSanitizer: `test/lsan.supp` holds upstream-library leaks only (wlroots 0.20.2 tablet pad groups). `make sanitize` sets LSAN_OPTIONS. Remove an entry after the upstream fix; never suppress a shale function.
- `contract_xwayland` / `contract_xwayland_startup` / `x11_tool_input_render` flake under CPU load (shale-37h, upstream wlroots 0.20.2). `xwayland_surface_associate()` runs from the Wayland side and blocks on X property replies; X events that arrive meanwhile stay in xcb's queue until more X traffic wakes the xwm. Signs: "XStep never entered the tree after it stopped being override-redirect", or a mapped X11 client missing from `query -T` or `query --windows` (XProbe, about 1 run in 20 under load). `test/x11_retry.sh` reruns only these three tests once and prints `RETRY <name>` (decisions 2026-12-06, shale-ill.2 and shale-7ak). Do not add other retries or test nudges. Upstream fix tracked in shale-t4k.
