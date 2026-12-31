#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Records the real output of shale's programs for the demo pages, from a headless shale, into docs/demos/outputs/.

The pages show these files whole. make demo-outputs runs this on the debug build: it needs the test binaries, as the
contracts do. Numbers such as IDs and times differ from run to run.
usage: record-outputs.py BUILD_DIR"""
import json
import socket
import tempfile
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(sys.argv[1]).resolve()
OUT = ROOT / 'docs/demos/outputs'
os.environ.update(SHALE_BIN=str(BUILD / 'src/shale'), SHALEC_BIN=str(BUILD / 'shalec/shalec'),
                  WAYLAND_CLIENT_BIN=str(BUILD / 'test/wayland_test_client'),
                  INPUT_DRIVER_BIN=str(BUILD / 'test/wayland_input_driver'), WLR_RENDERER_FORCE_SOFTWARE='1')
sys.path.insert(0, str(ROOT / 'test/support'))
from session import Keyboard, Session  # noqa: E402

CONFIG = '''
config{outer_gap = 8, inner_gap = 8, ["corner.radius"] = 10, ["blur.enabled"] = true}
bind("super+Return", "foot", {label = "Terminal"})
bind("XF86AudioPlay", "playerctl play-pause", {label = "Play or pause", while_locked = true})
bind("super+Right", "shalec node -f east", {repeat_delay_ms = 300, repeat_interval_ms = 40})
rule("editor", {opacity = 0.95, corner = 16})
rule("film", {state = "floating", size = "640x50%", position = "-20,100%"})
rule("term:*:*", {x11_popup_focus = false})
config_for("1", "layout.default", "columns")
autostart("true")
command("names", function()
    local names = {}
    for _, w in pairs(shale.get("window")) do names[#names + 1] = w.app_id end
    table.sort(names)
    return table.concat(names, ", ")
end)
command("monitors", function() return table.concat(shale.monitors(), "\\n") end)
command("tiles", function() return #shale.query("-T").root.children .. " tiles at the top of the tree" end)
command("later", function()
    shale.after(100, function() shale.run("config", "outer_gap", 12) end)
    return "outer_gap becomes 12 in 100 ms"
end)
'''


def save(name, text):
    (OUT / name).write_text(text if text.endswith('\n') else text + '\n')


def shale(*args, config=None, env=None):
    # argv[0] is "shale", as when it is installed, so the help shows no path of this machine.
    run = subprocess.run(['shale', *args, *([config] if config else [])], executable=os.environ['SHALE_BIN'],
                         capture_output=True, text=True, env=env)
    return run.stdout + run.stderr


def exchange(s):
    """One connection to the event stream: hello, watch, the full state, a command and its answer, and the patch."""
    sock = socket.socket(socket.AF_UNIX)
    sock.settimeout(10)
    sock.connect(str(s.path / 'shale-stream'))
    lines, buffer = [], b''

    def read():
        nonlocal buffer
        while b'\n' not in buffer:
            buffer += sock.recv(1 << 16)
        line, buffer = buffer.split(b'\n', 1)
        lines.append('shale:  ' + line.decode())
        return json.loads(line)

    def send(message):
        lines.append('client: ' + json.dumps(message, separators=(',', ':')))
        sock.sendall(json.dumps(message).encode() + b'\n')

    read()
    send({'type': 'watch'})
    read()
    send({'type': 'do', 'id': 1, 'args': ['config', 'outer_gap', '20']})
    while read()['type'] != 'done':
        pass
    sock.close()
    return '\n'.join(line if len(line) < 300 else f'{line[:300]} ... ({len(line)} bytes in all)' for line in lines)


def main():
    OUT.mkdir(exist_ok=True)
    save('shale-help.console', '$ shale --help\n' + shale('--help'))
    save('shale-version.console', '$ shale --version\n' + shale('--version'))
    with tempfile.TemporaryDirectory() as folder:
        bad = Path(folder) / 'init.lua'
        bad.write_text('config("outer_gap", 8)\nconfig("outer_gapp", 8)\nconfig("corner.radius", "round")\n'
                       'rule("firefox", {opacity = 2})\nbind("super+Return", "foot")\n')
        checked = subprocess.run([os.environ['SHALE_BIN'], '--check-config', 'init.lua'], capture_output=True, text=True,
                                 cwd=folder)
        save('check-config.console', '$ cat init.lua\n' + bad.read_text() + '$ shale --check-config init.lua\n'
             + checked.stdout + checked.stderr + f'$ echo $?\n{checked.returncode}\n')

    with Session(CONFIG) as s:
        keyboard = Keyboard(s)
        editor, term = s.client(), s.client()
        editor('open', 'editor')
        term('open', 'term')
        s.ipc('config', '-w', '2', 'layout.default', 'tree')
        shalec = os.environ['SHALEC_BIN']
        env = {**s.env, 'PATH': f'{Path(shalec).parent}:{os.environ["PATH"]}'}

        def run(*args, name=None, cmd=None):
            out = subprocess.run(args, capture_output=True, text=True, env=env).stdout
            shown = cmd or ' '.join(['shalec' if a == shalec else a for a in args])
            if name:
                save(name, out)
            return f'$ {shown}\n{out}'

        save('query-tree.json', s.ipc('query', '-T'))
        window = next(iter(s.state().windows))
        save('query-node.json', s.ipc('query', '-T', '-n', window))
        for flag in ('devices', 'layer-surfaces', 'effects', 'perf', 'blur'):
            save(f'query-{flag}.json', s.ipc('query', f'--{flag}'))
        once = subprocess.run([shalec, 'watch', '--once'], capture_output=True, text=True, env=env).stdout
        save('watch-once.json', json.dumps(json.loads(once), indent=1))
        save('wm-binds.console', run(shalec, 'wm', '--bind', 'super+m', '--label', 'Mail', '--', 'thunderbird')
             + run(shalec, 'wm', '--bind', 'super+v', '--repeat-delay', '250', '--repeat-interval', '30', '--',
                   'wpctl set-volume @DEFAULT_SINK@ 5%+')
             + run(shalec, 'wm', '--unbind', 'super+m') + run(shalec, 'wm', '--binds'))
        save('config.console', run(shalec, 'config', 'outer_gap') + run(shalec, 'config', 'outer_gap', '16')
             + run(shalec, 'config', 'outer_gap') + run(shalec, 'config', '-w', '1', 'layout.default')
             + run(shalec, 'config', '-m', 'HEADLESS-1', 'tilt', '1.5') + run(shalec, 'config', '-m', 'HEADLESS-1', 'tilt')
             + run(shalec, 'config', 'keyboard.repeat_rate') + run(shalec, 'config', 'session.vt_switching')
             + run(shalec, 'config', 'xwayland.enabled') + run(shalec, 'config', 'render.allow_tearing'))
        save('rules.console', run(shalec, 'rule', '-a', 'mpv', 'state=floating', 'size=640x50%') + run(shalec, 'rule', '-l')
             + run(shalec, 'rule', '-r', 'all') + run(shalec, 'rule', '-l'))
        save('lua.console', run(shalec, 'lua', 'names') + run(shalec, 'lua', 'monitors') + run(shalec, 'lua', 'tiles')
             + run(shalec, 'lua', 'later'))
        save('stream.txt', exchange(s))
        keyboard.close()

    # The init.lua that the home-manager module writes from docs/demos/outputs/home.nix.
    flake = f'builtins.getFlake "git+file://{ROOT}"'
    save('nix-init.lua', subprocess.run(['nix', 'eval', '--raw', '--impure', '--expr',
                                         f'import {ROOT}/docs/demos/outputs/init.nix {{ flake = {flake}; }}'],
                                        capture_output=True, text=True, check=True).stdout)

    # The welcome text, in a session with the default config.
    with Session((ROOT / 'contrib/init.lua').read_text()) as s:
        env = {**s.env, 'PATH': f'{Path(os.environ["SHALEC_BIN"]).parent}:{os.environ["PATH"]}'}
        keys = subprocess.run([ROOT / 'contrib/shale-keys'], capture_output=True, text=True, env=env).stdout
        save('shale-keys.console', '$ shale-keys\n' + keys)


main()
