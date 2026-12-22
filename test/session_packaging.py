#!/usr/bin/env python3
"""Exercise a staged package and isolated environment-import helper."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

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
    assert 'ScreenCast=wlr' in portals.read_text() and 'default=gtk' in portals.read_text()
    assert any(p.name == 'shale' and 'xdg-desktop-portal-wlr' in str(p) for p in paths)
    subprocess.run(['sh', '-n', str(launcher)], check=True)
    # Only the disposable staged binary is replaced; never run/install over the
    # desktop currently used by the person running this test.
    binary = launcher.with_name('shale')
    binary.write_text('#!/usr/bin/env python3\nimport os,json,sys\nprint(json.dumps({"env":dict(os.environ),"args":sys.argv[1:]}))\n')
    binary.chmod(0o755)
    env = dict(os.environ, DBUS_SESSION_BUS_ADDRESS='unix:path=/isolated-test-bus',
               DISPLAY='old-display', WAYLAND_DISPLAY='old-wayland', XDG_STATE_HOME=str(stage / 'state'))
    env.pop('_JAVA_AWT_WM_NONREPARENTING', None)
    result = json.loads(subprocess.check_output([str(launcher), '-s', 'argument with spaces'], env=env))
    assert result['args'] == ['-l', str(stage / 'state/shale/shale.log'), '-s', 'argument with spaces']
    assert result['env']['XDG_CURRENT_DESKTOP'] == 'shale'
    assert result['env']['XDG_SESSION_TYPE'] == 'wayland'
    assert result['env']['SHALE_SESSION'] == '1'
    assert result['env']['_JAVA_AWT_WM_NONREPARENTING'] == '1'
    own = json.loads(subprocess.check_output([str(launcher)], env=dict(env, _JAVA_AWT_WM_NONREPARENTING='0')))
    assert own['env']['_JAVA_AWT_WM_NONREPARENTING'] == '0'
    assert 'DISPLAY' not in result['env'] and 'WAYLAND_DISPLAY' not in result['env']
    bin_dir = stage / 'fake-bin'
    bin_dir.mkdir()
    trace = stage / 'imports.jsonl'
    tool = bin_dir / 'dbus-update-activation-environment'
    tool.write_text('#!/usr/bin/env python3\nimport os,json,sys\n'
                    'with open(os.environ["IMPORT_TRACE"],"a") as f: f.write(json.dumps({"args":sys.argv[1:],"wayland":os.environ.get("WAYLAND_DISPLAY")})+"\\n")\n'
                    'sys.exit(1 if os.environ.get("FAIL_SYSTEMD") and "--systemd" in sys.argv else 0)\n')
    tool.chmod(0o755)
    env |= {'PATH': str(bin_dir) + ':' + os.environ['PATH'], 'IMPORT_TRACE': str(trace),
            'WAYLAND_DISPLAY': 'wayland-isolated'}
    probe = os.environ['SESSION_ENVIRONMENT_PROBE_BIN']
    env.pop('SHALE_SESSION', None)
    subprocess.run([probe], env=env, check=True)
    assert not trace.exists()
    env['SHALE_SESSION'] = '1'
    subprocess.run([probe], env=env, check=True)
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    assert len(rows) == 1 and '--systemd' in rows[0]['args'] and rows[0]['wayland'] == 'wayland-isolated'
    env['FAIL_SYSTEMD'] = '1'
    subprocess.run([probe], env=env, check=True)
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    assert len(rows) == 3 and '--systemd' not in rows[-1]['args']
print('staged session/portal files, launcher environment, gated D-Bus import and non-systemd fallback PASS; no real session bus or portal was changed')
