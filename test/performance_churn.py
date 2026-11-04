#!/usr/bin/env python3
"""Measure isolated map/unmap memory retention and default/debug log volume.

Requires the built headless_client and GPU access. Never connects to the
user's compositor. RSS growth includes allocator/driver caches, not just leaks.
"""
import argparse
import collections
import json
import os
from pathlib import Path
import select
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def memory(pid):
    values = {}
    for line in Path(f'/proc/{pid}/smaps_rollup').read_text().splitlines():
        fields = line.split()
        if fields[0] in ('Rss:', 'Pss:', 'Private_Dirty:', 'Private_Clean:'):
            values[fields[0][:-1] + '_kib'] = int(fields[1])
    return values


def run(args, debug=False):
    with tempfile.TemporaryDirectory(prefix='shale-churn-') as directory:
        path = Path(directory)
        env = dict(os.environ, XDG_RUNTIME_DIR=directory,
                   XDG_CONFIG_HOME=str(path/'config'),
                   WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1',
                   WLR_RENDERER='gles2', WLR_LIBINPUT_NO_DEVICES='1',
                   SHALE_HEADLESS_APP_ID='shale-churn')
        for key in ('DISPLAY', 'WAYLAND_DISPLAY', 'SHALE_SOCKET', 'SHALE_SESSION',
                    'SHALE_HEADLESS_BENCHMARK', 'SHALE_HEADLESS_CHILD',
                    'SHALE_LOG_FILE', 'SHALE_HEADLESS_RECOMMIT_AFTER_MS',
                    'SHALE_HEADLESS_RESIZE_AFTER_MS'):
            env.pop(key, None)
        config = path/'config/shale/init.lua'
        config.parent.mkdir(parents=True)
        config.write_text('config("animation.profile", "none")\n'
                          'config("blur.enabled", true)\n'
                          'rule("shale-churn", {blur=true})\n')
        with (path/'compositor.log').open('w') as log:
            proc = subprocess.Popen([str(args.build/'src/shale')] +
                                    (['-d'] if debug else []), env=env,
                                    stdin=subprocess.DEVNULL, stdout=log, stderr=log)
            try:
                deadline = time.monotonic() + 10
                while not (path/'shale-socket').exists():
                    assert proc.poll() is None, (path/'compositor.log').read_text()
                    assert time.monotonic() < deadline, 'IPC socket timed out'
                    time.sleep(.01)
                env['WAYLAND_DISPLAY'] = next(p.name for p in path.glob('wayland-*')
                                              if p.is_socket())

                def cycle():
                    with (path/'client.log').open('w') as errors:
                        client = subprocess.Popen([str(args.build/'test/headless_client')],
                                                  env=env, stdout=subprocess.PIPE,
                                                  stderr=errors, text=True)
                        try:
                            assert select.select([client.stdout], [], [], 5)[0], 'map timed out'
                            assert client.stdout.readline().strip() == 'mapped'
                        finally:
                            client.terminate()
                            client.wait(timeout=5)
                            client.stdout.close()
                    deadline = time.monotonic() + 5
                    while True:
                        result = subprocess.run([str(args.build/'shalec/shalec'),
                                                 'query', '--windows'], env=env,
                                                capture_output=True, text=True, timeout=5)
                        assert result.returncode == 0, result.stderr
                        if json.loads(result.stdout) == []:
                            return
                        assert time.monotonic() < deadline, 'unmap timed out'
                        time.sleep(.005)

                for _ in range(args.warmup):
                    cycle()
                time.sleep(.2)
                samples = [dict(cycles=0, **memory(proc.pid))]
                count = 5 if debug else args.cycles
                for i in range(1, count + 1):
                    cycle()
                    if i % 25 == 0 or i == count:
                        time.sleep(.2)
                        samples.append(dict(cycles=i, **memory(proc.pid)))
                lines = (path/'compositor.log').read_text().splitlines()
                levels = dict(collections.Counter(line.split(']', 1)[0] + ']'
                                                   for line in lines if line.startswith('[')))
                assert bool(levels.get('[DEBUG]', 0)) == debug, levels
                result = dict(debug=debug, warmup_cycles=args.warmup, samples=samples,
                              log_bytes=(path/'compositor.log').stat().st_size,
                              log_lines=len(lines), log_levels=levels,
                              rss_growth_kib=samples[-1]['Rss_kib']-samples[0]['Rss_kib'],
                              pss_growth_kib=samples[-1]['Pss_kib']-samples[0]['Pss_kib'])
                print(json.dumps(result), flush=True)
                return result
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT/'build-release')
    parser.add_argument('--cycles', type=int, default=100)
    parser.add_argument('--warmup', type=int, default=20)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.build = args.build.resolve()
    assert 1 <= args.cycles <= 10000 and 1 <= args.warmup <= 1000
    results = [run(args), run(args, debug=True)]
    args.output.write_text(json.dumps(results, indent=2)+'\n')


if __name__ == '__main__':
    main()
