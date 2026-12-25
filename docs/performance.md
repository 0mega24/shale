# Performance numbers

This page explains how to measure shale's performance and records the results so far, for contributors. `make bench` measures the
release build in a little over a minute. It is a report, not a gate.

```sh
make bench LOWPRIO=0
scripts/bench.py BEFORE_BUILD_DIR AFTER_BUILD_DIR   # in the Nix shell: two builds in one run
```

It uses the software renderer. `WLR_RENDERER_FORCE_SOFTWARE=0` selects the GPU, and `WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N>`
selects one GPU. The session is headless and has its own runtime folder, so a running session does not notice it.

The Nix shell sets the Mesa paths, and overrides yours. The NVIDIA driver needs its own paths, set inside the shell:

```sh
nix develop -c env WLR_RENDERER_FORCE_SOFTWARE=0 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N> \
  LD_LIBRARY_PATH=/run/opengl-driver/lib GBM_BACKENDS_PATH=/run/opengl-driver/lib/gbm \
  __EGL_VENDOR_LIBRARY_FILENAMES=/run/opengl-driver/share/glvnd/egl_vendor.d/10_nvidia.json \
  make test-render   # or make bench LOWPRIO=0
```

| Number | Meaning |
|---|---|
| Main thread, ms per frame | CPU time of the main thread for each rendered frame: shale's own work, and the part of the renderer that runs there |
| All threads, ms per frame | The same, including the renderer threads. With the software renderer this is mostly the drawing |
| Wakeups, CPU, process starts, frames | Counted over one minute in which nothing changes. A new thread counts as a process start |
| Memory and open files | Before and after 500 windows, measured after 50 windows that fill the caches |

**Test scene.** Windows at 90 % opacity with blur, five per subspace, on each monitor in turn. Each monitor shows its first subspace.
On each monitor, one window draws new content at every frame callback. Each scene is drawn in 12 turns, and the fastest turn counts.

**Not measured:** the time from a key press to an updated bar, because the bar is a separate program.

## What each effect costs the GPU

```sh
make bench LOWPRIO=0 ARGS=--effects
```

This takes about a minute, on the release build. Five tiled windows lie under a floating window, on a 2560x1440 monitor. One window
draws, either all of it or 8x16 pixels. The table has a row for each effect, one for all effects together, and one for the
`usual profile` (opacity 0.9, corners 12, border 2, blur). Shale shows blur only behind a window that is not opaque, so compare the
blur rows with the opacity row.

Two more rows record a 3840x2160 monitor with ext-image-copy-capture, one of them while another window has the rule
`private = "hide"`. Shale then draws what is behind that window and copies what changed in each frame: the difference between the
two rows is the cost of both steps. In both rows the recorder reads the image into memory, which is most of their main thread time.

The [zoom](monitors.md#zoom) has rows at levels 2 and 8, one where the window draws and one where only the pointer moves. A frame
then has a second pass, which fills the monitor with the zoomed area. Compare the first row with the `nothing` row. The second has
no such comparison row: without zoom, a moving pointer needs no frame of its own.

| Column | Meaning |
|---|---|
| GPU, ms per frame | `GL_EXT_disjoint_timer_query` around shale's render pass, the median frame of a turn. The upload of the new content is not included |
| Pixels damaged | `damage_px` of `query --perf`: what shale asks to redraw |
| Pixels drawn | The area of everything the pass draws, including each blur step. A pixel counts each time it is drawn |
| Main thread, ms per frame | As above, but including the work of the timer. For the cost of shale itself, use `make bench` |

The timer is `test/support/gpu_time.c`, which the script preloads. It is not installed. The script stops when the driver has no such
timer, or when a frame does not have exactly one render pass (two with the copy for a recorder or with zoom).

**Checking a result:**

- Run it twice: the GPU times must agree within 10 %, and the pixel counts must be identical.
- The `usual profile` also runs at 1280x720. Its GPU time must fall with the pixels drawn.
- A GPU with little work lowers its clock, which makes each frame slower. Lock the clock for the run (`nvidia-smi -lgc MHZ`, reset
  with `nvidia-smi -rgc`, both as root), and run no other work on that GPU.

With the software renderer the times are CPU times: good for testing the script, not for a result.

**A row that costs nothing extra** can be correct: new content does not redraw the border or the shadow, because they lie outside it.

**Checking that the output looks the same.** Draw each effect at scale 1, 1.25, 1.5, 1.75 and 2 before and after the change, and
compare:

```sh
make pictures ARGS=/tmp/before   # 50 images in half a minute
make pictures ARGS=/tmp/after
scripts/pictures.py --compare /tmp/before /tmp/after   # in the Nix shell
```

On the software renderer (`WLR_RENDERER_FORCE_SOFTWARE=1`), the same build produces the same pixels every time. Each frame is drawn
in full, so a damage bug does not show here: `small_damage` is the test for that. The windows have opacity 0.5 instead of 0.9, so
more of the blur shows through.

### RTX 5060, 2026-12-24

An otherwise idle GPU, NVIDIA driver, main at 2145b381, the second of two runs. No monitor is in HDR mode. The monitor is
2560x1440, the floating window 1280x864 and a tile 1280x1440.

| Effect | Whole window draws: GPU, ms | Pixels drawn | Main thread, ms | 8x16 pixels change: GPU, ms | Pixels drawn |
|---|---|---|---|---|---|
| nothing | 0.012 | 1,105,920 | 1.401 | 0.003 | 128 |
| border | 0.012 | 1,093,920 | 1.411 | 0.003 | 128 |
| corners | 0.012 | 1,106,496 | 1.551 | 0.003 | 128 |
| shadow | 0.012 | 1,105,920 | 1.317 | 0.003 | 128 |
| dim | 0.021 | 2,211,840 | 1.372 | 0.003 | 256 |
| opacity | 0.043 | 3,317,760 | 1.592 | 0.005 | 384 |
| opacity, cached blur | 0.062 | 5,529,600 | 1.486 | 0.007 | 640 |
| opacity, live blur | 0.062 | 5,529,600 | 1.750 | 0.008 | 640 |
| all | 0.082 | 7,172,000 | 1.404 | 0.008 | 768 |
| usual profile | 0.064 | 5,461,349 | 1.499 | 0.009 | 640 |
| usual profile, a tile draws | 0.156 | 9,478,742 | 2.280 | 0.005 | 384 |
| usual profile, on 1280x720 | 0.018 | 1,348,965 | 0.562 | 0.009 | 640 |
| zoom 2 | 0.047 | 4,792,320 | 1.607 | – | – |
| zoom 2, only the pointer moves | 0.035 | 3,686,400 | 0.482 | – | – |
| zoom 8 | 0.047 | 4,792,320 | 1.455 | – | – |
| zoom 8, only the pointer moves | 0.035 | 3,686,400 | 0.613 | – | – |
| recorded at 3840x2160 | 0.022 | 2,488,320 | 33.243 | 0.002 | 128 |
| recorded at 3840x2160, and another window has `private = "hide"` | 0.052 | 4,992,770 | 31.579 | 0.010 | 256 |

- The `usual profile` takes 0.06 ms of GPU time per frame, and a frame at 144 Hz has 6.9 ms.
- A blur keeps its image, so new content in the window above it does not redraw the blur. A tile lies under the floating window,
  whose blur has to follow the tile: that is the most expensive row.
- In the recorded rows, the main thread reads the whole image into memory for this recorder
  ([known issue](known-issues.md#wlroots-and-drivers)).
- Do not compare rows below 0.02 ms: the timer has steps of about 0.004 ms.
- HDR costs nothing while it is off: before HDR support was added, every GPU time was the same within 0.001 ms. A monitor in HDR
  mode needs one more pass over all its pixels in each frame that shale draws. That pass is not measured yet.

### Private windows during a recording, 2026-12-24

While a [private window](windows.md#private-windows) is on the monitor, shale draws a second image for a recorder. Software
renderer on a 16-core machine, recorded at 3840x2160, in ms of rendering per frame:

| Effects | The private window is | A black box in its place | `"hide"` | `"black"` |
|---|---|---|---|---|
| nothing | a tile, while another window draws | 2.7 | 2.9 | 2.8 |
| nothing | the window that draws | 1.9 | 4.8 | 3.9 |
| usual profile | a tile under the translucent window that draws | 9.0 | 11.9 | 12.7 |
| usual profile | the translucent window that draws | 8.6 | 15.9 | 18.4 |

As long as something records, the main thread takes up to 1.1 ms more, and shale needs one more monitor-sized buffer that contains
the blurs. Without a recording it costs nothing.

### The renderer of shale against SceneFX, 2026-12-23

Before it had its own renderer, shale drew with SceneFX. The same RTX 5060, two builds in alternating turns, while other work used
96 % of the GPU:

| Effect | What changes | GPU with SceneFX, ms | GPU now, ms | Pixels with SceneFX | Pixels now |
|---|---|---|---|---|---|
| nothing | the window | 0.017 | 0.016 | 1,105,920 | 1,105,920 |
| opacity, cached blur | the window | 0.106 | 0.066 | 5,529,600 | 5,529,600 |
| opacity, live blur | the window | 0.335 | 0.064 | 11,266,559 | 5,529,600 |
| usual profile | the window | 0.359 | 0.070 | 11,183,305 | 5,461,245 |
| usual profile | 8x16 pixels of the window | 0.129 | 0.010 | 852,790 | 640 |
| usual profile | a tile | 0.288 | 0.164 | 10,089,245 | 9,484,706 |

### Memory of the blurs

The `usual profile` uses 27 MiB at 2560x1440 and 61 MiB at 3840x2160, and nothing while its blurs are hidden. The maximum:

| Monitor size | 1 monitor | 2 monitors | 3 monitors |
|---|---|---|---|
| 2560x1440 | 161 MiB | 193 MiB | 226 MiB |
| 3840x2160 | 202 MiB | 275 MiB | 349 MiB |

This is 128 MiB for the blurs of all windows and bars together, which is the limit, plus 33 MiB or 74 MiB per monitor for its
background with and without blur and the smaller blur steps.

## Comparison with other compositors

```sh
make compare LOWPRIO=0 ARGS="--gpu /dev/dri/renderD129"
```

This takes about 7 minutes, one of them idle. sway and swayfx are the versions from nixpkgs in `flake.lock`; the script fetches them
from the cache. Plain shale is compared with sway, and shale with effects with swayfx. All four run at the same time, headless, each
with its own runtime folder and a clean environment, and draw in turns. The tiles form a grid of equal size, with a floating window
of half the monitor's size in the middle and a wallpaper, all from shale's test client with the same buffers. On NVIDIA the script
uses the driver from `/run/opengl-driver` itself. It stops when another program is computing on the GPU.

A cell shows the fastest turn, and after `±` how far apart the fastest even and the fastest odd turn are. A difference smaller than
that is not a result. The list at the end shows every row in which shale costs more.

| Number | Meaning |
|---|---|
| Main thread and all threads, ms per frame | CPU time of the compositor for each new content, including the buffer upload |
| GPU, ms per frame | As [above](#what-each-effect-costs-the-gpu); the upload is not included. The windows can fall into groups that are drawn in separate passes: the same pixels in more passes, and small passes cost less per pixel. Such a turn is repeated. Where it always happens, the row says `in groups`, gives the passes per frame, and is not a comparison |
| Pixels drawn | Everything that the passes of a frame draw, counting each pixel each time. The script stops when there are fewer passes than contents |
| Missed at 144 and 60 Hz | Out of a hundred frames, those whose work from the frame event to the next callback took longer than one refresh period. A headless monitor does not wait for the GPU, so this covers the CPU side only: check the GPU time too |
| Idle minute | Wakeups of all threads, and CPU time, with 30 tiles |
| Memory | PSS of the compositor. What the driver keeps on the GPU is not included |
| To the socket, to its first answer | Time from program start. A client can connect before the compositor is ready, so the first answer is the number that counts |
| Key to focus, open a window, key to the Overview | Time until another program has the image with the change. Its copy of the whole monitor is included, and is the same work for all four. Every window draws before each measurement |
| Key to focus, GPU at rest | The same after 10 seconds without a frame, as after a pause of the user. An RTX 5060 has then lowered its memory clock from 14001 to 810 MHz, and all four take 4 to 6 ms longer |

Settings with the same value in both: border 2, no gaps, no title bars, no Xwayland, no animations. With effects: corners 12, opacity
0.9, shadow 20 in `#0000007F` without offset, blur with 3 passes and radius 5, noise 0.02, brightness 0.9, contrast 0.9 and
saturation 1.1.

**Differences without an equivalent setting:**

- `blur.tiled_backdrop` is `wallpaper` in shale, which is what swayfx always does for tiles. `blur.strength` has no swayfx setting
  and is at full strength.
- swayfx's `shadows_on_csd` is on, because swayfx treats shale's test client as one that draws its own decorations. Shale has no
  such setting.
- A shale key binding is a Lua function (the `key to focus` row) or a command (the row with `shalec`); sway has only its own
  commands.
- The Overview and Lua: sway has neither.
- At scale 1, sway samples the nearest pixel of a window, while shale always interpolates linearly. In software that is a third more
  work per pixel, and with `scale_filter linear` sway takes as long as shale. On the RTX 5060 both take the same time.
- shale's release build uses `-O3` with wlroots linked into the program. nixpkgs builds sway with `-O2`, `_FORTIFY_SOURCE` and
  wlroots as a shared library.
- sway runs with `--unsupported-gpu`, without which it does not start on the NVIDIA driver.
- bspwm is not included: it is for X11, has no headless backend, and draws nothing itself.

Without `--gpu`, the software renderer draws a few frames: a test of the script, not a result.

### RTX 5060, 2026-12-24

2560x1440 with 30 tiles and a floating window. shale 0.1.0, sway 1.12, swayfx 0.6.1, all on wlroots 0.20.3. Cells with two
numbers show CPU and GPU time, in ms per frame.

| Measurement | shale | sway | shale with effects | swayfx |
|---|---|---|---|---|
| The floating window draws | 0.99 and 0.010 | 2.1 and 0.010 | 1.4 and 0.056 | 11.4 and 9.4 |
| 8x16 pixels of it change | 0.15 and 0.004 | 0.24 and 0.004 | 0.23 and 0.005 | 10.1 and 9.5 |
| Every window draws | 6.2 and 0.042 | 8.2 and 0.042 | 6.6 and 0.31 | 20.7 and 11.7, in groups |
| Memory, MiB | 101 | 105 | 103 | 105 |
| Wakeups in an idle minute | 0 | 0 | 0 | 0 |
| Key to focus, ms | 2.9 | 3.3 | 3.0 | 12.9 |
| Key to focus, GPU at rest, ms | 7.8 ±83% | 8.4 ±22% | 7.7 | 17.9 |
| Open a window, ms | 24.8 | 25.5 | 24.9 | 27.6 |
| Start to first answer, ms | 84 | 96 | 82 | 209 |

- With 5 tiles, shale and sway take about the same as here, and swayfx takes 4.4 ms of CPU and 2.4 ms of GPU time for the floating
  window.
- At 3840x2160, every window drawing takes shale 15 to 16 ms of CPU time, sway 18 and swayfx 20 to 32, so all four miss frames at
  144 Hz. At 60 Hz only swayfx misses frames, 3 % with 30 tiles. With 5 tiles the GPU time is 0.093 ms in shale and 0.094 in sway.
  With 30 tiles all four draw in groups.
- Out of 60 turns with 5 tiles, sway's windows drew in two groups in 8 turns, and shale's in none. Such a sway turn adds up to 0.071
  to 0.075 ms, and is not a faster frame. The sampler, blending and work from before the pass change a pass of either compositor by
  2 % at most.
- Out of 200 window openings with 5 tiles, from rest and in turns, the median was 24.0 ms in shale, 26.3 in sway, 24.1 in shale with
  effects and 27.1 in swayfx (each with 95 % confidence within 1.4 ms); single openings took 12 to 36 ms. The client draws for 14
  to 15 ms of that. Out of 100 openings at a random point of a running frame clock, all four took 21 to 24 ms, which is no
  difference. Shale sends a window its size and its focus in the first configure, so a client that accepts this size draws once; in
  sway and swayfx it draws twice.
- Both blurs are live (`blur_xray` off, `blur.xray` false) with the settings above. For 8x16 new pixels, swayfx draws 21.6 million
  pixels and shale 640, because shale keeps a blur while what is below it does not change.
- The GPU time of swayfx does not follow its pixels: at 3840x2160 it draws more and takes less, 4.2 ms for the floating window. The
  GPU's clock can cause that, so use the pixels, not the ms, for the size of the difference.

Shale compiles its 12 shaders after the first frame, one every 20 ms, about 5 ms each. A window that opens in the first 0.3 s
compiles the shaders it needs itself: with blur and shadow, seven shaders in about 35 ms, once.

**Not measured:** other GPUs and drivers (AMD, Intel), real monitors with scanout and VRR, a real session with real programs, and
power use. Small CPU times vary by up to half from run to run.

## Comparing two builds

Pass both build folders to one run. They draw in turns, so other work on the machine affects both equally. Pass the same folder
twice to see how far the numbers of one build vary: a difference smaller than that is not a result.

## Frame time and idle, 2026-12-23

The release build on a 16-core machine, software renderer, two runs in one session while nothing else ran. The largest difference
between the runs is 6 %. While another build ran on the machine it was 20 %, so do not compare numbers from a busy machine.

| Monitors | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 0.665 and 0.638 | 9.94 and 9.89 |
| 1 | 30 | 0.709 and 0.671 | 10.12 and 9.97 |
| 3 | 5 | 0.726 and 0.741 | 12.37 and 12.10 |
| 3 | 30 | 0.604 and 0.606 | 9.14 and 9.24 |

One idle minute with 3 monitors and 30 windows: 0 wakeups, 0 ms of CPU time, 0 process starts, 0 frames. 500 windows opened and
closed: 52300 KiB before and after, 53 open files before and after.

The same build on an RTX 5060:

| Monitors | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 1.796 | 1.80 |
| 1 | 30 | 1.461 | 1.46 |
| 3 | 5 | 1.988 | 1.99 |
| 3 | 30 | 1.765 | 1.77 |

One idle minute: 0 wakeups, 0 ms of CPU time, 0 process starts, 0 frames. 500 windows opened and closed: 79508 KiB before and after,
71 open files before and after.

## EGL context release after shm uploads

An RTX 5060, two runs with 30 windows of 0.4 megapixels on average that no monitor shows, and that draw 880 times a second for the
open Overview. The EGL context is released after each upload (plain wlroots), or only once a given number of bytes was uploaded:

| The context is released | Thousand main-thread cycles per window frame | Memory after 4800 uploads that no monitor shows |
|---|---|---|
| after each upload | 4421, 4504 | 150, 150 MB |
| at the end of each turn | 3647, 3844 | 214, 222 MB |
| once per 16 MB | 2267, 2380 | 222, 206 MB |
| once per 64 MB | 1762, 1668 | 286, 278 MB |
| never | 1418, 1425 | 3 GB at 2400 uploads, where the test stops |

Shale uses 16 MB (`src/render/context.c`). `glFlush` frees nothing. `glFinish` once per 16 MB is as fast (2214, 2337) and needs
178 MB, but it would also wait for all other work on a busy GPU. Mesa's software renderer shows no difference.
