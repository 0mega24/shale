#!/usr/bin/env python3
"""Real lock-protocol and capture regression with two headless outputs."""
from pathlib import Path
import json
import signal
import subprocess
import tempfile
import time
from desktop_session import headless_env, start_shale, wait_until

processes = []
handles = []
with tempfile.TemporaryDirectory(prefix='shale-lock-contract-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='2')

    def start(binary, label, *args, extra=None):
        log = Path(runtime) / (label + '.log')
        stream = log.open('w')
        handles.append(stream)
        process = subprocess.Popen([env[binary], *args], env=env | (extra or {}),
                                   stdin=subprocess.PIPE, stdout=stream,
                                   stderr=subprocess.STDOUT, text=True)
        processes.append(process)
        return process, log

    def wait_for(process, log, marker, timeout=8):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            exited = process.poll() is not None  # before the read: its last lines count
            text = log.read_text()
            if marker in text:
                return
            if exited:
                raise AssertionError(f'{log.name}: exited {process.returncode}: {text[-3000:]}')
            time.sleep(.02)
        raise AssertionError(f'{log.name}: missing {marker}: {log.read_text()[-3000:]}')

    def run(binary, *args, expected=0):
        result = subprocess.run([env[binary], *args], env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                timeout=8)
        assert result.returncode == expected, (args, result.returncode, result.stdout)
        return result.stdout

    def not_black(name):
        result = subprocess.run([env['SCREENCOPY_CLIENT_BIN'], '--expect-not-black', name],
                                env=env, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=8)
        assert result.returncode == 0 or 'black=1' in result.stdout, result.stdout
        return result.returncode == 0

    def blank_outputs():
        for name in ('HEADLESS-1', 'HEADLESS-2'):
            run('SCREENCOPY_CLIENT_BIN', '--expect-black', name)

    try:
        compositor_log = Path(runtime) / 'compositor.log'
        compositor = start_shale(env, compositor_log)
        processes.append(compositor)
        run('SHALEC_BIN', 'monitor', 'HEADLESS-1', '-f')
        app, app_log = start('HEADLESS_CLIENT_BIN', 'app',
                             extra={'SHALE_HEADLESS_APP_ID': 'lock-target'})
        wait_for(app, app_log, 'mapped')
        # Discriminating assertion: ordinary content must be visible initially.
        run('SCREENCOPY_CLIENT_BIN', '--expect-not-black', 'HEADLESS-1')
        capture, capture_log = start('EXT_IMAGE_COPY_CLIENT_BIN', 'capture',
                                     'lock-target', '--wait-stopped')
        wait_for(capture, capture_log, 'capture-session-ready')
        locker, locker_log = start('LOCK_CLIENT_BIN', 'unmapped-lock')
        wait_for(locker, locker_log, 'locked')
        blank_outputs()
        output_capture, output_capture_log = start(
            'SCREENCOPY_CLIENT_BIN', 'locked-output-capture',
            'HEADLESS-1', '--expect-black', '--frames', '12', '100')
        wait_for(output_capture, output_capture_log, 'captured')
        wait_for(capture, capture_log, 'capture-session-stopped')
        wait_for(app, app_log, 'suspended')  # also a window that a capture session held
        assert capture.wait(timeout=3) == 0
        run('EXT_IMAGE_COPY_CLIENT_BIN', 'lock-target', expected=2)
        # The active client owns unlock; concurrent lock attempts are rejected.
        duplicate, duplicate_log = start('LOCK_CLIENT_BIN', 'duplicate')
        wait_for(duplicate, duplicate_log, 'finished')
        assert duplicate.wait(timeout=3) == 0
        run('SHALEC_BIN', 'monitor', 'HEADLESS-1', '--scale', '2')
        run('SHALEC_BIN', 'monitor', 'HEADLESS-1', '--transform', '90')
        blank_outputs()
        run('SHALEC_BIN', 'monitor', 'HEADLESS-2', '--enabled', 'false')
        run('SHALEC_BIN', 'monitor', 'HEADLESS-2', '--enabled', 'true')
        blank_outputs()
        locker.kill()
        locker.wait(timeout=3)
        blank_outputs()
        assert output_capture.wait(timeout=5) == 0, output_capture_log.read_text()
        assert 'session is locked' in run('SHALEC_BIN', 'overview', expected=1)
        assert 'session is locked' in run('SHALEC_BIN', 'easymotion', expected=1)
        # After a crash a replacement locker may recover without exposing the
        # desktop. Colored lock surfaces also exercise configure/resize paths.
        recovery, recovery_log = start('LOCK_CLIENT_BIN', 'recovery', '--map')
        wait_for(recovery, recovery_log, 'locked')
        wait_for(recovery, recovery_log, 'mapped')
        # The client prints 'mapped' before its commit reaches a rendered frame.
        wait_until(lambda: not_black('HEADLESS-1'), timeout=8,
                   desc='recovery lock surface visible on HEADLESS-1')
        # Two lock surfaces that do not change: shale has nothing to draw (shale-abk6.18).
        def ticks():
            return sum(map(int, Path(f'/proc/{compositor.pid}/stat').read_text().split()[13:15]))
        before = ticks()
        time.sleep(1)
        assert ticks() - before < 20, f'{ticks() - before} CPU ticks in 1 s of a lock at rest'
        run('EXT_IMAGE_COPY_CLIENT_BIN', 'lock-target', expected=2)
        run('SHALEC_BIN', 'monitor', 'HEADLESS-1', '--scale', '1')
        run('SHALEC_BIN', 'monitor', 'HEADLESS-1', '--transform', 'normal')
        recovery.stdin.write('unlock\n')
        recovery.stdin.flush()
        assert recovery.wait(timeout=5) == 0
        run('EXT_IMAGE_COPY_CLIENT_BIN', 'lock-target')
        run('SCREENCOPY_CLIENT_BIN', '--expect-not-black', 'HEADLESS-1')
        # An unlock gives the keyboard back to a floating window, and never to a hidden one (shale-fhid).
        second, second_log = start('HEADLESS_CLIENT_BIN', 'second',
                                   extra={'SHALE_HEADLESS_APP_ID': 'second'})
        wait_for(second, second_log, 'mapped')
        def windows():
            return {w['app_id']: w for w in json.loads(run('SHALEC_BIN', 'query', '--windows'))}

        events, events_log = start('SHALEC_BIN', 'events', 'subscribe', 'node_flag')
        target, floating = windows()['lock-target']['id'], windows()['second']['id']
        for change in ([floating, '-t', 'floating', '-f', floating], [target, '-f', '-g', 'hidden=on']):
            run('SHALEC_BIN', 'node', *change)
            assert windows()['second']['focused'], windows()
            locker, locker_log = start('LOCK_CLIENT_BIN', 'focus-lock')
            wait_for(locker, locker_log, 'locked')
            run('SHALEC_BIN', 'node', target, '-f')  # locked: a hidden window stays hidden
            locker.stdin.write('unlock\n')
            locker.stdin.flush()
            assert locker.wait(timeout=5) == 0
            assert windows()['second']['focused'], (change, windows())
        # Who asks for the hidden window sees it.
        run('SHALEC_BIN', 'node', target, '-f')
        assert windows()['lock-target']['focused'] and windows()['lock-target']['visible'], windows()
        wait_for(events, events_log, f'{target} hidden off')
        # Shutdown while locked must not crash in lock/listener cleanup.
        run('SHALEC_BIN', 'config', 'animation.profile', 'none')
        run('SHALEC_BIN', 'monitor', 'HEADLESS-2', '-f')
        final_locker, final_log = start('LOCK_CLIENT_BIN', 'shutdown-lock')
        wait_for(final_locker, final_log, 'locked')
        blank_outputs()
        # shale-ib0: unplug an output with a new window under its cover. The cover goes first, and
        # the window must not enter the output that goes away.
        covered, covered_log = start('HEADLESS_CLIENT_BIN', 'covered')
        wait_for(covered, covered_log, 'mapped')
        compositor.send_signal(signal.SIGHUP)
        wait_until(lambda: 'HEADLESS-2' not in subprocess.run(
            [env['SHALEC_BIN'], 'query', '-M'], env=env, text=True, capture_output=True).stdout,
            desc='the unplug')
        time.sleep(.1)
        assert compositor.poll() is None, compositor_log.read_text()[-3000:]
        run('SHALEC_BIN', 'wm', '-q')
        assert compositor.wait(timeout=5) == 0, compositor_log.read_text()[-3000:]
        print('session_lock_contract: blanking, crash, recovery, output changes, '
              'capture isolation and clean locked shutdown passed')
    finally:
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=2)
        for stream in handles:
            stream.close()
