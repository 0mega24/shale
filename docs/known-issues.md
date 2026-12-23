# Known issues of the tools and dependencies

For whoever builds and tests shale. Bugs of shale itself go in issues.

## Build and test

- `no DRM FD available`, in a sandbox for example: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- The software renderer can crash in Mesa when it records a window whose width is no multiple of 8 pixels: the udmabuf
  allocator of wlroots does not align the rows, and llvmpipe reads them with aligned instructions. A test that records a
  window gives it such a width.
- `test/lsan.supp` is only for leaks in the dependencies. Remove an entry after the fix there, and never suppress a
  function of shale.
- `.gitignore` hides `.claude/`, `/prd-*.md` and `/plan-*.md`, so `git status` does not show them.

## wlroots and SceneFX

- **SceneFX after `b96cb6c`** (`248f696`, gradients) moves `wlr_scene_rect.color` into `fill.solid_color`. A newer pin
  needs `src/fx.c` and the idle and session-lock tests changed first.
- **X11 windows that do not appear.** Before 0.20.3 the xwm of wlroots loses a window now and then. 0.20.3 still leaves
  events in the queue of xcb until other X traffic comes (`x11_event_handler` in `xwayland/xwm.c`), so shale wakes the xwm
  (`wake_xwm` in `src/xwayland.c`). Remove that when wlroots reads the queue itself.
- **Drags.** Something dragged out of an X11 program does not arrive in a Wayland window: the support is a draft
  ([!841](https://gitlab.freedesktop.org/wlroots/wlroots/-/merge_requests/841)). Copy and paste works. Escape does not
  cancel a drag, because `drag_handle_keyboard_key` in `types/data_device/wlr_drag.c` drops every key. Release the button
  over an empty place.
