# Performance numbers

`make bench` measures the release build in a little over a minute. It is a report, not a gate.

```sh
make bench LOWPRIO=0
scripts/bench.py BEFORE_BUILD_DIR AFTER_BUILD_DIR   # in the Nix shell: two builds in one run
```

It uses the software renderer. `WLR_RENDERER_FORCE_SOFTWARE=0` takes the GPU, and
`WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N>` picks one. The session is headless and has its own
runtime folder, so a live session does not notice it.

The Nix shell sets the paths of Mesa, also over yours. NVIDIA needs its own, set inside the shell:

```sh
nix develop -c env WLR_RENDERER_FORCE_SOFTWARE=0 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N> \
  LD_LIBRARY_PATH=/run/opengl-driver/lib GBM_BACKENDS_PATH=/run/opengl-driver/lib/gbm \
  __EGL_VENDOR_LIBRARY_FILENAMES=/run/opengl-driver/share/glvnd/egl_vendor.d/10_nvidia.json \
  make test-render   # or make bench LOWPRIO=0
```

| Number | What it is |
|---|---|
| Main thread, ms per frame | CPU time of the main thread for each rendered frame: the work of shale itself, and the part of the renderer that runs there |
| All threads, ms per frame | The same with the threads of the renderer. With the software renderer this is mostly the drawing |
| Wakeups, CPU, process starts, frames | Of one minute in which nothing changes. A thread counts as a process start |
| Memory and open files | Before and after 500 windows, after 50 that fill the caches |

**The scene.** Windows of 90 % opacity with blur, five to a subspace, on all monitors in turn. Each
monitor shows its first subspace. One window of each monitor draws new content at each frame callback.
Every scene draws in 12 turns, and its fastest turn counts.

**Not measured:** the time from a key press to an updated bar, which is a program of its own.

## What each effect costs the GPU

```sh
make bench LOWPRIO=0 ARGS=--effects
```

About a minute, on the release build. Five tiled windows lie under a floating one, on a monitor of 2560x1440. One
window draws, all of it or 8x16 pixels, and the table has a row for each effect, for all of them, and for the usual
profile (opacity 0.9, corners 12, border 2, blur). Shale shows blur only behind a window that is not opaque, so
compare the blur rows with the opacity row.

Two more rows record a monitor of 3840x2160 with ext-image-copy-capture, one of them while another window has the
rule `private = "hide"`. Shale then draws what is behind that window, and copies what changed in each frame: the difference
of the two rows is the cost of both. The recorder reads the picture into memory in both, which is most of their main thread time.

The [zoom](monitors.md#zoom) has rows at level 2 and 8, with the window that draws and with a pointer
that moves. A frame then has a second pass, which fills the monitor with the crop. Compare the first with
the row of `nothing`. The second has no such row: without the zoom a moving pointer needs no frame of its own.

| Column | What it is |
|---|---|
| GPU, ms per frame | `GL_EXT_disjoint_timer_query` around our render pass, the median frame of a turn. The upload of the new content is not in it |
| Pixels damaged | `damage_px` of `query --perf`: what shale asks for |
| Pixels drawn | The area of all that the pass draws, with each step of the blur. A pixel counts each time |
| Main thread, ms per frame | As above, but with the work of the timer. For the cost of shale itself take `make bench` |

The timer is `test/support/gpu_time.c`, which the script preloads. It is not installed, and the script stops when the driver
has no such timer or when a frame has not exactly one render pass (two with the copy for a recorder or with the zoom).

**Is the number right?**

- Run it twice: the GPU times must agree within 10 %, and the pixels must be the same.
- The usual profile is also there on 1280x720. Its GPU time must fall with the pixels drawn.
- A GPU with little work lowers its clock, which makes each frame slower. Fix the clock for the run
  (`nvidia-smi -lgc MHZ`, back with `nvidia-smi -rgc`, both as root), and do not run other work on that GPU.

With the software renderer the times are those of the CPU: good for a test of the script, not for a result.

**A row that costs nothing extra** can be right: new content does not draw the border or the shadow again, because
they lie outside of it.

**Does it still look the same?** Draw each effect at scale 1, 1.25, 1.5, 1.75 and 2 before and after the change, and compare:

```sh
make pictures ARGS=/tmp/before   # 50 pictures in half a minute
make pictures ARGS=/tmp/after
scripts/pictures.py --compare /tmp/before /tmp/after   # in the Nix shell
```

The same build gives the same pixels each time on the software renderer (`WLR_RENDERER_FORCE_SOFTWARE=1`). Each frame is
a whole one, so a mistake in the damage does not show: `small_damage` is the test for that. The windows have opacity 0.5
instead of 0.9, so that more of the blur comes through.

### RTX 5060, 2026-12-24

A card that did nothing else, driver of NVIDIA, main at 2145b381, the second of two runs. No monitor is in HDR.
The monitor has 2560x1440, the floating window 1280x864 and a tile 1280x1440.

| Effect | The window draws: GPU, ms | Pixels drawn | Main thread, ms | 8x16 pixels change: GPU, ms | Pixels drawn |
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
| the same, and another window has `private = "hide"` | 0.052 | 4,992,770 | 31.579 | 0.010 | 256 |

- The usual profile takes 0.06 ms of the GPU for a frame, and a frame at 144 Hz has 6.9 ms.
- A blur keeps its picture, so new content of the window above it draws none of it again. A tile lies under the floating
  window, whose blur has to follow it: that is the dearest row.
- The main thread of the recorded rows reads the whole picture into memory for this recorder ([known issue](known-issues.md#wlroots-and-drivers)).
- Do not compare rows below 0.02 ms: the timer has steps of about 0.004 ms.
- HDR costs nothing while it is off: before it came in, each GPU time was the same within 0.001 ms. A monitor in HDR has one
  more pass over all of its pixels in each frame that shale draws. That pass is not measured yet.

### Private windows in a recording, 2026-12-24

Shale draws a second picture for a recorder while a [private window](windows.md#private-windows) is on the monitor. On the software renderer of a
machine with 16 cores, recorded at 3840x2160, in ms of rendering per frame:

| Effects | Private is | A black box in its place | `"hide"` | `"black"` |
|---|---|---|---|---|
| nothing | a tile, another window draws | 2.7 | 2.9 | 2.8 |
| nothing | the window that draws | 1.9 | 4.8 | 3.9 |
| usual profile | a tile under the glass that draws | 9.0 | 11.9 | 12.7 |
| usual profile | the glass that draws | 8.6 | 15.9 | 18.4 |

The main thread takes up to 1.1 ms more, and it takes one more buffer of the size of the monitor with the blurs in it, as long as
something records. Without a recording it costs nothing.

### The renderer of shale against SceneFX, 2026-12-23

Shale drew with SceneFX before it had a renderer of its own. The same RTX 5060, two builds in turns, while other work used 96 % of the card:

| Effect | What changes | GPU with SceneFX, ms | GPU now, ms | Pixels with SceneFX | Pixels now |
|---|---|---|---|---|---|
| nothing | the window | 0.017 | 0.016 | 1,105,920 | 1,105,920 |
| opacity, cached blur | the window | 0.106 | 0.066 | 5,529,600 | 5,529,600 |
| opacity, live blur | the window | 0.335 | 0.064 | 11,266,559 | 5,529,600 |
| usual profile | the window | 0.359 | 0.070 | 11,183,305 | 5,461,245 |
| usual profile | 8x16 of it | 0.129 | 0.010 | 852,790 | 640 |
| usual profile | a tile | 0.288 | 0.164 | 10,089,245 | 9,484,706 |

### Memory of the blurs

The usual profile takes 27 MiB at 2560x1440 and 61 MiB at 3840x2160, and nothing while its blurs are hidden. The most it can be:

| Monitors | 1 | 2 | 3 |
|---|---|---|---|
| 2560x1440 | 161 MiB | 193 MiB | 226 MiB |
| 3840x2160 | 202 MiB | 275 MiB | 349 MiB |

That is 128 MiB for the blurs of all windows and bars together, which is the limit, and for each monitor its background with and
without blur and the smaller steps of the blur: 33 MiB or 74 MiB.

## Against other compositors

```sh
make compare LOWPRIO=0 ARGS="--gpu /dev/dri/renderD129"
```

About 7 minutes, one of them idle. sway and swayfx are those of nixpkgs in `flake.lock`; the script gets them from the cache.
Plain shale stands beside sway, and shale with effects beside swayfx. All four run at the same time, headless, each with its own
runtime folder and a clean environment, and draw in turns. The tiles are a grid of one size, with a floating window of half the
monitor over the middle and a wallpaper, all from our test client with the same buffers. On NVIDIA the script takes the driver of
`/run/opengl-driver` itself. It stops when another program computes on the card.

A cell has the fastest turn, and behind `±` how far apart the fastest of the even and of the odd turns are. A difference
smaller than that is no result. The list at the end has all rows where shale costs more.

| Number | What it is |
|---|---|
| Main thread and all threads, ms per frame | CPU time of the compositor for each new content, with the upload of the buffer |
| GPU, ms per frame | As [above](#what-each-effect-costs-the-gpu). The upload is not in it. The windows can fall into groups that draw in turns: the same pixels in more passes, and small ones cost less for each pixel. Such a turn is played again. Where it is always so, the row says `in groups`, has the passes per frame, and is no comparison |
| Pixels drawn | All that the passes of a frame draw, a pixel each time. The script stops when there are fewer passes than contents |
| Missed at 144 and 60 Hz | Of a hundred frames, those whose work from the frame event to the next callback was longer than a period. A headless monitor waits for no GPU, so this is the CPU side only: look at the GPU time too |
| Idle minute | Wakeups of all threads and CPU, with 30 tiles |
| Memory | PSS of the compositor. What the driver keeps on the card is not in it |
| To the socket, to its first answer | From the start of the program. A client can connect before the compositor is ready, so the first answer is the number that counts |
| Key to focus, open a window, key to the Overview | Until another program has the picture with the change. Its copy of the whole monitor is in the number, and is the same work for all. Every window draws before each |
| Key to focus, the card at rest | The same after 10 seconds without a frame, as after a pause of the user. An RTX 5060 has then lowered the clock of its memory from 14001 to 810 MHz, and all four take 4 to 6 ms longer |

Settings of both, with the same value: border 2, no gaps, no title bars, no Xwayland, no animations; with effects corners 12, opacity 0.9,
shadow 20 in `#0000007F` without offset, blur of 3 passes and radius 5, noise 0.02, brightness 0.9, contrast 0.9 and saturation 1.1.

**Without a twin:**

- `blur.tiled_backdrop` is `wallpaper` in shale, as swayfx always does for tiles. `blur.strength` has no key in swayfx and is full.
- `shadows_on_csd` of swayfx is on, because it takes our client for one that draws its own frame. Shale has no such key.
- A bind of shale is a Lua function (the row `key to focus`) or a command (the row with `shalec`); sway has only commands of its own.
- The Overview and Lua: sway has neither.
- At scale 1 sway takes the nearest pixel of a window, shale always a linear mix. In software that is a third more work for each
  pixel, and with `scale_filter linear` sway takes as long as shale. On the RTX 5060 both take the same time.
- Our release build is `-O3` with wlroots inside the program. nixpkgs builds sway with `-O2`, `_FORTIFY_SOURCE` and wlroots as a library.
- sway gets `--unsupported-gpu`, without which it does not start on the driver of NVIDIA.
- bspwm is not in it: it is for X11, has no headless backend, and draws nothing itself.

Without `--gpu` the software renderer draws a few frames: a test of the script, not a result.

### RTX 5060, 2026-12-24

2560x1440 with 30 tiles and a floating window. shale 0.1.0, sway 1.12, swayfx 0.6.1, all on wlroots 0.20.3. Two numbers are CPU and GPU, ms
per frame.

| | shale | sway | shale with effects | swayfx |
|---|---|---|---|---|
| The floating window draws | 0.99 and 0.010 | 2.1 and 0.010 | 1.4 and 0.056 | 11.4 and 9.4 |
| 8x16 pixels of it | 0.15 and 0.004 | 0.24 and 0.004 | 0.23 and 0.005 | 10.1 and 9.5 |
| Every window draws | 6.2 and 0.042 | 8.2 and 0.042 | 6.6 and 0.31 | 20.7 and 11.7, in groups |
| Memory, MiB | 101 | 105 | 103 | 105 |
| Wakeups in an idle minute | 0 | 0 | 0 | 0 |
| Key to focus, ms | 2.9 | 3.3 | 3.0 | 12.9 |
| Key to focus, the card at rest, ms | 7.8 ±83% | 8.4 ±22% | 7.7 | 17.9 |
| Open a window, ms | 24.8 | 25.5 | 24.9 | 27.6 |
| Start to the first answer, ms | 84 | 96 | 82 | 209 |

- With 5 tiles shale and sway take about the same as here, and swayfx 4.4 ms of CPU and 2.4 ms of GPU for the floating window.
- At 3840x2160 every window takes shale 15 to 16 ms of CPU, sway 18 and swayfx 20 to 32, so all four miss frames at 144 Hz. At 60 Hz only
  swayfx does, 3 % with 30 tiles. With 5 tiles that is 0.093 ms of the GPU in shale and 0.094 in sway. With 30 tiles all four draw in groups.
- Of 60 turns with 5 tiles the windows of sway drew in two groups in 8, and those of shale in none. Such a turn of sway sums up to 0.071 to
  0.075 ms, and is no faster frame. The sampler, blending and work from before the pass change a pass of both by 2 % at most.
- Of 200 openings with 5 tiles, from rest and in turns, half took less than 24.0 ms in shale, 26.3 in sway, 24.1 in shale with effects and
  27.1 in swayfx (each 95 % sure within 1.4 ms); single ones took 12 to 36 ms. The client draws for 14 to 15 ms of it. Of 100 at a random
  moment of a running frame clock it was 21 to 24 ms in all four, which is no difference. Shale tells a window its size and its focus in the
  first configure, so a client that takes this size draws once; in sway and swayfx it draws twice.
- Both blurs are live (`blur_xray` off, `blur.xray` false) with the settings above. For 8x16 new pixels swayfx draws 21.6 million pixels
  and shale 640, because shale keeps a blur while what is below it stays the same.
- The GPU time of swayfx does not follow its pixels: at 3840x2160 it draws more and takes less, 4.2 ms for the floating window. The clock
  of the card can do that, so take the pixels for the size of the difference, not the ms.

Shale makes its 12 shaders after the first frame, one every 20 ms, about 5 ms each. A window that opens in the first 0.3 s makes those that
it needs itself: with a blur and a shadow seven, about 35 ms, once.

**Not measured:** other cards and drivers (AMD, Intel), real monitors with scanout and VRR, a real session with real programs, and power.
Small CPU times change by up to a half from run to run.

## Compare two builds

Give both build folders to one run. They draw in turns, so other work on the machine hits both. Give the
same folder twice to see how far the numbers of one build are apart: a smaller difference than that
is no result.

## Frames and rest, 2026-12-23

The release build on a machine with 16 cores, software renderer, twice in one
run while nothing else ran. The largest difference is 6 %. While another build ran on the machine it was
20 %, so do not compare numbers of a busy machine.

| Monitors | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 0.665 and 0.638 | 9.94 and 9.89 |
| 1 | 30 | 0.709 and 0.671 | 10.12 and 9.97 |
| 3 | 5 | 0.726 and 0.741 | 12.37 and 12.10 |
| 3 | 30 | 0.604 and 0.606 | 9.14 and 9.24 |

One minute at rest, 3 monitors and 30 windows: 0 wakeups, 0 ms of CPU, 0 process starts, 0 frames.
500 windows opened and closed: 52300 KiB before and after, 53 open files before and after.

The same build on an RTX 5060:

| Monitors | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 1.796 | 1.80 |
| 1 | 30 | 1.461 | 1.46 |
| 3 | 5 | 1.988 | 1.99 |
| 3 | 30 | 1.765 | 1.77 |

One minute at rest: 0 wakeups, 0 ms of CPU, 0 process starts, 0 frames.
500 windows opened and closed: 79508 KiB before and after, 71 open files before and after.

## The EGL context and the upload of shm windows

An RTX 5060, 30 windows of 0.4 megapixels on average that no monitor shows, and that draw 880 times a second
for the open Overview, two runs. The context goes back to none after each upload (wlroots alone), or only once so
many bytes were uploaded:

| The context goes back | Thousand cycles of the main thread per window frame | Memory after 4800 uploads that no monitor shows |
|---|---|---|
| after each upload | 4421, 4504 | 150, 150 MB |
| at the end of each turn | 3647, 3844 | 214, 222 MB |
| once in 16 MB | 2267, 2380 | 222, 206 MB |
| once in 64 MB | 1762, 1668 | 286, 278 MB |
| never | 1418, 1425 | 3 GB at 2400, where the test stops |

Shale takes 16 MB (`src/render/context.c`). `glFlush` frees nothing. `glFinish` once in 16 MB is as fast (2214, 2337) and
needs 178 MB, but it would wait for all other work of a busy GPU too. Mesa's software renderer shows no difference.
