#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The two gates of CI. ci-verdict.py on a git repo that plays main and an object that plays GitHub: what it takes back, what it
leaves, and what it tells. ci-twice.py with a make that is red once, twice, or for lack of a network. test/touches is whole, and the
nightly runs all of make check-full.
usage: ci_gates.py BUILD_DIR"""
import contextlib
import io
import json
import os
import re
import runpy
import shutil
import subprocess
import sys
import tempfile
import urllib.error
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]


class GitHub:
    """It takes the place of urlopen(). runs: {sha: conclusion}. It keeps the issues, the comments and the runs that somebody starts."""
    def __init__(self):
        self.runs, self.started, self.issues, self.comments, self.away, self.no_issues = {}, [], [], {}, False, False
        self.no_checks = 0  # how many times GitHub gives no check
        self.checked = None  # the file of the hook of the bare repo, which plays the rule of main

    def __call__(self, request, timeout):
        if self.away or self.no_issues and '/issues?' in request.full_url:
            raise urllib.error.URLError('no network')
        assert request.get_header('Authorization') == 'Bearer s3cret'
        body, path = json.loads(request.data or b'{}'), request.full_url.removeprefix('https://api/repos/me/shale/')
        out = None
        if path.startswith('actions/workflows/ci.yml/runs?'):
            sha = path.split('head_sha=')[1].split('&')[0]
            out = {'workflow_runs': [{'id': 1, 'event': 'push', 'head_branch': 'main', 'status': 'completed', 'conclusion': self.runs[sha]}] if sha in self.runs else []}
        elif path == 'actions/workflows/ci.yml/dispatches':
            self.started.append(body['ref'])
        elif path == 'check-runs':
            if self.no_checks:
                self.no_checks -= 1
                raise urllib.error.URLError('no check now')
            assert (body['name'], body['conclusion']) == ('ci-passed', 'success'), body
            self.checked.write_text(body['head_sha'])
        elif path.startswith('issues?'):
            out = self.issues if path.endswith('page=1') else []
        elif path == 'issues':
            out = body | {'number': 100 + len(self.issues), 'user': {'login': 'github-actions[bot]'}}
            self.issues.append(out)
        elif path.endswith('/comments'):
            self.comments[path.split('/')[1]] = body['body']
        elif request.method == 'PATCH':
            next(issue for issue in self.issues if path == f'issues/{issue["number"]}').update(body)
        else:
            raise AssertionError(path)
        return io.BytesIO(json.dumps(out).encode() if out is not None else b'')


class Main:
    """A clone of a bare repo, with a file a and a green commit."""
    def __init__(self, folder):
        self.bare, self.clone = folder/'bare', folder/'clone'
        self.hub = GitHub()
        subprocess.run(['git', 'init', '-q', '--bare', '-b', 'main', self.bare], check=True)
        subprocess.run(['git', 'clone', '-q', self.bare, self.clone], check=True, stderr=subprocess.DEVNULL)
        self.hub.checked = folder/'checked'
        self.hub.runs[self.merge('start', 'one\n')] = 'success'
        # As the rule of main: a push of the bot needs the check on its commit.
        hook = self.bare/'hooks/update'
        hook.write_text(f'#!/bin/sh\n[ "$1" != refs/heads/main ] || [ -z "$GH_TOKEN" ] || [ "$3" = "$(cat {folder}/checked)" ]\n')
        hook.chmod(0o755)

    def git(self, *args):
        return subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@t', *args], cwd=self.clone, check=True, capture_output=True, text=True).stdout.strip()

    def merge(self, title, text, branch=True):
        """A pull request on main; branch: as a merge of its branch, else one commit."""
        first = self.git('rev-parse', '--quiet', '--verify', 'HEAD') if (self.bare/'refs/heads/main').exists() else ''
        if first:
            self.git('checkout', '-q', '-B', 'main', first)
            self.git('fetch', '-q'), self.git('reset', '-q', '--hard', 'origin/main')
        if first and branch:
            self.git('checkout', '-q', '-b', f'b{len(self.git("log", "--format=%h", "--all").split())}')
        (self.clone/'a').write_text(text)
        self.git('add', 'a'), self.git('commit', '-q', '-m', title)
        if first and branch:
            self.git('checkout', '-q', 'main'), self.git('merge', '-q', '--no-ff', '-m', title, '-')
        self.git('push', '-q', 'origin', 'HEAD:main')
        return self.git('rev-parse', 'HEAD')

    def verdict(self, sha, jobs, before=None):
        """jobs: {name: (result, red, flaky, unpicked)}. (status, text)"""
        needs = {name: {'result': result, 'outputs': {} if lists is None else dict(zip(('red', 'flaky', 'unpicked'), map(json.dumps, lists)))}
                 for name, (result, lists) in jobs.items()}
        env = {'GITHUB_API_URL': 'https://api', 'GITHUB_REPOSITORY': 'me/shale', 'GITHUB_SHA': sha, 'GITHUB_REF_NAME': 'main',
                            'GITHUB_WORKFLOW_REF': 'me/shale/.github/workflows/ci.yml@refs/heads/main', 'GITHUB_SERVER_URL': 'https://github.com', 'GITHUB_RUN_ID': '9',
                            'NEEDS': json.dumps(needs), 'BEFORE': before if before is not None else self.git('rev-parse', f'{sha}^1'), 'GH_TOKEN': 's3cret', 'VERDICT_PAUSE': '0', 'GITHUB_STEP_SUMMARY': ''}
        self.hub.started.clear(), self.hub.comments.clear()
        self.git('checkout', '-q', '--detach', sha)
        text = io.StringIO()
        with mock.patch.dict(os.environ, env), mock.patch('urllib.request.urlopen', self.hub), contextlib.chdir(self.clone), contextlib.redirect_stdout(text):
            try:
                runpy.run_path(str(ROOT/'scripts/ci-verdict.py'), run_name='__main__')
            except SystemExit as end:
                status = end.code
        if isinstance(status, str):  # sys.exit() of a text
            status, text = 1, io.StringIO(status)
        text = text.getvalue()
        assert 's3cret' not in text, 'the token is in the log'
        self.git('fetch', '-q')
        assert not (self.bare/'refs/heads/ci-revert').exists(), 'the branch of the revert is still there'
        return int(status), text

    def head(self):
        return self.git('log', '-1', '--format=%s', 'origin/main')

    def text(self):
        return self.git('show', 'origin/main:a')


GREEN, FLAKY, FLAKY_CLI = ('success', ([], [], [])), ('success', ([], ['zoom_places'], [])), ('success', ([], ['cli'], []))
RED, BROKEN = ('failure', (['zoom_places'], [], ['zoom_places'])), ('failure', None)


def verdicts(main):
    def expect(sha, jobs, status, *words, before=None):
        got = main.verdict(sha, jobs, before)
        assert got[0] == status and all(word in got[1] for word in words), f'{jobs}: {got[0]}, {got[1]}, not {status} with {words}'

    good = main.merge('feat(core): good (#1)', 'two\n')
    expect(good, {'contract-1': GREEN, 'nix': GREEN}, 0, 'VERDICT: green')
    expect(good, {'contract-1': FLAKY}, 0, 'VERDICT: flaky', 'the first time, #100')
    expect(good, {'contract-1': FLAKY}, 0, 'VERDICT: flaky', 'zoom_places: 2 times now, #100')
    assert [issue['title'] for issue in main.hub.issues] == ['flaky: zoom_places'] and 'Count: 2' in main.hub.issues[0]['body'], main.hub.issues
    # Anybody can open an issue with that title, also without a body, and only the one of the bot counts.
    others = [{'number': number, 'title': 'flaky: cli', 'body': body, 'user': user}
              for number, body, user in ((7, None, {'login': 'stranger'}), (8, 'Count: 50', {'login': 'stranger'}), (9, 'Count: 60', None))]
    main.hub.issues += [other.copy() for other in others]
    expect(good, {'contract-1': FLAKY_CLI}, 0, 'VERDICT: flaky', 'cli: the first time, #104')
    main.hub.issues[-1]['body'] = None  # somebody made it empty
    expect(good, {'contract-1': FLAKY_CLI}, 0, 'VERDICT: flaky', 'cli: 1 times now, #104')
    expect(good, {'contract-1': FLAKY_CLI}, 0, 'VERDICT: flaky', 'cli: 2 times now, #104')
    assert main.hub.issues[1:-1] == others, main.hub.issues
    expect(good, {'contract-1': GREEN, 'nix': BROKEN, 'release': ('cancelled', None)}, 1, 'VERDICT: the runner broke', 'nix (failure), release (cancelled)')
    main.hub.away = True
    expect(good, {'contract-1': FLAKY}, 1, 'VERDICT: the runner broke', 'no network')
    main.hub.away = False
    assert main.head() == 'feat(core): good (#1)' and not main.hub.started and not main.hub.comments
    main.hub.runs[good] = 'success'

    for number, branch in (2, True), (3, False):  # a merge, and a commit of its own
        bad = main.merge(f'feat(core): bad (#{number})', 'three\n', branch)
        main.hub.no_checks = 1  # the second try gets it
        expect(bad, {'contract-1': RED, 'nix': BROKEN}, 1, 'VERDICT: a test broke', 'taken back by', 'a row of test/touches is too short', 'the runner broke in: nix')
        assert (main.head(), main.text()) == (f'revert(core): bad (#{number})', 'two'), main.head()
        assert 'zoom_places' in main.hub.comments[str(number)] and main.hub.started == ['main'], (main.hub.comments, main.hub.started)
        ours = main.git('rev-parse', 'origin/main')
        main.hub.runs[bad] = 'failure'
        expect(ours, {'contract-1': RED}, 1, 'NOT taken back: the red commit takes back another one')
        assert main.git('rev-parse', 'origin/main') == ours and not main.hub.started
        main.hub.runs[ours] = 'success'

    bad = main.merge('fix: bad and flaky (#8)', 'eight\n')  # the merge goes back also when the count of the flaky test fails
    main.hub.no_issues = True
    expect(bad, {'contract-1': RED, 'contract-2': FLAKY_CLI}, 1, 'no network')
    main.hub.no_issues = False
    assert (main.head(), main.text(), main.hub.started) == ('revert: bad and flaky (#8)', 'two', ['main']), (main.head(), main.hub.started)
    assert 'taken back by' in main.hub.comments['8'], main.hub.comments
    main.hub.runs[main.git('rev-parse', 'origin/main')] = 'success'

    bad = main.merge('fix: no check (#9)', 'nine\n')
    main.hub.no_checks = 9
    expect(bad, {'contract-1': RED}, 1, 'NOT taken back: the push of the revert was refused 3 times: ci-passed', 'no check now')
    assert '9' in main.hub.comments, main.hub.comments
    main.hub.no_checks, main.hub.runs[bad] = 0, 'success'

    bad = main.merge('fix: bad (#4)', 'four\n')
    later = main.merge('fix: later (#5)', 'five\n')
    expect(bad, {'contract-1': RED}, 1, 'NOT taken back: a later merge is on top and the revert has a conflict in a')
    main.hub.runs[bad] = 'failure'
    expect(later, {'contract-1': RED}, 1, 'NOT taken back: main was red before')
    last = main.merge('fix: last (#6)', 'six\n')
    expect(last, {'contract-1': RED}, 1, 'NOT taken back: main was without a verdict before')
    main.hub.runs[later] = main.hub.runs[bad] = 'success'
    expect(last, {'contract-1': RED}, 1, 'NOT taken back: the push had more than one commit', before=bad)
    assert main.head() == 'fix: last (#6)' and not main.hub.started
    main.hub.runs[later] = 'success'
    (main.clone/'b').write_text('b\n')
    main.git('checkout', '-q', 'main'), main.git('reset', '-q', '--hard', 'origin/main'), main.git('add', 'b')
    main.git('commit', '-q', '-m', 'docs: beside it (#7)'), main.git('push', '-q', 'origin', 'main')
    expect(last, {'contract-1': RED}, 1, 'taken back by')  # below another one that has no part in it
    assert (main.head(), main.text(), main.git('show', 'origin/main:b')) == ('revert: last (#6)', 'five', 'b')


# The Nix build sandbox has no /usr/bin/env.
FAKE_MAKE = f'#!{shutil.which("bash")}\n' + '''
echo "$*" >>calls
n=$(wc -l <calls)
mkdir -p build-nix/meson-logs
log() { printf '{"name": "shale:%s", "result": "%s"}\\n' "$@" >build-nix/meson-logs/testlog.json; }
case $CASE in
	flaky) [ "$n" = 1 ] && { log a FAIL b OK c TIMEOUT; exit 1; }; log a OK c OK ;;
	red) [ "$n" = 1 ] && { log a FAIL b OK c FAIL; exit 1; }; log a OK c FAIL; exit 1 ;;
	target) echo 'error: no'; exit 2 ;;
	network) echo 'curl: Could not resolve host: x'; exit 2 ;;
esac'''
TWICE = {  # what the make does: the status, the output, and the calls
    'green': (0, 'red=[] flaky=[] unpicked=[]', ['test-contract']),
    'flaky': (0, 'red=[] flaky=["a", "c"] unpicked=[]', ['test-contract', 'test-contract TESTS=--num-processes 1 a c']),
    'red': (1, 'red=["c"] flaky=["a"] unpicked=[]', ['test-contract', 'test-contract TESTS=--num-processes 1 a c']),
    'target': (1, 'red=["test-contract"] flaky=[] unpicked=[]', ['test-contract'] * 2),
    'network': (1, '', ['test-contract'] * 2),
}


def twice(folder):
    for case, (status, output, calls) in TWICE.items():
        place = folder/case
        place.mkdir()
        (place/'make').write_text(FAKE_MAKE)
        (place/'make').chmod(0o755)
        env = os.environ | {'CASE': case, 'PATH': f'{place}:{os.environ["PATH"]}', 'GITHUB_OUTPUT': str(place/'output')}
        done = subprocess.run([sys.executable, ROOT/'scripts/ci-twice.py', 'HEAD^1', 'test-contract'], cwd=place, env=env, capture_output=True, text=True)
        got = done.returncode, ' '.join((place/'output').read_text().splitlines()) if (place/'output').exists() else '', (place/'calls').read_text().splitlines()
        assert got == (status, output, calls), f'{case}: {got}, not {(status, output, calls)}\n{done.stdout}{done.stderr}'


def targets(text):
    """The targets of each call of make in it: {name: its slices}. A call without a slice runs all of it."""
    found = {}
    for call in re.findall(r'(?:\$\(MAKE\)|\bmake)((?: +[-\w=/]+)+)', text):
        words = call.split()
        part = next((word[6:] for word in words if word.startswith('SLICE=')), '1/1')
        for word in words:
            if word[0] != '-' and '=' not in word:
                found.setdefault(word, set()).add(part)
    return found


def nightly_is_whole():
    makefile = (ROOT/'Makefile').read_text()
    whole = targets(re.search(r'^check-full:.*\n((?:\t.*\n)+)', makefile, re.M)[1])
    assert len(whole) > 9, whole
    flow = re.sub(r'^ *#.*', '', (ROOT/'.github/workflows/nightly.yml').read_text(), flags=re.M)
    # A job with `part: [1, 2]` is two jobs.
    flow = ''.join(job.replace('${{ matrix.part }}', part) for job in re.split(r'^(?=  [-\w]+:$)', flow, flags=re.M)
                   for part in (re.findall(r'^ +part: \[(.*)\]', job, re.M) or [''])[0].split(', '))
    jobs = targets(flow)
    if 'check-full' in jobs:
        return
    for name in whole:
        parts = jobs.get(name, set())
        count = max((int(part.split('/')[1]) for part in parts), default=0)
        assert count and parts == {f'{i}/{count}' for i in range(1, count + 1)}, f'make check-full has {name}, and the nightly runs {sorted(parts) or "no part"} of it'


nightly_is_whole()
with tempfile.TemporaryDirectory() as folder:
    for key in [key for key in os.environ if key.startswith('GIT_')]:
        del os.environ[key]
    twice(Path(folder))
    verdicts(Main(Path(folder)))
if subprocess.run(['git', 'rev-parse'], cwd=ROOT, capture_output=True).returncode == 0:
    sys.exit(subprocess.run([sys.executable, ROOT/'scripts/pick-tests.py', sys.argv[1], '--check']).returncode)
