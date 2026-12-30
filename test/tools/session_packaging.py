#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Exercise a staged package and isolated environment-import helper."""
import json
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import time

build = Path(os.environ['MESON_BUILD_ROOT'])
with tempfile.TemporaryDirectory(prefix='shale-package-') as temp:
    stage = Path(temp)
    subprocess.run(['meson', 'install', '-C', str(build), '--no-rebuild',
                    '--skip-subprojects', '--destdir', str(stage)], check=True,
                   stdout=subprocess.DEVNULL)
    installed = json.loads(subprocess.check_output(['meson', 'introspect', str(build), '--installed']))
    paths = [stage / value.lstrip('/') for value in installed.values() if isinstance(value, str)]
    launcher = next(p for p in paths if p.name == 'shale-session')
    desktop = next(p for p in paths if p.name == 'shale.desktop')
    portals = next(p for p in paths if p.name == 'shale-portals.conf')
    assert launcher.is_file() and os.access(launcher, os.X_OK)
    assert 'DesktopNames=shale' in desktop.read_text()
    routes = portals.read_text().splitlines()
    portal = 'org.freedesktop.impl.portal.'
    for route in ('default=gtk', portal + 'ScreenCast=wlr', portal + 'Screenshot=wlr',
                  portal + 'Secret=gnome-keyring', portal + 'Inhibit=none'):
        assert route in routes, route
    target = next(p for p in paths if p.name == 'shale-session.target')
    assert target.parts[-4:-1] == ('lib', 'systemd', 'user')
    assert 'BindsTo=graphical-session.target' in target.read_text()
    subprocess.run(['sh', '-n', str(launcher)], check=True)
    # The first config, for a person to copy, with the list of all settings and the plugins beside it.
    first = next(p for p in paths if p.name == 'init.lua' and p.parts[-3:-1] == ('share', 'shale'))
    subprocess.run([str(launcher.with_name('shale')), '--check-config', str(first)], check=True)
    assert os.access(launcher.with_name('shale-keys'), os.X_OK) and launcher.parents[1] == first.parents[2]  # it finds the config
    assert (first.parent / 'reference-config.lua').is_file()
    assert (first.parent / 'plugins/even_columns/init.lua').is_file()
    assert (first.parent / 'examples/zoom.lua').is_file()
    for page in ('shale.1', 'shalec.1'):
        assert next(p for p in paths if p.name == page).is_file()
    # Only the disposable staged binary is replaced; never run/install over the
    # desktop currently used by the person running this test.
    binary = launcher.with_name('shale')
    if os.environ['BUNDLED']:
        libraries = subprocess.check_output(['ldd', str(binary)], text=True)
        assert 'wlroots' not in libraries, libraries
    binary.unlink()  # a write to a program that still runs is ETXTBSY
    binary.write_text('#!/usr/bin/env python3\nimport os,json,sys\nprint(json.dumps({"env":dict(os.environ),"args":sys.argv[1:],"pid":os.getpid(),"exe":sys.argv[0]}))\n')
    binary.chmod(0o755)
    env = dict(os.environ, DBUS_SESSION_BUS_ADDRESS='unix:path=/isolated-test-bus',
               DISPLAY='old-display', WAYLAND_DISPLAY='old-wayland', XDG_STATE_HOME=str(stage / 'state'))
    env.pop('_JAVA_AWT_WM_NONREPARENTING', None)
    env['XDG_DATA_DIRS'] = '/data'
    result = json.loads(subprocess.check_output([str(launcher), '-s', 'argument with spaces'], env=env))
    assert result['args'] == ['-l', str(stage / 'state/shale/shale.log'), '-s', 'argument with spaces']
    assert result['env']['XDG_CURRENT_DESKTOP'] == 'shale'
    assert result['env']['XDG_SESSION_TYPE'] == 'wayland'
    assert result['env']['SHALE_SESSION'] == str(result['pid'])
    assert result['env']['XDG_DATA_DIRS'] == '/data'
    # A session keeps its own version, also when a link to the folder or to the launcher moves later.
    version = launcher.parent.resolve()
    (stage / 'current').symlink_to(version)
    (stage / 'shale-session').symlink_to(stage / 'current/shale-session')
    for link in (stage / 'current/shale-session', stage / 'shale-session'):
        linked = json.loads(subprocess.check_output([str(link)], env=env))
        assert linked['exe'] == str(version / 'shale'), linked['exe']
        assert linked['env']['PATH'] == f"{version}:{env['PATH']}", linked['env']['PATH']
    assert result['env']['_JAVA_AWT_WM_NONREPARENTING'] == '1'
    own = json.loads(subprocess.check_output([str(launcher)], env=dict(env, _JAVA_AWT_WM_NONREPARENTING='0')))
    assert own['env']['_JAVA_AWT_WM_NONREPARENTING'] == '0'
    assert 'DISPLAY' not in result['env'] and 'WAYLAND_DISPLAY' not in result['env']
    bin_dir = stage / 'fake-bin'
    bin_dir.mkdir()
    trace = stage / 'imports.jsonl'
    tool = bin_dir / 'dbus-update-activation-environment'
    imports = ('#!/usr/bin/env python3\nimport os,json,sys\n'
                    'with open(os.environ["IMPORT_TRACE"],"a") as f: f.write(json.dumps({"args":sys.argv[1:],"wayland":os.environ.get("WAYLAND_DISPLAY")})+"\\n")\n'
                    'sys.exit(1 if os.environ.get("FAIL_SYSTEMD") and "--systemd" in sys.argv else 0)\n')
    tool.write_text(imports)
    tool.chmod(0o755)
    systemctl = bin_dir / 'systemctl'
    systemctl.write_text('#!/bin/sh\necho "{\\"systemctl\\":\\"$*\\"}" >>"$IMPORT_TRACE"\n'
                         'case "$*" in *stop*) exec sleep "${STOP_SECONDS:-0}" ;; esac\n')
    systemctl.chmod(0o755)
    env |= {'PATH': str(bin_dir) + ':' + os.environ['PATH'], 'IMPORT_TRACE': str(trace),
            'WAYLAND_DISPLAY': 'wayland-isolated'}
    probe = os.environ['SESSION_ENVIRONMENT_PROBE_BIN']
    # A shale that runs inside a session inherits SHALE_SESSION, but only the launcher's own is a session.
    for inherited in (None, '1', str(os.getpid())):
        env.pop('SHALE_SESSION', None)
        if inherited:
            env['SHALE_SESSION'] = inherited
        subprocess.run([probe], env=env, check=True)
        assert not trace.exists(), inherited
    session = ['sh', '-c', 'SHALE_SESSION=$$ exec "$0"', probe]
    started = '--user --no-block start shale-session.target'
    # The probe starts the session, then imports again as Xwayland does: the target starts once.
    subprocess.run(session, env=env, check=True)
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    assert [row.get('systemctl') for row in rows] == [
        None, '--user stop graphical-session.target',
        started, None], rows
    assert '--systemd' in rows[0]['args'] and rows[0]['wayland'] == 'wayland-isolated'
    trace.unlink()
    # A unit that hangs on stop must not hold the login. shale blocks SIGTERM, and a child inherits that.
    begin = time.monotonic()
    hung = subprocess.run(session, env=dict(env, STOP_SECONDS='20'), check=True, stderr=subprocess.PIPE, text=True,
                          preexec_fn=lambda: signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGTERM]))
    assert time.monotonic() - begin < 10, 'the stop has no limit'
    assert 'did not stop in 5 s' in hung.stderr, hung.stderr
    assert started in trace.read_text()
    trace.unlink()
    # So must a session bus that hangs. Both ways to import are tried, now and as for Xwayland.
    tool.write_text('#!/bin/sh\nexec sleep 60\n')
    begin = time.monotonic()
    hung = subprocess.run(session, env=env, check=True, stderr=subprocess.PIPE, text=True, timeout=40)
    assert time.monotonic() - begin < 30 and 'session environment import failed' in hung.stderr, hung.stderr
    tool.write_text(imports)
    env['FAIL_SYSTEMD'] = '1'
    subprocess.run(session, env=env, check=True)
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    assert ['--systemd' in row['args'] for row in rows] == [True, False, True, False], rows
print('staged session/portal files, launcher environment, gated D-Bus import, session target and non-systemd fallback PASS; no real session bus or portal was changed')
