# Performance numbers

`make bench` measures the release build in a little over a minute. It is a report, not a gate.

```sh
make bench LOWPRIO=0
scripts/bench.py BEFORE_BUILD_DIR AFTER_BUILD_DIR   # in the Nix shell: two builds in one run
```

It uses the software renderer. `WLR_RENDERER_FORCE_SOFTWARE=0` takes the GPU, and
`WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N>` picks one. The Nix shell knows only Mesa: for NVIDIA also set
`LD_LIBRARY_PATH=/run/opengl-driver/lib`, and point `GBM_BACKENDS_PATH` and
`__EGL_VENDOR_LIBRARY_FILENAMES` into `/run/opengl-driver`. The session is headless and has its own
runtime folder, so a live session does not notice it.

| Number | What it is |
|---|---|
| Main thread, ms per frame | CPU time of the main thread for each rendered frame: the work of shale itself, and the part of the renderer that runs there |
| All threads, ms per frame | The same with the threads of the renderer. With the software renderer this is mostly the drawing |
| Wakeups, CPU, process starts, frames | Of one minute in which nothing changes. A thread counts as a process start |
| Memory and open files | Before and after 500 windows, after 50 that fill the caches |

**The scene.** Windows of 90 % opacity with blur, five to a subspace, on all outputs in turn. Each
output shows its first subspace. One window of each output draws new content at each frame callback.
Every scene draws in 12 turns, and its fastest turn counts.

**Not measured:** key press to updated bar. The bar is lattice, which is another repo.

## What each effect costs the GPU

```sh
make bench LOWPRIO=0 ARGS=--effects
```

About a minute, on the release build. Five tiled windows lie under a floating one, on a monitor of 2560x1440. One
window draws, all of it or 8x16 pixels, and the table has a row for each effect, for all of them, and for the usual
profile (opacity 0.9, corners 12, border 2, blur). Shale shows blur only behind a window that is not opaque, so
compare the blur rows with the opacity row.

Two more rows record a monitor of 3840x2160 with ext-image-copy-capture, one of them while another window has the
rule `capture = false`. Shale then copies what changed in each frame, with that window black: the difference of the two
rows is the cost of that copy. The recorder reads the picture into memory in both, which is most of their main thread time.

The [zoom](configuration-and-features.md#zoom) has rows at level 2 and 8, with the window that draws and with a pointer
that moves. A frame then has a second pass, which fills the monitor with the crop. Compare the first with
the row of `nothing`. The second has no such row: without the zoom a moving pointer needs no frame of its own.

| Column | What it is |
|---|---|
| GPU, ms per frame | `GL_EXT_disjoint_timer_query` around the render pass of SceneFX, the median frame of a turn. The upload of the new content is not in it |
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

### RTX 5060, 2026-12-23

Two runs of #389 with a free clock. The pixels are the same in both. The whole floating window (1280x864) or a whole tile
(1280x1440) is new:

| Effect | Monitor | GPU, ms per frame | Pixels drawn |
|---|---|---|---|
| nothing | 2560x1440 | 0.012 and 0.012 | 1105920 |
| opacity | 2560x1440 | 0.044 and 0.043 | 3317760 |
| opacity, live blur | 2560x1440 | 0.795 and 0.772 | 11266559 |
| all | 2560x1440 | 0.797 and 0.810 | 13248835 |
| usual profile | 2560x1440 | 0.694 and 0.747 | 11183305 |
| usual profile, a tile | 2560x1440 | 0.537 and 0.525 | 10089245 |
| recorded | 3840x2160 | 0.022 and 0.022 | 2488320 |
| recorded, a window has `capture = false` (#421) | 3840x2160 | 0.048 and 0.049 | 4976640 |

The last row was 0.195 ms and 12234240 pixels before #421, when shale copied the whole monitor for each frame.

An 8x16 change of the floating window:

| Effect | GPU, ms per frame | Pixels drawn |
|---|---|---|
| opacity | 0.006 and 0.006 | 384 |
| opacity, live blur | 1.012 and 1.051 | 846658 |
| usual profile | 0.656 and 0.507 | 852790 |
| all | 0.536 and 1.086 | 910131 |
| recorded, 3840x2160 (#421) | 0.004 and 0.004 | 128 |
| recorded, a window has `capture = false`, 3840x2160 (#421) | 0.010 and 0.010 | 256 |

**Do not compare the small rows with each other.** The GPU goes to a lower clock when it has little to do (P3, 2.0 to
2.5 GHz and half the memory clock, instead of P0 and 2.86 GHz). So 8x16 pixels under live blur cost 0.5 to 1.1 ms, and
nothing finer can be said. The small monitor took longer than the big one, 1.5 and 2.1 ms, with a third of the pixels: that
row does not show that the time follows the area. For small changes, count the pixels.

The [zoom](configuration-and-features.md#zoom), two runs of its own. Level 2 and level 8 cost the same:

| Zoom | What changes | GPU, ms per frame |
|---|---|---|
| off | the whole floating window | 0.012 |
| off | 8x16 pixels of it | 0.004 |
| 2 or 8 | the whole floating window | 0.047 |
| 2 or 8 | the pointer moves | 0.035 |

## Compare two builds

Give both build folders to one run. They draw in turns, so other work on the machine hits both. Give the
same folder twice to see how far the numbers of one build are apart: a smaller difference than that
is no result.

## Start, 2026-12-23

The release build of main (#310 not in it) on `pve-elk-dev-01`, 16 cores, software renderer, twice in one
run while the machine was quiet. The largest difference is 6 %. While another build ran on the machine it was
20 %, so do not compare numbers of a busy machine.

| Outputs | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 0.665 and 0.638 | 9.94 and 9.89 |
| 1 | 30 | 0.709 and 0.671 | 10.12 and 9.97 |
| 3 | 5 | 0.726 and 0.741 | 12.37 and 12.10 |
| 3 | 30 | 0.604 and 0.606 | 9.14 and 9.24 |

One minute at rest, 3 outputs and 30 windows: 0 wakeups, 0 ms of CPU, 0 process starts, 0 frames.
500 windows opened and closed: 52300 KiB before and after, 53 open files before and after.

The same main on an RTX 5060, headless, load 1.7:

| Outputs | Windows | Main thread, ms per frame | All threads, ms per frame |
|---|---|---|---|
| 1 | 5 | 1.796 | 1.80 |
| 1 | 30 | 1.461 | 1.46 |
| 3 | 5 | 1.988 | 1.99 |
| 3 | 30 | 1.765 | 1.77 |

One minute at rest: 0 wakeups, 0 ms of CPU, 0 process starts, 0 frames.
500 windows opened and closed: 79508 KiB before and after, 71 open files before and after.

## The EGL context and the upload of shm windows

An RTX 5060, 30 hidden windows of 0.4 megapixels on average that draw 880 times a second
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
