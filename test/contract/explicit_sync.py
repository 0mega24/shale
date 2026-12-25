#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Explicit sync: a buffer shows once its acquire point is reached, and its release point comes when shale and the GPU are done
with it. Clients of NVIDIA use it all the time. It needs a DRM device with timelines, so it is no part of `make check`:

    make test-render WLR_RENDERER_FORCE_SOFTWARE=0 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD<N>

NVIDIA needs the longer command of docs/performance.md. With the software renderer the device can also be the virtual one of QEMU (virtio-gpu)."""
import array
import fcntl
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Failed  # noqa: E402
from stage import FAKES, SHIMS, Stage  # noqa: E402
from wire import Wire  # noqa: E402

DEVICE = os.environ.get('WLR_RENDER_DRM_DEVICE') or next(map(str, sorted(Path('/dev/dri').glob('renderD*'))), None)
GPU = os.environ.get('WLR_RENDERER_FORCE_SOFTWARE') != '1'  # a real one must do all of it, so nothing is skipped
GREY, RED, BLUE = '808080', 'ff0000', '0000ff'
SEEN = 'color a 500 280 40 40 '
# Of a window with the timelines `acquire` and `release`. `frame COLOR POINT` commits a buffer with this point of both.
ROWS = [
    ('a buffer shows once its point is reached, and it is given back when the next one shows', f'frame {RED} 1; settle; {SEEN}{GREY}; signal 1; {SEEN}{RED}; '
     f'settle; waits 1; frame {BLUE} 2; settle; {SEEN}{RED}; waits 1; signal 2; {SEEN}{BLUE}; reached 1; waits 2; a.attach null 0 0; a.commit; reached 2'),
    ('a point that is reached already', f'signal 4; frame {RED} 3; {SEEN}{RED}; frame {BLUE} 4; {SEEN}{BLUE}; reached 3; waits 4'),
    ('frames in a row wait for their own points', f'frame {RED} 1; frame {BLUE} 2; settle; {SEEN}{GREY}; signal 1; {SEEN}{RED}; signal 2; {SEEN}{BLUE}; reached 1'),
    ('the GPU still reads a buffer that is replaced', f'signal 3; busy yes; frame {RED} 1; {SEEN}{RED}; frame {BLUE} 2; {SEEN}{BLUE}; settle; waits 1; '
     f'busy; frame {RED} 3; {SEEN}{RED}; reached 2'),
    ('a client that never signals holds only itself', f'frame {RED} 1; window b; b.frame done; b.damage 0 0 9 9; b.commit; expect done.done *; settle; '
     'box a 0 0 640 720; ipc overview open; ipc overview close; ipc node -f west'),
    ('a surface dies while it waits', f'frame {RED} 1; a.top.destroy; a.xdg.destroy; line.destroy; a.destroy; settle; signal 1; settle; window b; is b visible True'),
    ('the sync object goes while the surface waits', f'frame {RED} 1; line.destroy; settle; signal 1; {SEEN}{RED}'),
    ('the timelines go while they are in use', f'frame {RED} 1; acquire.destroy; release.destroy; signal 1; {SEEN}{RED}; a.attach null 0 0; a.commit; reached 1'),
    ('a client dies while it waits', f'frame {RED} 1; settle; dies; settle; signal 1; settle'),
    ('a client dies with a buffer that shows', f'signal 1; frame {RED} 1; {SEEN}{RED}; dies; reached 1'),
    ('a window that fades out keeps its buffer', f'signal 1; frame {RED} 1; {SEEN}{RED}; ipc config animation.profile slow; a.top.destroy; a.xdg.destroy; '
     'line.destroy; a.destroy; settle; waits 1; fake clock 601; ipc config animation.profile none; reached 1'),
    ('the GPU still reads the buffer of a window that fades out', f'signal 1; frame {RED} 1; {SEEN}{RED}; still; ipc config animation.profile slow; busy yes; '
     'a.top.destroy; a.xdg.destroy; line.destroy; a.destroy; draws; fake clock 601; ipc config animation.profile none; still; waits 1; '
     'busy; window b; reached 1'),
    # Misuses
    ('no timeline', 'm.import_timeline t $file; error wp_linux_drm_syncobj_manager_v1 1'),
    ('twice for one surface', 'm.get_surface x a; error wp_linux_drm_syncobj_manager_v1 0'),
    ('a buffer without an acquire point', 'line.set_release_point release 0 2; a.attach a.buffer 0 0; a.commit; error wp_linux_drm_syncobj_surface_v1 4'),
    ('a buffer without a release point', 'line.set_acquire_point acquire 0 1; a.attach a.buffer 0 0; a.commit; error wp_linux_drm_syncobj_surface_v1 5'),
    ('points without a buffer', 'line.set_acquire_point acquire 0 1; a.commit; error wp_linux_drm_syncobj_surface_v1 3'),
    ('a release before the acquire', 'line.set_acquire_point acquire 0 2; line.set_release_point acquire 0 1; a.attach a.buffer 0 0; a.commit; '
     'error wp_linux_drm_syncobj_surface_v1 6'),
    ('a point of a dead surface', 'a.top.destroy; a.xdg.destroy; a.destroy; line.set_acquire_point acquire 0 1; error wp_linux_drm_syncobj_surface_v1 1'),
]


class Timeline:
    """A syncobj of the kernel (drm.h), as the driver of a client has it."""
    def __init__(self, device):
        self.device = device
        self.handle, _ = struct.unpack('=II', self.call(0xbf, struct.pack('=II', 0, 0)))

    def call(self, number, data):
        return fcntl.ioctl(self.device, 3 << 30 | len(data) << 16 | ord('d') << 8 | number, data)

    def file(self):
        return struct.unpack('=IIiI', self.call(0xc1, struct.pack('=IIiI', self.handle, 0, -1, 0)))[2]

    def points(self, number, point):
        handles, points = array.array('I', [self.handle]), array.array('Q', [point])
        self.call(number, struct.pack('=QQII', handles.buffer_info()[0], points.buffer_info()[0], 1, 0))
        return points[0]

    def signal(self, point):
        self.points(0xcd, point)

    def reached(self):
        return self.points(0xcb, 0)


class Synced(Stage):
    def __init__(self, *args, **env):
        super().__init__(*args, **env)
        self.fences = self.path/'fences'
        self.env |= {'GPU_BUSY': str(self.path/'busy'), 'GPU_WAITS': str(self.fences)}

    def begin(self, device):
        self.wire = Wire(self)
        self.wire('window', 'a')
        if 'wp_linux_drm_syncobj_manager_v1' not in self.wire.globals:
            return False
        self.wire('bind', 'm', 'wp_linux_drm_syncobj_manager_v1')
        self.wire('m.get_surface', 'line', 'a')
        self.lines = {name: Timeline(device) for name in ('acquire', 'release')}
        for name, line in self.lines.items():
            self.wire('m.import_timeline', name, str(line.file()))
        return True

    def frame(self, color, point):
        # wlroots writes a frame of wl_shm into the buffer before it, if both have one format: nothing is given back then
        self.wire('buffer', 'next', '320', '200', 'ff' + color, str(int(point) % 2))
        self.wire('a.attach', 'next', '0', '0')
        self.wire('a.damage', '0', '0', '320', '200')
        for name in self.lines:
            self.wire(f'line.set_{name}_point', name, '0', point)
        self.wire('a.commit')

    def draws(self):
        """A frame, and it waits for the fence of the client."""
        before = self.fences.stat().st_size
        self.until(lambda: self.fences.stat().st_size > before + 1, 'a frame that waits for the client')

    def busy(self, *yes):
        """The GPU ends no frame."""
        (self.path/'busy').write_text(''.join(yes))

    def signal(self, point):
        self.lines['acquire'].signal(int(point))

    def reached(self, point):
        self.until(lambda: self.lines['release'].reached() >= int(point), lambda: f'the release point {point}, not {self.lines["release"].reached()}')

    def waits(self, point):
        got = self.lines['release'].reached()
        assert got < int(point), f'the release point {point} comes too early: {got}'

    def dies(self):
        self.wire.close()

    def color(self, name, x, y, width, height, want):
        box = self.windows()[name]['box']
        place = [box['x'] + int(x), box['y'] + int(y), int(width), int(height)]
        self.until(lambda: self.look('HEADLESS-1', *place) == want, lambda: f'{want}, not {self.look("HEADLESS-1", *place)}')

    def row(self, steps):
        for step in steps.split('; '):
            words = step.replace('$file', str(os.memfd_create('none')) if '$file' in step else '').split()
            if '.' in words[0] or words[0] in ('error', 'window', 'expect'):
                self.wire(*words)
            else:
                assert not self.wire.error, self.wire.error
                self.do('is_' + step[2:] if words[0] == 'is' else step)
        if self.wire.socket.fileno() >= 0:
            self.wire.close()
        self.wait(lambda: not self.windows(), 'the end of the windows')


def driver(stage):
    """The library of the driver uses explicit sync by itself: with NVIDIA in each window."""
    client = stage.open('g')
    client('gpu', 'g')
    for _ in range(120):
        client('draw', 'g')
        stage.wait(lambda: client.take('frame g'), 'a frame of the client of the driver')
    client('close', 'g')
    skipped = 'no-dmabuf g' in client.events
    assert not (GPU and skipped), 'the client of EGL draws without the GPU'
    print('a client of EGL:', 'SKIPPED, it draws without a dmabuf' if skipped else 'OK')


if DEVICE is None:
    print('SKIP: no render node')
    sys.exit(77)
device = os.open(DEVICE, os.O_RDWR | os.O_CLOEXEC)
failed = []
with Synced('config("cursor.theme", "none") animation("slow", {close = {duration_ms = 600000}, hide = {duration_ms = 600000}})', SYNC_DEVICE=DEVICE,
            LD_PRELOAD=':'.join(os.environ[name] for name in (*SHIMS, 'FAKE_SYNC_SO') if FAKES)) as stage:
    if not stage.begin(device):
        assert not GPU, f'no explicit sync with {DEVICE}'
        print(f'SKIP: no explicit sync with {DEVICE} and this renderer')
        sys.exit(77)
    stage.wire.close()
    for what, steps in ROWS:
        stage.wait(lambda: not stage.windows(), 'the end of the windows')
        stage.begin(device)
        try:
            stage.row(steps)
        except (AssertionError, KeyError, ValueError, Failed) as error:
            failed.append(f'{what}: {type(error).__name__} {error}'[:600])
            stage.wire.close()
            stage.do('busy; ipc config animation.profile none')
    driver(stage)
assert not failed, f'{len(failed)} rows (limit {HANG} s):\n' + '\n'.join(failed)
print(f'explicit sync OK with {DEVICE}')
