# Known issues of drivers and programs

What goes wrong around shale, and what helps. Bugs of shale itself are GitHub issues, but for [three](#bugs-of-shale) that this version has.

## Not checked on real hardware

This version of shale is tested on the software renderer and on one RTX 5060. Nobody has run it on Intel or AMD graphics, with a real
touchpad, pen or touch panel, for a full day of work, or on a monitor that shows HDR. The tests pretend these devices. If you try
one, an issue that says how it went helps, also when all is well.

## Bugs of shale

All three are of a workspace that is on several monitors as one canvas (`layout.span`):

- When you change the scale of one of them, a window can be on the wrong monitor until the next change, and then it jumps.
- When both monitors are unplugged and a third one of another height is connected, windows can stay out of sight until the next command.
- A floating window is out of sight while its own monitor is away and the other one is here.

## wlroots and drivers

- **A linear dmabuf of a program can show old pixels on NVIDIA**, when the CPU wrote it (udmabuf) and the data is still in the
  cache of the CPU: the card reads the RAM (RTX 5060, driver 620.73.04). A small EGL program without shale shows it too, 40 of
  40 times, and never when the program flushes the cache first. `DMA_BUF_IOCTL_SYNC` does not help. The test client flushes.
- **Without a GPU shale can crash, about once in some thousand starts**, at its end or when a monitor goes. A thread of llvmpipe,
  the software renderer of Mesa, still uses a fence that the other thread has freed (`lp_fence_signalled` in
  `src/gallium/drivers/llvmpipe/lp_fence.c` reads without the mutex, Mesa 26.3.2), and writes into memory that shale has by then.
  `LP_NUM_THREADS=0` in the environment of shale helps: it then draws without these threads. A GPU does not have this.
- **HDR has not been seen on a real HDR monitor.** On an RTX 5060 the kernel gets the right mode, colors and brightness for the
  desktop and for a film, and nothing is refused. Whether the picture is right on the glass is open. With the driver of
  NVIDIA shale also cannot read back how many bits the link has.
- **No hardware cursor on a second card from NVIDIA.** The cursor plane of NVIDIA takes linear buffers only, and its
  renderer cannot draw into them, so shale lets the CPU copy the pointer (`src/render/fx/cursor.c`). With two cards wlroots
  copies the pointer to the second one itself (`drm_connector_set_cursor` in `backend/drm/drm.c`) and finds no format there:
  each move of the pointer draws a frame on its monitors. This is read from the source and not tested.
- **A program that records into shared memory costs shale much CPU time.** For each frame wlroots waits for the GPU and
  reads the whole picture (`copy_shm` in `types/wlr_ext_image_copy_capture_v1.c`): about 30 ms at 3840x2160 on an RTX 5060, and
  340 ms while other work kept that card busy. A recorder with dmabufs does not go this way.
- **A slow recorder does not slow down what is behind a private window** (`private = "hide"`). With ext-image-copy-capture wlroots
  does not tell when a recorder waits for a picture, only that it records, so what moves there makes frames at the rate of the
  monitor also for a recorder that takes one picture a second.
- **X11 windows that do not appear.** Before 0.20.3 the xwm of wlroots loses a window now and then. 0.20.3 still leaves
  events in the queue of xcb until other X traffic comes (`x11_event_handler` in `xwayland/xwm.c`), so shale wakes the xwm
  (`wake_xwm` in `src/window/xwayland.c`). Remove that when wlroots reads the queue itself.
- **An Xwayland that hangs holds shale for 10 to 12 s.** The xwm of wlroots waits for the answer of X inside the handling
  of an event, for a new window or property (`xcb_get_property_reply` in `xwm_handle_property_notify`, `xwayland/xwm.c`),
  and for room when its socket is full. shale then ends Xwayland with all X11 programs, and the rest goes on
  ([architecture](architecture.md#x11-windows)). A press that waits for X goes out after 2 s. Not covered are the few
  milliseconds in which the xwm starts: `xwm_get_resources` does not check the answer of xfixes, so an Xwayland that ends
  there takes shale with it, and one that hangs there holds it.
- **A frame refused with "Device or resource busy"** (i915, some an hour, in bursts, seen with an older version of shale). It is
  the next frame right after a flip, while no pointer shows on its plane of that monitor. wlroots then switches the plane off
  again in each commit (`plane_disable` in `backend/drm/atomic.c`). The kernel counts a plane without a monitor as busy
  (`fake_commit`, `drm_atomic_helper_setup_commit`) until its worker wakes after the flip
  (`drm_atomic_helper_wait_for_flip_done`), and the compositor hears of the flip at the same moment. If it commits before
  the worker runs, the commit is refused. No commit goes out while shale waits for a flip: wlroots refuses that by itself,
  with other words. This is read from the sources of wlroots 0.20.3 and Linux 6.18 and 7.3, and not proved on hardware.
  `vkms` shows it hardly ever, for it frees the plane before the flip.
  shale tries again after 1 ms, which is most likely in time. `shalec query --perf` has for each monitor how many frames were
  refused (`commits_refused`) and how often the next one came a refresh late (`refreshes_missed`). The log has a line for
  the first of each row, `the kernel is busy and refuses a commit`: what was in it, whether the plane was on, and how long ago
  the last flip was. One with the plane on has another cause than this.
  The next step, if refreshes are missed: never switch the plane off. A buffer of the pointer, parked just outside the
  left edge (`x = -width`), counts as visible for wlroots, so the plane keeps its monitor, and the kernel cuts it away. i915
  takes a pointer that is fully outside (`intel_check_cursor`). Other drivers are not read, and none is tried.
- **A second monitor of the same model that was never connected before, plugged in while a text console shows**, can take
  the windows of the first one. That needs two monitors whose EDID is the same, serial number included. After the console
  wlroots announces all monitors again, one by one (`scan_drm_connectors` in `backend/drm/drm.c`). If the new one comes first,
  it looks like the first monitor on another port. With two that shale has seen side by side the port tells them apart.
- **After a reset of the GPU a window can be missing or old** until its program draws: the program lost its own GL
  context and makes no new one, or it destroyed its last buffer and does not draw for a new size. A fullscreen Wayland
  window, the popup of an input method and the menu of a program with `xdg_wm_base` below version 3 are not asked when they
  have no buffer: what is below them shows. The Overview closes.
  Tested with a faked loss (`test/support/gpu_reset.c`), not with a crash of a driver.
- **After sleep the picture can be wrong on NVIDIA** until each window draws again, when the driver does not keep the video
  memory (`NVreg_PreserveVideoMemoryAllocations`). shale has no code for that. This is read from the sources and not tested.
- **Without a GPU, recording a window can end shale**, when the width or the height of the window is no multiple of 4. The fault is
  in the software renderer of Mesa (llvmpipe 26.3.2): it draws in blocks of 4x4 pixels, and wlroots makes its buffers without
  room for a whole last block (`render/allocator/udmabuf.c`). Record the monitor instead. A monitor needs such a size too, or
  shale can end without any recording: 1280x720 and 1920x1080 are fine, 1366x768 and 1680x1050 are not. With a GPU nothing of
  this happens. Repairs are open in [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots/-/merge_requests/5619) and in
  [Mesa](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/46267).
- **Without a GPU shale does not open as a window** inside another session: the log says `Failed to pick primary buffer format`, and no
  window comes. Without a monitor (`WLR_BACKENDS=headless`) it runs.
- **Drags.** Something dragged out of an X11 program does not arrive in a Wayland window: the support is a draft
  ([!841](https://gitlab.freedesktop.org/wlroots/wlroots/-/merge_requests/841)). Copy and paste works. Escape does not
  cancel a drag, because `drag_handle_keyboard_key` in `types/data_device/wlr_drag.c` drops every key. Release the button
  over an empty place. A pen drags as the pointer, and the program hears that the pen is up: Qt 6 ends its drag then,
  GTK 4 does not. An X11 window of GTK 4 takes no text from a Wayland program: wlroots offers it as `UTF8_STRING` and
  `TEXT` (`xwm_mime_type_to_atom` in `xwayland/selection/selection.c`), and GTK 4 wants `text/plain;charset=utf-8`.
  Under mutter, which sends the names as they are, the drop arrives.

## Programs

- **Firefox can stay too wide** in a narrow tile after quick moves to a monitor with scale 2 (162.0.1, 5 of 18 runs): it
  answers the new size while its own minimum is still too high, and does not shrink when that drops. The tile clips it.
  Its next size repairs it: resize the tile or move the window.
- **A window that gets wider and lower at once**, or narrower and higher, as in a swap of unequal tiles, shows what is behind it in
  one corner while it moves: neither its old nor its new picture reaches there.
- **Firefox can be black in part** for one to three frames when it gets larger. Its first picture in the new size has only the
  old part, and it calls all of it opaque. The rest comes about 50 ms later. An animation hides most of it.
- **Minecraft and other programs of GLFW can start in fullscreen on the wrong monitor.** On Wayland such a program
  does not know where its window will be, and names a monitor before the window shows. Minecraft 1.20.1 takes the
  first `wl_output`, so shale makes `monitor.primary` the first one when it starts. It is not the first when it was
  plugged in or chosen later: a new order would take the other monitors away from every program, and bars would close.
  With monitors of different sizes Minecraft can also choose the bigger one. Move the window after that: `shalec node
  -m`. A window that shows already stays on its monitor.
- **The view of a game on X11 jumps once** when its window moves: X keeps the pointer where it was, at the edge of the window.
- **An X11 game that loses the focus and gets it back within a frame** counts its own warp as motion: use `node -m MONITOR -f`.
- **A window with very many subsurfaces costs CPU**, because shale looks at all of them for each one (`apply_content_node`): when
  all commit, 40 take 0.25 ms and 160 take 2.5 ms (debug build).

## Build and test

- `no DRM FD available`, in a sandbox for example: set `WLR_RENDERER_FORCE_SOFTWARE=1`.
- Tests that record a window, or give a monitor another mode, need sizes that are a multiple of 4: the software renderer
  [can crash](#wlroots-and-drivers) with others.
- `test/support/lsan.supp` is only for leaks in the dependencies. Remove an entry after the fix there, and never suppress a
  function of shale.
