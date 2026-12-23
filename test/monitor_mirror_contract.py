#!/usr/bin/env python3
"""Primary monitor and output mirroring on two headless outputs.

A mirror leaves the logical layout but keeps showing its source's pixels;
the primary never lands on a mirror; mirrors survive as config
(`mirror.<connector>`); an output placed overlapping another mirrors that
region; and locking with a mirror attached both completes
and never shows the unlocked desktop on the mirror.
"""
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import tempfile
import time
from desktop_session import capture, headless_env, start_shale, write_config


SHALEC = os.environ['SHALEC_BIN']
CLIENT = os.environ['HEADLESS_CLIENT_BIN']
LOCKER = os.environ['WAYLAND_CLIENT_BIN']

failures = []
processes = []


def check(cond, message):
    if not cond:
        failures.append(message)
        print('FAIL:', message, file=sys.stderr)


def shalec(*args, ok=True):
    p = subprocess.run([SHALEC, *args], env=env, capture_output=True, text=True, timeout=10)
    if ok and p.returncode != 0:
        raise AssertionError(f'shalec {args}: {p.stdout}{p.stderr}')
    return p


def monitors():
    return {m['connector']: m for m in json.loads(shalec('query', '-M', '--json').stdout)}


def wait_for(predicate, what, timeout=5):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if predicate():
            return True
        time.sleep(0.05)
    check(False, f'timed out waiting for {what}: {monitors()}')
    return False


def difference(a, b):
    """Mean absolute channel difference, sampled every 97th byte."""
    if len(a) != len(b):
        return 255
    idx = range(0, len(a), 97)
    return sum(abs(a[i] - b[i]) for i in idx) / len(idx)


runtime = tempfile.mkdtemp(prefix='shale-mirror-')
env = headless_env(runtime, SHALE_HEADLESS_EXTRA_OUTPUTS='1')
server = start_shale(env, os.path.join(runtime, 'shale.log'))
try:
    events = subprocess.Popen([SHALEC, 'subscribe', 'monitor_primary'], env=env,
                              stdout=subprocess.PIPE, text=True)
    processes.append(events)
    # As subscribe_ready in contract/lib.sh: the query after the sent request sees the subscription.
    wait_for(lambda: int(re.search(r'wchar: (\d+)', Path(f'/proc/{events.pid}/io').read_text())[1]) > 4,
             'the subscribe request')

    m = monitors()
    check(m['HEADLESS-1']['primary'] and not m['HEADLESS-2']['primary'],
          'the first connected monitor is primary by default')

    shalec('monitor', 'HEADLESS-2', '--primary')
    check(monitors()['HEADLESS-2']['primary'], 'monitor --primary moves the primary')
    check(shalec('config', 'monitor.primary').stdout.strip().endswith('HEADLESS-2'),
          'the primary persists as config by identity')
    line = events.stdout.readline()
    check(line.startswith('monitor_primary ') and 'HEADLESS-2' in line,
          f'monitor_primary event announces the new primary, got {line!r}')
    shalec('monitor', 'HEADLESS-1', '--primary')
    events.stdout.readline()

    client = subprocess.Popen([CLIENT], env=env, stdout=subprocess.PIPE, text=True)
    processes.append(client)
    assert 'mapped' in client.stdout.readline()
    time.sleep(0.3)
    source, target = capture(env, 'HEADLESS-1')[2], capture(env, 'HEADLESS-2')[2]
    check(difference(source, target) > 1, 'before mirroring the outputs show different content')

    # The current primary cannot become a mirror's target of itself, and the
    # primary falls back off a mirrored output.
    shalec('monitor', 'HEADLESS-2', '--primary')
    events.stdout.readline()
    shalec('monitor', 'HEADLESS-2', '--mirror', 'HEADLESS-1')
    m = monitors()
    check(m['HEADLESS-2']['mirror_of'] == 'HEADLESS-1' and m['HEADLESS-2']['id'] is None,
          f'HEADLESS-2 is listed as a mirror of HEADLESS-1: {m}')
    check(m['HEADLESS-1']['primary'], 'the primary falls back off the mirrored output')
    check(shalec('query', '-M').stdout.split() == [m['HEADLESS-1']['name']],
          'a mirror has no logical monitor')
    wait_for(lambda: monitors()['HEADLESS-2'].get('mirror_frames', 0) > 0 and
             monitors()['HEADLESS-2']['mirror_showing'], 'the mirror to render source frames')
    # Regression: capture clients bind xdg-output for every wl_output; a
    # mirror must not be advertised (wlroots asserts on non-layout outputs).
    whole = subprocess.run(['grim', '-t', 'ppm', '-'], env=env, capture_output=True, timeout=10)
    check(whole.returncode == 0 and server.poll() is None,
          'screen capture while mirroring works and shale stays up')
    gone = subprocess.run(['grim', '-o', 'HEADLESS-2', '-'], env=env, capture_output=True, timeout=10)
    check(gone.returncode != 0, 'the mirror is not advertised as a separate wl_output')

    # Locking with a mirror attached completes, and the mirror shows the
    # lock-covered frame. Then nothing changes, so it draws no more.
    def drawn():
        return monitors()['HEADLESS-2']['mirror_frames']

    def still():
        before = drawn()
        time.sleep(.2)
        return drawn() == before

    unlocked = drawn()
    locker = subprocess.Popen([LOCKER], env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True)
    processes.append(locker)
    locker.stdin.write('lock\n')
    locker.stdin.flush()
    lines = []
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline and 'locked' not in lines:
        line = locker.stdout.readline()
        if not line:
            break
        lines.append(line.strip())
    check('locked' in lines, f'lock is acknowledged with a mirror attached: {lines}')
    wait_for(lambda: drawn() > unlocked and monitors()['HEADLESS-2']['mirror_showing'],
             'the mirror to show the locked source')
    wait_for(still, 'the mirror of a still, locked screen to stop drawing')
    locker.communicate('unlock\n', timeout=5)

    shalec('monitor', 'HEADLESS-2', '--mirror', 'off')
    m = monitors()
    check(m['HEADLESS-2']['mirror_of'] is None and m['HEADLESS-2']['id'] is not None,
          'unmirroring restores the logical monitor')
    check(m['HEADLESS-2']['primary'], 'the configured primary returns once unmirrored')
    shalec('monitor', 'HEADLESS-1', '--primary')

    # Config-driven mirrors (what a Lua config or hotplug profile uses).
    shalec('config', 'mirror.HEADLESS-2', 'primary')
    check(monitors()['HEADLESS-2']['mirror_of'] == 'HEADLESS-1', 'mirror.<connector>=primary mirrors')
    shalec('config', 'mirror.HEADLESS-2', '')
    check(monitors()['HEADLESS-2']['mirror_of'] is None, 'clearing the key unmirrors')
    for line, source in (('config("mirror.HEADLESS-2", "HEADLESS-1")', 'HEADLESS-1'), ('', None)):
        write_config(env, line)
        server.send_signal(signal.SIGUSR1)
        wait_for(lambda: monitors()['HEADLESS-2']['mirror_of'] == source,
                 f'a reload with "{line}" to give mirror_of {source}')

    # Placing an output so it overlaps another makes it a region mirror of
    # that output; moving it clear restores it where it was put.
    # Pin HEADLESS-1: wlroots shifts auto-placed outputs out of the way.
    width = monitors()['HEADLESS-1']['rectangle']['width']
    shalec('monitor', 'HEADLESS-1', '--pos', '0,0')
    shalec('monitor', 'HEADLESS-2', '--pos', '100,50')
    m = monitors()['HEADLESS-2']
    check(m['mirror_of'] == 'HEADLESS-1' and m.get('mirror_region') and m['id'] is None,
          f'an overlapping output becomes a region mirror: {m}')
    check((m['rectangle']['x'], m['rectangle']['y']) == (100, 50),
          f'a region mirror reports where it was placed: {m}')
    check(shalec('query', '-M').stdout.split() == [monitors()['HEADLESS-1']['name']],
          'a region mirror has no logical monitor')
    wait_for(lambda: monitors()['HEADLESS-2']['mirror_showing'],
             'the region mirror to render its source')
    shalec('monitor', 'HEADLESS-2', '--pos', f'{width},0')
    m = monitors()['HEADLESS-2']
    check(m['mirror_of'] is None and m['id'] is not None and m['rectangle']['x'] == width,
          f'moving a region mirror clear restores it at its new position: {m}')

    p = shalec('monitor', 'HEADLESS-1', '--mirror', 'HEADLESS-1', ok=False)
    check(p.returncode != 0, 'an output cannot mirror itself')

    # shale-ib0: unplug the source while it shows a desktop of its mirror. The mirror takes that
    # desktop back and the source shows its own again, with a window that was never on it: that
    # window must not enter the source any more.
    shalec('config', 'animation.profile', 'none')
    primary = monitors()['HEADLESS-1']['name']

    def reload(text):
        write_config(env, text)
        server.send_signal(signal.SIGUSR1)
        shalec('query', '-M')

    lines = 'workspace("own", {"HEADLESS-2", "any"}) workspace("guest", {"HEADLESS-1", "any"})\n'
    reload(lines + 'workspace("other", {"HEADLESS-2"})')
    shalec('node', json.loads(shalec('query', '--windows').stdout)[0]['id'], '-d', 'guest')
    shalec('desktop', '-f', 'other')
    window = json.loads(shalec('query', '--windows').stdout)[0]
    check(window['monitor']['name'] == primary, f'the window is not on the source: {window}')
    shalec('node', window['id'], '-d', 'own')
    shalec('monitor', 'HEADLESS-1', '--mirror', 'HEADLESS-2')
    shalec('desktop', '-f', 'guest')
    reload(lines)
    server.send_signal(signal.SIGHUP)
    wait_for(lambda: 'HEADLESS-2' not in shalec('query', '-M', '--json', ok=False).stdout, 'the source to go')
    time.sleep(.1)
    check(server.poll() is None, 'shale stays up when the source of a mirror goes')

    # shale-abk6.27: its name finds a screen that has become a mirror or is off, and it comes back with
    # the name, the desktops and the windows.
    side = 'unknown:unknown:HEADLESS-2'
    server.send_signal(signal.SIGUSR2)
    wait_for(lambda: 'HEADLESS-2' in monitors(), 'the second screen to come back')
    shalec('monitor', 'HEADLESS-1', '--pos', '0,0')
    write_config(env, f'monitor("{side}", {{name = "file"}})')
    server.send_signal(signal.SIGUSR1)
    wait_for(lambda: monitors()['HEADLESS-2']['name'] == 'file', 'the name of the file')
    window = json.loads(shalec('query', '--windows').stdout)[0]['id']
    for screens in ('"HEADLESS-2", "any"', '"HEADLESS-2"', '"HEADLESS-2", "HEADLESS-1"'):
        reload(f'monitor("{side}", {{name = "file"}}) workspace("base", {{"HEADLESS-1"}})'
               f'workspace("one", {{{screens}}}) workspace("two", {{{screens}}})')
        for name in ('file', 'given'):
            shalec('monitor', 'HEADLESS-2', '-n', name)
            shalec('node', window, '-d', name + '/two')
            for away, back in ((('--pos', '100,50'), ('--pos', f'{width},0')),
                               (('--enabled', 'false'), ('--enabled', 'true'))):
                shalec('monitor', name, *away)
                check(name not in shalec('query', '-M').stdout.split() or screens == '"HEADLESS-2"', f'{name} did not go')
                p = shalec('monitor', name, *back, ok=False)
                if p.returncode != 0:
                    shalec('monitor', 'HEADLESS-2', *back)
                on = next(w for w in json.loads(shalec('query', '--windows').stdout) if w['id'] == window)
                got = (p.stdout + p.stderr, monitors()['HEADLESS-2']['name'], on['monitor']['name'], on['desktop']['name'],
                       shalec('query', '-D', '-m', 'HEADLESS-2').stdout.split())
                check(got == ('', name, name, 'two', ['one', 'two']), f'{screens}, {away}: {name} came back as {got}')
    # A reload names it too: a mirror that stays one, then a screen that it turns on.
    for away, line, name in ((('--pos', '100,50'), '', 'file2'), (('--enabled', 'false'), ', enabled = true', 'file')):
        shalec('monitor', 'HEADLESS-2', *away)
        write_config(env, f'monitor("{side}", {{name = "{name}"{line}}})')
        server.send_signal(signal.SIGUSR1)
        wait_for(lambda: shalec('monitor', name, '--pos', f'{width},0', ok=False).returncode == 0, f'the reload to name it {name}')
        check(monitors()['HEADLESS-2']['name'] == name, f'after a reload with {name}: {monitors()["HEADLESS-2"]}')
    # Another screen took the name in the meantime: the name is of that screen, also after the return.
    shalec('monitor', 'HEADLESS-2', '-n', 'given')
    shalec('monitor', 'given', '--pos', '100,50')
    shalec('monitor', 'HEADLESS-1', '-n', 'given')
    shalec('monitor', 'given', '--pos', '0,0')
    check(monitors()['HEADLESS-2']['mirror_region'], 'the name found the mirror, not the screen that has it now')
    shalec('monitor', 'HEADLESS-2', '--pos', f'{width},0')
    check(monitors()['HEADLESS-2']['name'] == 'file', f'two screens have one name: {monitors()}')
finally:
    for proc in processes:
        proc.kill()
    server.terminate()
    try:
        server.wait(timeout=5)
    except subprocess.TimeoutExpired:
        server.kill()

if failures:
    print(open(os.path.join(runtime, 'shale.log')).read()[-2000:], file=sys.stderr)
    sys.exit(1)
print('monitor_mirror_contract: all checks passed')
