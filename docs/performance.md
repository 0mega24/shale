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

**The scene.** Windows of 90 % opacity with blur, five to a desktop, on all outputs in turn. Each
output shows its first desktop. One window of each output draws new content at each frame callback.
Every scene draws in 12 turns, and its fastest turn counts.

**Not measured:** key press to updated bar. The bar is lattice, which is another repo.

## What each effect costs the GPU

```sh
make bench LOWPRIO=0 ARGS=--effects
```

About a minute, on the release build. Five tiled windows lie under a floating one, on a screen of 2560x1440. One
window draws, all of it or 8x16 pixels, and the table has a row for each effect, for all of them, and for the usual
profile (opacity 0.9, corners 12, border 2, blur). Shale shows blur only behind a window that is not opaque, so
compare the blur rows with the opacity row.

Two more rows record a screen of 3840x2160 with ext-image-copy-capture, one of them while another window has the
rule `capture = false`. Shale then copies each frame and paints that window black: the difference of the two rows is
the cost of that copy. The recorder reads the picture into memory in both, which is most of their main thread time.

| Column | What it is |
|---|---|
| GPU, ms per frame | `GL_EXT_disjoint_timer_query` around the render pass of SceneFX, the median frame of a turn. The upload of the new content is not in it |
| Pixels damaged | `damage_px` of `query --perf`: what shale asks for |
| Pixels drawn | The area of all that the pass draws, with each step of the blur. A pixel counts each time |
| Main thread, ms per frame | As above, but with the work of the timer. For the cost of shale itself take `make bench` |

The timer is `test/gpu_time.c`, which the script preloads. It is not installed, and the script stops when the driver
has no such timer or when a frame has not exactly one render pass (two with the copy for a recorder).

**Is the number right?**

- Run it twice: the GPU times must agree within 10 %, and the pixels must be the same.
- The usual profile is also there on 1280x720. Its GPU time must fall with the pixels drawn.
- A GPU with little work lowers its clock, which makes each frame slower. Fix the clock for the run
  (`nvidia-smi -lgc MHZ`, back with `nvidia-smi -rgc`, both as root), and do not run other work on that GPU.

With the software renderer the times are those of the CPU: good for a test of the script, not for a result.

**A row that costs nothing extra** can be right: new content does not draw the border or the shadow again, because
they lie outside of it.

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
