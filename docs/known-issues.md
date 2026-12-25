# Known issues

This page lists known problems around shale, mostly in drivers, wlroots and applications, with their workarounds. Each entry
gives the symptom first, then the workaround, then the cause. Bugs in shale itself are tracked as GitHub issues; the one known in
this release is listed under [Bugs in shale](#bugs-in-shale).

## Hardware coverage

The automated tests run on the software renderer, and selected features were also tested on one RTX 5060. Since 25 December 2026 the
maintainer has used shale for daily work on a laptop with Intel Iris Xe graphics and on a desktop with an NVIDIA GPU. Shale has
not been run on AMD graphics, with a physical pen or touchscreen, or on an HDR monitor; the tests simulate these devices. If you
try one of them, please open an issue with the result, even if everything works.

## Bugs in shale

- **A canvas that spans several monitors can show a different part after its monitors return.** With one canvas over several
  monitors (`layout.span`), a command run while one of the monitors is disconnected keeps the view that it selected. When all
  monitors are back, they can show another part of the canvas than before.
  Workaround: focus a window; the focus brings it into view. No window is lost.

## wlroots and drivers

- **On NVIDIA, a window can show stale pixels.** This happens when an application writes a linear dmabuf with the CPU
  (udmabuf) and the data is still in the CPU cache.
  Workaround: the application must flush the CPU cache before it submits the buffer, as shale's test client does.
  `DMA_BUF_IOCTL_SYNC` does not help.
  Cause: the GPU reads RAM, not the CPU cache (RTX 5060, driver 620.73.04). A small EGL program without shale shows the problem
  40 times out of 40, and never when it flushes the cache first.
- **Without a GPU, shale can crash when it exits or a monitor is removed**, roughly once in several thousand starts.
  Workaround: set `LP_NUM_THREADS=0` in shale's environment, so that the software renderer draws without its worker threads.
  With a GPU this does not happen.
  Cause: a thread of llvmpipe, Mesa's software renderer, still uses a fence that another thread has freed, and writes into memory
  that shale owns by then (`lp_fence_signalled` in `src/gallium/drivers/llvmpipe/lp_fence.c` reads without the mutex, Mesa
  26.3.2).
- **HDR has not been checked on a physical HDR monitor.** On an RTX 5060 the kernel receives the right mode, colors and
  brightness for the desktop and for a video, and rejects nothing. Whether the image on the panel is correct is still open.
  With the NVIDIA driver, shale also cannot read back the link's bit depth.
- **On a second NVIDIA GPU there is no hardware cursor, and every pointer movement renders a frame** on that GPU's monitors.
  Workaround: none known.
  Cause: NVIDIA's cursor plane accepts only linear buffers, which its renderer cannot draw into, so shale copies the pointer with
  the CPU (`src/render/fx/cursor.c`). With two GPUs, wlroots copies the pointer to the second one itself
  (`drm_connector_set_cursor` in `backend/drm/drm.c`) and finds no usable format there. This comes from reading the source and
  has not been tested.
- **An application that records into shared memory costs shale a lot of CPU time:** about 30 ms per frame at 3840x2160 on an
  RTX 5060, and 340 ms while other work kept that GPU busy.
  Workaround: use a recorder that captures into dmabufs.
  Cause: for each frame, wlroots waits for the GPU and reads back the whole image (`copy_shm` in
  `types/wlr_ext_image_copy_capture_v1.c`).
- **A slow recorder does not slow down what is behind a private window** (`private = "hide"`). Content that moves there renders
  frames at the monitor's refresh rate, even for a recorder that captures one frame per second.
  Cause: with ext-image-copy-capture, wlroots reports only that a recorder is active, not when it waits for a frame.
- **X11 windows sometimes do not appear.** Before 0.20.3, the wlroots X11 window manager (xwm) occasionally loses a window.
  Workaround in shale: shale wakes the xwm itself (`wake_xwm` in `src/window/xwayland.c`). Remove this when wlroots reads the
  queue on its own.
  Cause: 0.20.3 still leaves events in the xcb queue until other X traffic arrives (`x11_event_handler` in `xwayland/xwm.c`).
- **A hung Xwayland freezes shale for 10 to 12 seconds.** Shale then ends Xwayland and all X11 applications; Wayland
  applications keep running ([architecture](architecture.md#x11-windows)). A key or button press that waits for X is delivered
  after 2 s.
  Cause: the wlroots xwm waits for X's reply inside event handling, for a new window or property (`xcb_get_property_reply` in
  `xwm_handle_property_notify`, `xwayland/xwm.c`), and for room when its socket is full.
  Not covered: the few milliseconds in which the xwm starts. `xwm_get_resources` does not check the xfixes reply, so an Xwayland
  that exits at that moment takes shale with it, and one that hangs then freezes it.
- **On Intel graphics a frame is occasionally refused with "Device or resource busy"**, several times an hour and in bursts, so a
  frame can come one refresh late. This was seen with an older version of shale (i915).
  Workaround in shale: shale retries after 1 ms, which is most likely in time.
  To report it: `shalec query --perf` shows for each monitor how many commits failed (`commits_refused`) and how often the next
  frame showed later than the next refresh (`refreshes_missed`). The log has a line for the first refusal of each burst, `the kernel is busy
  and refuses a commit`, with what the commit contained, whether the cursor plane was on, and how long ago the last page flip
  was. A refusal with the cursor plane on has a different cause from this one.
  Cause: in the first commit after a page flip, while no pointer shows on that monitor's cursor plane, wlroots disables the plane
  again. The kernel treats the plane as busy until its commit worker runs after the flip, and if shale commits before that, the
  commit is refused. This comes from reading the sources of wlroots 0.20.3 and Linux 6.18 and 7.3, and is not proven on
  hardware. [Architecture](architecture.md#busy-cursor-plane-on-i915) has the details and an untested workaround.
- **A second monitor of the same model, never connected before, can take over the first one's windows** when it is plugged in
  while a text console (TTY) shows. This needs two monitors with identical EDIDs, serial number included. Two monitors that
  shale has already seen side by side are told apart by their ports.
  Cause: after the console, wlroots announces all monitors again, one by one (`scan_drm_connectors` in `backend/drm/drm.c`). If
  the new one comes first, it looks like the first monitor on another port.
- **After a GPU reset, a window can be missing or outdated until its application draws again.** This happens when the
  application lost its own GL context and does not create a new one, or destroyed its last buffer and does not draw for a new
  size. A fullscreen Wayland window, an input method popup, and a menu of an application with `xdg_wm_base` below version 3 are
  not asked to redraw when they have no buffer, so what is below them shows. The Overview closes.
  Tested with a simulated loss (`test/support/gpu_reset.c`), not with a driver crash.
- **On NVIDIA, the image can be wrong after suspend until each window draws again**, when the driver does not preserve video
  memory (`NVreg_PreserveVideoMemoryAllocations`). Shale has no code for this case. This comes from reading the sources and has
  not been tested.
- **Without a GPU, recording a window can crash shale** when the window's width or height is not a multiple of 4. A monitor's
  width and height must be multiples of 4 as well, or shale can crash even without a recording: 1280x720 and 1920x1080 are fine,
  1366x768 and 1680x1050 are not.
  Workaround: record the monitor instead of the window. With a GPU none of this happens.
  Cause: Mesa's software renderer (llvmpipe 26.3.2) draws in blocks of 4x4 pixels, and wlroots allocates its buffers without
  room for a whole last block (`render/allocator/udmabuf.c`). Fixes are open in
  [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots/-/merge_requests/5619) and in
  [Mesa](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/46267).
- **Without a GPU, shale does not open as a window inside another session.** It reports that it cannot render there, and exits.
  Workaround: run it without a monitor (`WLR_BACKENDS=headless`).
- **Drag and drop has several gaps:**
  - Something dragged out of an X11 application does not arrive in a Wayland window, because wlroots' support is a draft
    ([!841](https://gitlab.freedesktop.org/wlroots/wlroots/-/merge_requests/841)). Copy and paste works.
  - Escape does not cancel a drag, because `drag_handle_keyboard_key` in `types/data_device/wlr_drag.c` drops every key.
    Release the button over an empty area instead.
  - A pen drags as the pointer, and the application is told that the pen is lifted. Qt 6 ends its drag then; GTK 4 does not.
  - A GTK 4 X11 window does not accept text dropped from a Wayland application. wlroots offers it as `UTF8_STRING` and `TEXT`
    (`xwm_mime_type_to_atom` in `xwayland/selection/selection.c`), and GTK 4 expects `text/plain;charset=utf-8`. Under mutter,
    which passes the names through unchanged, the drop arrives.

## Applications

- **Firefox can stay too wide in a narrow tile** after quick moves to a monitor with scale 2 (Firefox 162.0.1, 5 of 18 runs). The
  tile clips it.
  Workaround: resize the tile or move the window; Firefox's next size fixes it.
  Cause: Firefox accepts the new size while its own minimum size is still too large, and does not shrink when the minimum drops.
- **A window that becomes wider and shorter at once**, or narrower and taller, as when two unequal tiles swap, briefly shows the
  background in one corner while it moves.
  Cause: neither its old nor its new image covers that corner.
- **Firefox can be partly black for one to three frames when it grows.** An animation hides most of it.
  Cause: its first frame at the new size contains only the old area but is marked fully opaque. The rest arrives about 50 ms
  later.
- **Minecraft and other GLFW applications can start fullscreen on the wrong monitor.**
  Workaround: move the window afterwards with `shalec node -m`. A window that is already showing stays on its monitor.
  Cause: on Wayland such an application does not know where its window will be, and picks a monitor before the window shows.
  Minecraft 1.20.1 picks the first `wl_output`, so shale announces the `monitor.primary` monitor first at startup. A monitor
  connected or made primary later is not first: reordering would remove the other monitors from every application, and bars
  would close. With monitors of different sizes, Minecraft can also pick the larger one.
- **The view in an X11 game jumps once when its window moves.**
  Cause: X keeps the pointer where it was, at the window's edge.
- **An X11 game that loses the focus and regains it within one frame** treats its own pointer warp as motion.
  Workaround: move it with `node -m MONITOR -f`.
- **A window with very many subsurfaces costs CPU time:** when all of them commit, 40 take 0.25 ms and 160 take 2.5 ms (debug
  build).
  Cause: shale checks all subsurfaces for each one (`apply_content_node`).

## Build and test

- `no DRM FD available`, for example in a sandbox: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- Tests that record a window, or give a monitor another mode, need sizes that are a multiple of 4; with other sizes the software
  renderer [can crash](#wlroots-and-drivers).
- `test/support/lsan.supp` is only for leaks in dependencies. Remove an entry once the dependency is fixed, and never suppress a
  function of shale.
