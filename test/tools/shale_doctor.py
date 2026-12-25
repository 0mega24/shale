#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""contrib/shale-doctor against stub busctl and systemctl: each fault gives its line and exit status."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

BUSCTL = r'''#!/bin/sh
case "$*" in
*AvailableSourceTypes) [ -n "$SOURCES" ] && echo "u $SOURCES" ;;
*introspect*org.freedesktop.Secret.Collection)
	[ -n "$LOCKED" ] && printf '.Label property s "Login" emits-change\n.Locked property b %s emits-change\n' "$LOCKED" ;;
*list*) [ -z "$NO_BUS" ] && for name in $NAMES; do echo "$name 42 stub user :1.1 - - -"; done ;;
*) exit 1 ;;
esac
'''
PORTAL = 'org.freedesktop.impl.portal.desktop.'
NAMES = [PORTAL + 'wlr', PORTAL + 'gtk', 'org.freedesktop.secrets', 'org.freedesktop.Notifications',
         'org.kde.StatusNotifierWatcher']


def without(name):
    return {'NAMES': ' '.join(n for n in NAMES if n != name)}


with tempfile.TemporaryDirectory(prefix='shale-doctor-') as temp:
    stage = Path(temp)
    (stage / 'bin').mkdir()
    (stage / 'old').mkdir()
    for path, text in (('bin/busctl', BUSCTL), ('bin/systemctl', '#!/bin/sh\nexit ${TARGET:-0}\n'),
                       ('bin/shale', '#!/bin/sh\n'), ('bin/shalec', '#!/bin/sh\n'),
                       ('bin/Xwayland', '#!/bin/sh\n'), ('old/shalec', '#!/bin/sh\n')):
        (stage / path).write_text(text)
        (stage / path).chmod(0o755)
    pipewire = socket.socket(socket.AF_UNIX)
    pipewire.bind(str(stage / 'pipewire-0'))
    # The stubs and the plain tools only, so an Xwayland of the machine does not count.
    (stage / 'tools').mkdir()
    for tool in ('sh', 'grep', 'readlink', 'dirname'):
        source = subprocess.check_output(['sh', '-c', f'command -v {tool}'], text=True).strip()
        (stage / 'tools' / tool).symlink_to(source)
    path = f'{stage}/bin:{stage}/tools'
    good = {'PATH': path, 'XDG_RUNTIME_DIR': temp, 'SHALE_SESSION': '42', 'XDG_CURRENT_DESKTOP': 'shale',
            'SOURCES': '3', 'LOCKED': 'false', 'NAMES': ' '.join(NAMES)}
    failed = False
    # Fault, what it changes, the line that names it ('' for none), exit status.
    for fault, change, line, status in (
            ('none', {}, '', 0),
            ('started without the launcher', {'SHALE_SESSION': ''}, 'missing: session', 1),
            ('another desktop name', {'XDG_CURRENT_DESKTOP': 'sway'}, 'missing: session', 1),
            ('shalec of another version', {'PATH': f'{stage}/old:{path}'}, 'missing: one version', 1),
            ('no session bus', {'NO_BUS': '1', 'SOURCES': ''}, 'missing: session bus', 1),
            ('no portal', {'SOURCES': ''}, 'missing: portal', 1),
            ('portal without windows', {'SOURCES': '1'}, 'missing: portal', 1),
            ('foreign backend', {'NAMES': ' '.join(NAMES + [PORTAL + 'hyprland'])}, f'warning: {PORTAL}hyprland', 0),
            ('no keyring', {'LOCKED': ''}, 'warning: keyring', 0),
            ('locked keyring', {'LOCKED': 'true'}, 'warning: keyring', 0),
            ('no notifications', without('org.freedesktop.Notifications'), 'missing: notifications: no program shows them; start one, such as mako', 1),
            ('no tray', without('org.kde.StatusNotifierWatcher'), 'warning: tray', 0),
            ('no audio', {'XDG_RUNTIME_DIR': '/nonexistent'}, 'missing: audio', 1),
            ('target not active', {'TARGET': '3'}, 'missing: shale-session.target', 1),
            ('no systemd', {'hide': 'systemctl'}, '', 0),
            ('no Xwayland', {'hide': 'Xwayland'}, 'missing: Xwayland', 1)):
        env = good | change
        hide = env.pop('hide', None)
        if hide:
            (stage / 'bin' / hide).rename(stage / 'hidden')
        run = subprocess.run(['sh', sys.argv[1]], env=env, capture_output=True, text=True)
        if hide:
            (stage / 'hidden').rename(stage / 'bin' / hide)
        faults = [found for found in run.stdout.splitlines() if not found.startswith('ok: ')]
        want = [line] if line else []
        if run.returncode != status or run.stderr or len(faults) != len(want) or \
                any(not found.startswith(text) for found, text in zip(faults, want)):
            print(f'{fault}: want {want} and exit {status}, got {faults} and exit {run.returncode} {run.stderr}')
            failed = True
sys.exit(failed)
