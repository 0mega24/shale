#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""contrib/plugins/restore: the programs of the last session start again, and each window goes to its old place. A session
here ends as in a crash, by SIGKILL, unless a row needs the usual end. `places`: what comes back. `tabs`: their rows. `starts`: which program
starts, how often, and with which words. `files`: what is written, and when. `ends`: a
logout and a crash. `early`: what happens before the restore has ended."""
import re
import shutil
import signal
import stat
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402

# A machine with much to do: windows open before the plugin begins.
BUSY = 'local after = shale.after shale.after = function(ms, run) after(ms == 10 and 500 or ms, run) end'
LOOK = '''config{border_width = 0, outer_gap = 0}
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
'''
FIELDS = ('app_id', 'state', 'fullscreen', 'flags')


class Home:
    """What stays between two sessions: the state, and the programs with their desktop files."""

    def __init__(self, folder):
        self.path = Path(folder)
        self.state, self.starts = self.path/'state/shale/restore', self.path/'starts'
        self.starts.write_text('')
        (self.path/'data/applications').mkdir(parents=True)
        # Opens the windows that it is told, and writes down its words.
        self.program = self.path/'a program'
        self.program.write_text(f'''#!/bin/sh
line=$(printf '%s|' "$@"); echo "$line" >> '{self.starts}' # in one piece: others write too
for name in $1; do (echo "open $name"; exec sleep 40) | "$WAYLAND_CLIENT_BIN" > /dev/null & done
wait
''')
        self.program.chmod(0o755)

    def desktop(self, app, words=None, more=''):
        (self.path/f'data/applications/{app}.desktop').write_text(
            f'[Desktop Action new]\nExec=false\n[Desktop Entry]\nType=Application\nExec="{self.program}" {words or app}\n{more}')

    def script(self, app, text):
        """A program of its own, whose window is on two in the file."""
        path = self.path/f'{app} program'
        path.write_text(f"""#!/bin/sh\necho '{app}|' >> '{self.starts}'\n{text}\n""")
        path.chmod(0o755)
        (self.path/f'data/applications/{app}.desktop').write_text(f'[Desktop Entry]\nExec="{path}"\n')

    def session(self, options='', more='', monitors='2', first=''):
        session = Session(f'{LOOK}{first}\nplugin("restore", {{wait = 1, {options}}})\n{more}', WLR_HEADLESS_OUTPUTS=monitors,
                          XDG_STATE_HOME=str(self.path/'state'), XDG_DATA_HOME=str(self.path/'data'), XDG_DATA_DIRS='/nowhere')
        shutil.copytree(ROOT/'contrib/plugins', session.path/'config/shale/plugins')
        return session

    def started(self):
        return self.starts.read_text().splitlines()

    def saved(self):
        """The lines of the newest whole file, without its number."""
        files = [(self.state/name).read_text().splitlines() for name in 'ab']
        return max((int(lines[0]), lines[1:-1]) for lines in files if lines and lines[-1] == 'end')[1]


def crash(session):
    session.server.kill()
    session.server.wait()
    session.__exit__(True, None, None)


def windows(session):
    return sorted(([w[key] for key in FIELDS] + [w['subspace']['name'], w['box']] for w in session.state().listed()), key=str)


def wait_saved(session, home, count, what):
    session.until(lambda: any((home.state/n).read_text() for n in 'ab') and len(home.saved()) == count, what)


def at_once(row, rows):
    """Each row has a home of its own, and most of its time it waits for the clock of the plugin."""
    def run(args):
        with tempfile.TemporaryDirectory() as folder:
            row(Home(folder), *args)
    with ThreadPoolExecutor(len(rows)) as pool:
        for _ in pool.map(run, rows):  # it raises what a row raised
            pass


def places(home):
    for app in 'plain', 'float', 'term', 'full', 'stuck':
        home.desktop(app)
    session = home.session()
    session.__enter__()
    client = session.client()
    for name in ('plain', 'float', 'term', 'full', 'stuck'):
        client('open', name)
    other = session.client()  # the second window of a program is another process
    other('open', 'term')
    client('open', 'question', 'dialog', 'plain')

    def of(name):
        return [w['id'] for w in session.state().listed() if w['app_id'] == name]
    session.ipc('node', of('plain')[0], '-w', 'side')
    session.ipc('node', of('float')[0], '-t', 'floating', '-w', 'two')
    session.ipc('node', of('float')[0], '-z', 'right', '-40', '0', '-v', '33', '-21')
    session.ipc('node', of('term')[1], '-w', 'two')
    session.ipc('node', of('full')[0], '-t', 'fullscreen')
    session.ipc('node', of('stuck')[0], '-g', 'sticky=on')
    want = [w for w in windows(session) if w[0] != 'question']
    wait_saved(session, home, 6, 'the file')
    # On a slow machine the first save comes before the last change.
    session.until(lambda: any('sticky' in line for line in home.saved()),
                  'the last change in the file')
    crash(session)
    with home.session() as session:
        session.until(lambda: len(session.state().listed()) == 6, lambda: f'the windows: {windows(session)}, {home.started()}, {home.saved()}')
        time.sleep(.2)  # a floating one gets its box a moment later
        got = windows(session)
        # Where the tiles of a workspace stand among themselves depends on which program is faster.
        for a, b in zip(got, want):
            if a[1] == 'tiled' and a[4] != 'side':
                a[5] = b[5] = None
        assert got == want, f'{got}, not {want}'
        assert sorted(home.started()) == ['float|', 'full|', 'plain|', 'stuck|', 'term|', 'term|'], home.started()
        assert session.config_errors() == [], session.config_errors()
    (home.state/'mark').write_text('')  # it ended too early to be sure of its programs
    with home.session(monitors='1') as session:  # the second monitor is away
        session.until(lambda: len(session.state().listed()) == 6, lambda: f'the windows: {windows(session)}, {home.started()}, {home.saved()}')
        assert [w[4] for w in windows(session) if w[0] == 'plain'] == ['side'], windows(session)
        assert session.config_errors() == [], session.config_errors()


TABS = 'config{["tabs.enabled"] = true, ["tabs.new_window"] = "join"}'


def tabs(home):
    """A row comes back with its order, also on a workspace that no monitor shows, whichever program is first."""
    names = 'a', 'b', 'c', 'd', 'alone', 'x', 'y'
    for i, app in enumerate(names):
        home.script(app, f'sleep {(len(names) - i) * .2:.1f}; (echo "open {app}"; exec sleep 40) | "$WAYLAND_CLIENT_BIN" > /dev/null')

    def rows(session):
        app = {w['id']: w['app_id'] for w in session.state().listed()}
        return sorted([app[int(tab, 16)] for tab in re.findall('0x[0-9a-f]+', row)] for name in ('one', 'two')
                      for row in re.findall(r'"tabs":\[(.*?)\]', session.ipc('query', '-T', '-w', name)))
    want = [['c', 'a', 'd', 'b'], ['y', 'x']]
    session = home.session(more=TABS)
    session.__enter__()
    client = session.client()

    def node(name, *args):
        ids = {w['app_id']: w['id'] for w in session.state().listed()}
        session.ipc('node', ids[name], *(ids.get(arg, arg) for arg in args))
    for name in names:
        client('open', name)
        node(name, *(['-w', 'two'] if name in 'xy' else ['--tab', 'a'] if name == 'b' else ['--tab-order', '0'] if name == 'c' else ['--untab'] if name == 'alone' else ['-f']))
    node('y', '--tab', 'x')
    node('y', '--tab-order', '0')
    node('d', '--tab', 'a')
    assert rows(session) == want, rows(session)
    wait_saved(session, home, 7, 'the file')
    session.until(lambda: sum(line.count('\t') == 6 for line in home.saved()) == 6, 'the rows in the file')
    crash(session)
    with home.session(more=TABS) as session:
        session.until(lambda: len(session.state().listed()) == 7 and rows(session) == want,
                      lambda: f'{rows(session)}, not {want}: {home.saved()}')
        assert session.config_errors() == [], session.config_errors()


def write_file(home, *apps, name='a', number=1, end='end\n'):
    home.state.mkdir(parents=True, exist_ok=True)
    (home.state/name).write_text(f'{number}\n' + ''.join(f'{app}\tone\tHEADLESS-1\ttiled\t\t0 0 0 0\n' for app in apps) + end)


def start_rows(home):
    odd = 'x "a \\\\"b\\\\" \\\\$HOME `id` \'c\'" %u --name=%c 100%% %F ; $(id)'
    return [
            # it opens two windows itself, so it starts once; a terminal starts once for each
            ('a browser', ['web', 'web', 'web'], '', lambda: home.desktop('web', '"web web web"'), ['web web web|']),
            ('each word is a word', ['odd'], '', lambda: home.desktop('odd', odd),
             ["x|a \"b\" $HOME `id` 'c'|--name=|100%|;|$(id)|"]),
            ('a table', ['Table', 'table'], f'programs = {{Table = "\'{home.program}\' Table"}}', lambda: None, ['Table|']),
            ('small letters', ['Small'], '', lambda: home.desktop('small', 'Small'), ['Small|']),
            ('in a terminal', ['top'], '', lambda: home.desktop('top', more='Terminal=true\n'), []),
            ('in a terminal, with a table', ['top'], f'programs = {{top = "\'{home.program}\' top"}}', lambda: None, ['top|']),
            ('a path', ['../applications/evil', '.evil', '/evil'], '', lambda: (home.desktop('evil'), home.desktop('.evil')), []),
            ('skip', ['web'], 'skip = {"web"}', lambda: None, []),
            ('an autostart', ['auto'], '', lambda: home.desktop('auto'), ['auto|']),
            ('it never comes', ['never', 'plain'], '', lambda: (home.desktop('never', '""'), home.desktop('plain')), ['plain|', '|'])]


def start(home, row):
    what, apps, options, more, want = start_rows(home)[row]
    more()
    write_file(home, *apps)
    extra = f'''autostart("'{home.program}' auto")''' if what == 'an autostart' else ''
    with home.session(options + (', ' if options else '') + 'give_up = 5', extra) as session:
        end = time.monotonic() + 4.5  # one that should not start has the time to do it
        session.until(lambda: len(home.started()) >= len(want), lambda: f'{what}: {home.started()}, not {want}')
        time.sleep(max(0, end - time.monotonic()))
        got = home.started()
        assert sorted(got) == sorted(want), f'{what}: {got}, not {want}'
        assert session.config_errors() == [], (what, session.config_errors())
    print(f'{what}: ok', flush=True)


def starts(home):
    at_once(start, [(row,) for row in range(len(start_rows(home)))])


def files(home):
    """Each step is a session with the state of the one before."""
    home.desktop('plain')
    home.desktop('bomb')

    def modes():
        return {p.name: oct(stat.S_IMODE(p.stat().st_mode)) for p in [home.state, *home.state.iterdir()]}
    session = home.session()
    session.__enter__()
    client = session.client()
    client('open', 'plain')
    client('title', 'plain', 'secret')
    wait_saved(session, home, 1, 'the file')
    want = {'restore': '0o700', 'a': '0o600', 'b': '0o600', 'mark': '0o600'}
    assert modes() == want, modes()
    assert not any('secret' in p.read_text() for p in home.state.iterdir()), 'a title is in the file'
    before = [(home.state/n).read_text() for n in 'ab']
    client('title', 'plain', 'other')
    time.sleep(2.5)
    assert before == [(home.state/n).read_text() for n in 'ab'], 'a title writes the file'
    client('open', 'bomb')
    wait_saved(session, home, 2, 'the second file')
    assert modes() == want, modes()
    session.signal(signal.SIGUSR1)
    time.sleep(2)
    assert home.started() == [], 'a reload starts programs'
    # The end of a session closes all windows, and that is not saved.
    session.ipc('wm', '-q')
    session.server.wait()
    session.__exit__(True, None, None)
    assert len(home.saved()) == 2, home.saved()
    # The newest file is broken: the one before counts.
    newest = max('ab', key=lambda n: int((home.state/n).read_text().split()[0]))
    text = (home.state/newest).read_text()
    (home.state/newest).write_text(text[:-6])
    session = home.session()
    session.__enter__()
    session.until(lambda: home.started() == ['plain|'], 'one program')
    assert (home.state/'mark').read_text() != '', 'no mark while programs start'
    (home.state/newest).write_text(text)
    crash(session)
    # That one ended while its programs were starting. The next one starts none, but a window gets its place.
    write_file(home, 'plain', 'bomb', number=90)
    (home.state/'a').write_text((home.state/'a').read_text().replace('bomb\tone', 'bomb\ttwo'))
    home.starts.write_text('')
    with home.session() as session:
        time.sleep(2.5)
        assert home.started() == [], 'it starts programs after a crash'
        session.client()('open', 'bomb')
        session.wait(lambda: [w[4] for w in windows(session)] == ['two'], 'the place')
        assert session.log.read_text(errors='replace').count('restore: ') == 1, 'the log'
        assert session.config_errors() == [], session.config_errors()
    for number, name, broken in ((91, 'b', 'plain\tone\n'), (92, 'a', '\0\xff')):  # nothing of these counts
        (home.state/name).write_text(f'{number}\n{broken}end\n', encoding='latin-1')
        (home.state/'mark').write_text('')
        with home.session() as session:
            time.sleep(1.5)
            assert home.started() == [] and session.config_errors() == [], (home.started(), session.config_errors())


def end(home, what, stop, want):
    """A logout while the mark is there is no crash, and the windows that it closes stay in the file."""
    home.desktop('plain')
    home.desktop('bomb')
    write_file(home, 'plain', 'bomb', number=90)
    (home.state/'b').write_text('')
    (home.state/'mark').write_text('')
    for wanted in ['bomb|', 'plain|'], want:
        home.starts.write_text('')
        session = home.session()
        session.__enter__()
        if wanted:
            session.until(lambda: sorted(home.started()) == wanted, lambda: f'{what}: {home.started()}, not {wanted}')
        else:
            time.sleep(3)
            assert home.started() == [], f'{what}: {home.started()}'
        assert (home.state/'mark').read_text() != '', f'{what}: no mark'
        stop(session)
        session.server.wait()
        session.__exit__(True, None, None)
        assert sorted(line.split('\t')[0] for line in home.saved()) == ['bomb', 'plain'], f'{what}: {home.saved()}'


def ends(home):
    at_once(end, [('wm -q', lambda s: s.ipc('wm', '-q'), ['bomb|', 'plain|']),
                  ('SIGTERM', lambda s: s.server.send_signal(signal.SIGTERM), ['bomb|', 'plain|']),
                  ('SIGKILL', lambda s: s.server.kill(), [])])


OPENS = '(echo "open %s"; exec sleep %s) | "$WAYLAND_CLIENT_BIN" > /dev/null'


def file_on_two(home, *apps):
    write_file(home, *apps, number=90)
    (home.state/'a').write_text((home.state/'a').read_text().replace('\tone\t', '\ttwo\t'))
    for name in 'b', 'mark':
        (home.state/name).write_text('')


def places_of(session):
    return sorted((w[0], w[4]) for w in windows(session))


def splash(home):
    """The first window of a program closes, and its real one comes. The file is written after the restore."""
    home.script('splash', '\n'.join([OPENS % ('splash', 1), 'sleep .5', OPENS % ('splash', 40)]))
    file_on_two(home, 'splash')
    with home.session() as session:
        for want in [('splash', 'two')], [], [('splash', 'two')]:
            session.until(lambda: places_of(session) == want,
                          lambda: f'splash: {places_of(session)}, not {want}')
        time.sleep(8)
        assert [line.split('\t')[1] for line in home.saved()] == ['two'], home.saved()
        session.client()('open', 'later')
        wait_saved(session, home, 2, 'the end of the restore')
        assert home.started() == ['splash|'], home.started()


def reload(home, wait, started, first=''):
    """Before and after the first start: no place is lost, and each program starts once."""
    home.script('slow', 'sleep 3\n' + OPENS % ('slow', 40))
    file_on_two(home, 'slow', 'auto', 'there')
    with home.session(f'wait = {wait}, skip = {{"auto", "there"}}', first=first) as session:
        client = session.client()
        client('open', 'there')
        end = time.monotonic() + 20
        while home.started() != started or places_of(session) != [('there', 'two')]:  # a start is no event
            assert time.monotonic() < end, (wait, home.started(), places_of(session))
            time.sleep(.05)
        session.signal(signal.SIGUSR1)
        time.sleep(3.5)
        client('open', 'auto')
        want = [('auto', 'two'), ('slow', 'two'), ('there', 'two')]
        session.until(lambda: places_of(session) == want,
                      lambda: f'{wait}: {places_of(session)}, not {want}')
        assert len(home.saved()) == 3 and home.started() == ['slow|'], (wait, home.saved(), home.started())
        assert session.config_errors() == [], session.config_errors()


def early(home):
    at_once(lambda own, row, *args: row(own, *args), [(splash,), (reload, 3, []), (reload, 1, ['slow|']), (reload, 1, ['slow|'], BUSY)])


with tempfile.TemporaryDirectory() as folder:
    {'places': places, 'tabs': tabs, 'starts': starts, 'files': files, 'ends': ends, 'early': early}[sys.argv[1]](Home(folder))
