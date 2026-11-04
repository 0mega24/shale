#!/usr/bin/env python3
"""Serial, isolated Shale/SwayFX headless damage-workload comparison.

This is a paced SHM workload, not an interactive desktop score.
Requires GPU access. Never connects to or reconfigures the user's compositor.
"""
import argparse
import json
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def sample(pid):
    fields = Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()
    cpu = (int(fields[11]) + int(fields[12])) / os.sysconf('SC_CLK_TCK')
    clients = {}
    for path in Path(f'/proc/{pid}/fdinfo').glob('*'):
        try:
            text = path.read_text()
        except OSError:
            continue
        engine = re.search(r'drm-engine-render:\s*(\d+) ns', text)
        client = re.search(r'drm-client-id:\s*(\d+)', text)
        device = re.search(r'drm-pdev:\s*(\S+)', text)
        if engine and client:
            key = (device[1] if device else '', client[1])
            clients[key] = max(clients.get(key, 0), int(engine[1]))
    return cpu, sum(clients.values()) if clients else None


def line(proc, timeout=15):
    if not select.select([proc.stdout], [], [], timeout)[0]:
        raise RuntimeError('client response timed out')
    value = proc.stdout.readline().strip()
    if not value:
        raise RuntimeError(f'client exited: {proc.poll()}')
    return value


def frames(client, count, full, animate=False):
    command = 'animate' if animate else 'frames'
    client.stdin.write(f'{command} {count} {int(full)}\n')
    client.stdin.flush()
    assert line(client, max(15, count/20+5)) == f'{command} done {count}'


def run(compositor, blur, xray, opacity, full, args):
    with tempfile.TemporaryDirectory(prefix='shale-performance-') as directory:
        path = Path(directory)
        processes = []
        streams = []
        env = dict(os.environ, XDG_RUNTIME_DIR=directory,
                   XDG_CONFIG_HOME=str(path/'config'), XDG_CACHE_HOME=str(path/'cache'),
                   XDG_DATA_HOME=str(path/'data'), XDG_STATE_HOME=str(path/'state'),
                   WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1',
                   WLR_RENDERER='gles2', WLR_LIBINPUT_NO_DEVICES='1',
                   SHALE_HEADLESS_APP_ID='shale-perf', SHALE_HEADLESS_BENCHMARK='1')
        for key in ('DISPLAY', 'WAYLAND_DISPLAY', 'SWAYSOCK', 'SHALE_SESSION',
                    'SHALE_SOCKET', 'SHALE_HEADLESS_COLOR'):
            env.pop(key, None)

        def start(command, name, pipe=False, extra=None):
            stream = (path/(name+'.log')).open('w')
            streams.append(stream)
            proc = subprocess.Popen(command, env=env | (extra or {}), text=True, start_new_session=True,
                                    stdin=subprocess.PIPE if pipe else subprocess.DEVNULL,
                                    stdout=subprocess.PIPE if pipe else stream, stderr=stream)
            processes.append(proc)
            return proc

        try:
            if compositor == 'shale':
                config = path/'config/shale/init.lua'
                config.parent.mkdir(parents=True)
                lines = [
                    'config("border_width", 0)', 'config("window_gap", 0)',
                    'config("corner.radius", 0)', 'config("shadow.enabled", false)',
                    'config("animation.profile", "none")',
                    f'config("opacity.default", {opacity})',
                    f'config("blur.enabled", {str(blur).lower()})',
                    f'config("blur.xray", {str(xray).lower()})',
                    'config("blur.strength", 10)', 'config("blur.passes", 3)',
                    'config("blur.radius", 5)', 'config("blur.noise", 0)',
                    'rule("shale-perf", {blur=true})',
                ]
                if args.overlap:
                    lines += [
                        'config("floating.width_ratio", 1000.5/1920)',
                        'config("floating.height_ratio", 700.5/1080)',
                        'rule("shale-perf-back", {blur=false, opacity=1})',
                        'rule("shale-perf-front", {state="floating", center=true, blur=true})',
                    ]
                config.write_text('\n'.join(lines)+'\n')
                proc = start([str(args.build/'src/shale')], 'compositor')
            else:
                config = path/'sway.conf'
                lines = [
                    'output * mode 1920x1080@60Hz scale 1', 'default_border none',
                    'gaps inner 0', 'gaps outer 0', 'corner_radius 0', 'shadows disable',
                    f'blur {"enable" if blur else "disable"}',
                    f'blur_xray {"enable" if xray else "disable"}',
                    'blur_passes 3', 'blur_radius 5', 'blur_noise 0',
                    f'for_window [app_id="shale-perf"] opacity {opacity}',
                ]
                if args.overlap:
                    lines += [
                        'default_floating_border none',
                        'for_window [app_id="shale-perf-back"] blur disable, opacity 1',
                        'for_window [app_id="shale-perf-front"] floating enable, '
                        'resize set width 1000 px height 700 px, move position center, '
                        f'opacity {opacity}',
                    ]
                config.write_text('\n'.join(lines)+'\n')
                proc = start([args.sway, '-c', str(config)], 'compositor')
            deadline = time.monotonic()+10
            while not any(p.is_socket() for p in path.glob('wayland-*')):
                assert proc.poll() is None, (path/'compositor.log').read_text()[-3000:]
                assert time.monotonic() < deadline, 'compositor socket timed out'
                time.sleep(.02)
            # Select the socket, not its .lock file. Outer displays are absent.
            sockets = [p for p in path.glob('wayland-*') if p.is_socket()]
            assert len(sockets) == 1, sockets
            env['WAYLAND_DISPLAY'] = sockets[0].name
            if compositor == 'shale':
                while not (path/'shale-socket').exists():
                    assert time.monotonic() < deadline
                    time.sleep(.02)
                subprocess.run([str(args.build/'shalec/shalec'), 'monitor', 'HEADLESS-1',
                                '--mode', '1920x1080@60'], env=env, check=True,
                               capture_output=True)
            background = None
            if args.overlap:
                background = start([str(args.build/'test/headless_client')], 'background', pipe=True,
                                   extra={'SHALE_HEADLESS_APP_ID': 'shale-perf-back',
                                          'SHALE_HEADLESS_BENCH_SIZE': '1920x1080',
                                          'SHALE_HEADLESS_COLOR': '204060'})
                assert line(background) == 'mapped'
                frames(background, 12, False)
            client = start([str(args.build/'test/headless_client')], 'client', pipe=True,
                           extra={'SHALE_HEADLESS_APP_ID': 'shale-perf-front',
                                  'SHALE_HEADLESS_BENCH_SIZE': '1000x700'} if args.overlap else None)
            assert line(client) == 'mapped'
            frames(client, 12, full)
            if compositor == 'shale':
                windows = json.loads(subprocess.check_output(
                    [str(args.build/'shalec/shalec'), 'query', '--windows'], env=env, text=True))
                assert len(windows) == (2 if args.overlap else 1), windows
                window = next(w for w in windows if w['app_id'] ==
                              ('shale-perf-front' if args.overlap else 'shale-perf'))
                rectangle = window['rectangle']
                if args.overlap:
                    assert window['state'] == 'floating', window
                    back_rect = next(w['rectangle'] for w in windows if w['app_id'] == 'shale-perf-back')
            else:
                env['SWAYSOCK'] = str(next(path.glob('sway-ipc.*.sock')))
                tree = json.loads(subprocess.check_output(['swaymsg', '-t', 'get_tree'], env=env, text=True))

                def find(node, app_id):
                    if node.get('app_id') == app_id:
                        return node
                    for child in node.get('nodes', []) + node.get('floating_nodes', []):
                        found = find(child, app_id)
                        if found:
                            return found
                window = find(tree, 'shale-perf-front' if args.overlap else 'shale-perf')
                rectangle = window['rect']
                if args.overlap:
                    assert window.get('type') == 'floating_con', window
                    back_rect = find(tree, 'shale-perf-back')['rect']
            validation = None
            if args.overlap:
                assert rectangle == dict(x=460, y=190, width=1000, height=700), rectangle
                assert back_rect == dict(x=0, y=0, width=1920, height=1080), back_rect
                from PIL import Image, ImageChops

                def snapshot(name):
                    target = path/(name+'.png')
                    subprocess.run(['grim', '-o', 'HEADLESS-1', str(target)],
                                   env=env, check=True, capture_output=True)
                    with Image.open(target) as image:
                        return image.convert('RGB')

                frames(background, 1, False, animate=True)
                first = snapshot('first')
                frames(background, 1, False, animate=True)
                second = snapshot('second')
                difference = ImageChops.difference(first, second)
                center_change = max(v[1] for v in difference.crop((920, 500, 1000, 580)).getextrema())
                # This strip is outside the changed 128px patch but inside
                # the floating foreground: changes here require blur spill.
                edge_change = max(v[1] for v in difference.crop((888, 520, 894, 560)).getextrema())
                if blur and not xray:
                    assert center_change > 0 and edge_change > 0, (center_change, edge_change)
                elif opacity == 1:
                    assert edge_change == 0, edge_change
                    if xray and blur:
                        assert center_change == 0, center_change
                validation = dict(front=rectangle, back=back_rect, floating=True,
                                  center_change=center_change, blur_spill_change=edge_change)
                frames(background, 12, full, animate=True)
            else:
                assert (rectangle['width'], rectangle['height']) == (1920, 1080), rectangle
            idle_start = sample(proc.pid)
            time.sleep(1)
            before = sample(proc.pid)
            started = time.monotonic()
            frames(background if args.overlap else client, args.frames, full, animate=args.overlap)
            elapsed = time.monotonic()-started
            # Let the final submitted render finish before sampling fdinfo.
            time.sleep(.05)
            after = sample(proc.pid)
            row = dict(compositor=compositor, blur=blur, xray=xray, opacity=opacity,
                       full_damage=full, frames=args.frames, seconds=round(elapsed, 3),
                       fps=round(args.frames/elapsed, 2),
                       cpu_ms_per_frame=round(1000*(after[0]-before[0])/args.frames, 3),
                       idle_cpu_ms=round(1000*(before[0]-idle_start[0]), 3),
                       gpu_ms_per_frame=(round((after[1]-before[1])/args.frames/1e6, 3)
                                         if after[1] is not None and before[1] is not None else None))
            if args.overlap:
                row.update(workload='overlapping-changing-backdrop', validation=validation)
            print(json.dumps(row), flush=True)
            return row
        except BaseException:
            for log in path.glob('*.log'):
                print(log.name, log.read_text()[-4000:], flush=True)
            raise
        finally:
            for proc in reversed(processes):
                if proc.poll() is None:
                    os.killpg(proc.pid, signal.SIGTERM)
            for proc in reversed(processes):
                try:
                    proc.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    os.killpg(proc.pid, signal.SIGKILL)
                    proc.wait()
            for stream in streams:
                stream.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT/'build-release')
    parser.add_argument('--sway', default='sway')
    parser.add_argument('--frames', type=int, default=120)
    parser.add_argument('--repeat', type=int, default=3)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--overlap', action='store_true',
                        help='float a translucent foreground over an animated opaque window')
    args = parser.parse_args()
    args.build = args.build.resolve()
    assert 1 <= args.frames <= 10000 and 1 <= args.repeat <= 10
    rows = []
    cases = [(False, False, 1, False), (True, False, 1, False),
             (True, False, .8, False), (True, True, 1, False),
             (True, True, .8, False), (True, False, .8, True)]
    if args.overlap:
        cases.insert(-1, (True, False, 1, True))
    for repeat in range(args.repeat):
        for blur, xray, opacity, full in cases:
            # Alternate order to reduce a systematic warm-up/clock bias.
            order = ('shale', 'swayfx') if repeat % 2 == 0 else ('swayfx', 'shale')
            for compositor in order:
                row = run(compositor, blur, xray, opacity, full, args)
                rows.append(dict(repeat=repeat+1, **row))
                args.output.write_text(json.dumps(rows, indent=2)+'\n')


if __name__ == '__main__':
    main()
