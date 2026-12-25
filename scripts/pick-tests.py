#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Names the contracts that a change touches, by test/touches. The names go to stdout, and why to stderr.

pick-tests.py BUILD_DIR BASE              for the files that differ from BASE, also those that are not committed
pick-tests.py BUILD_DIR BASE --not TEST…  which of these tests BASE to HEAD does not pick
pick-tests.py BUILD_DIR --check           test/touches is whole: each file has a row, each pattern a test, each test a row"""
import json
import re
import subprocess
import sys
from fnmatch import fnmatchcase
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TABLE = ROOT/'test/touches'
CONTRACTS = 'test/contract/'


def git(*args):
    return subprocess.run(['git', *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout.splitlines()


def read_table():
    """({set: patterns}, [(path, patterns)])"""
    sets, rows = {}, []
    for line in TABLE.read_text().splitlines():
        left, *names = line.split() or ['#']
        if left.startswith('@'):
            sets[left] = names
        elif not left.startswith('#'):
            assert names, f'{TABLE.name}: {left} names no test; - is for none'
            rows.append((left, names))
    return sets, rows


def contracts(build):
    """{test: its command} of the contract suite."""
    found = json.loads((Path(build)/'meson-info/intro-tests.json').read_text())
    return {test['name']: test['cmd'] for test in found if 'shale:contract' in test['suite']}


def fits(path, left):
    return fnmatchcase(path, left) if '*' in left else path.startswith(left)


def named(names, sets, tests):
    """The tests of a row. The name of a long table stands for each of its parts."""
    found = set()
    for name in names:
        if name == '@all':
            return set(tests)
        if name.startswith('@'):
            found |= named(sets[name], sets, tests)
        elif name != '-':
            found |= {test for test in tests if fnmatchcase(test, name) or fnmatchcase(re.sub(r'_part_\d+$', '', test), name)}
    return found


def users_of(path):
    """A contract and those that import it, by their names without .py."""
    files = {file.stem: file.read_text() for file in (ROOT/CONTRACTS).glob('*.py')}
    found, new = set(), {Path(path).stem}
    while new:
        found |= new
        new = {stem for stem, text in files.items() if re.search(rf'^from ({"|".join(found)}) import', text, re.M)} - found
    return found


def touched(path, sets, rows, tests):
    """(why, the tests) for one changed file."""
    if path.startswith(CONTRACTS):
        stems = users_of(path)
        return 'its own', {test for test, command in tests.items() if any(Path(word).stem in stems and word.endswith('.py') for word in command)}
    for left, names in rows:
        if fits(path, left):
            return f'{left}: {" ".join(names)}', named(names, sets, tests)
    return 'no row, so all', set(tests)


def pick(tests, files):
    sets, rows = read_table()
    picked, why = set(), []
    for path in files:
        reason, found = touched(path, sets, rows, tests)
        picked |= found
        why.append(f'  {path} ({len(found)}): {reason}')
    return picked, why


def check(tests):
    sets, rows = read_table()
    wrong, used = [], set()
    for left, names in [*sets.items(), *rows]:
        for name in names:
            if name.startswith('@') and name not in {*sets, '@all'}:
                wrong.append(f'{left}: there is no set {name}')
            elif name != '-' and name != '@all' and not named([name], sets, tests):
                wrong.append(f'{left}: no contract has the name {name}')
        if (left == '@main' or left not in sets) and '@all' not in names:
            used |= named(names, sets, tests)
    files = git('ls-files')
    first = {next((left for left, _ in rows if fits(path, left)), None): path for path in reversed(files) if not path.startswith(CONTRACTS)}
    if None in first:
        wrong.append(f'{first[None]} has no row')
    wrong += [f'{left}: no file is there that an earlier row does not have' for left, _ in rows if left not in first]
    lonely = {re.sub(r'_part_\d+$', '', test) for test in tests} - {re.sub(r'_part_\d+$', '', test) for test in used}
    wrong += [f'no row has the contract {test}' for test in sorted(lonely)]
    return wrong


def main(build, *args):
    tests = contracts(build)
    if args == ('--check',):
        wrong = check(tests)
        print('\n'.join(wrong) or f'touches ok: {len(tests)} contracts')
        return bool(wrong)
    base, *rest = args
    start = git('merge-base', base, 'HEAD')[0]
    if rest:
        picked, _ = pick(tests, git('diff', '--name-only', '--no-renames', start, 'HEAD'))
        print(' '.join(test for test in rest[1:] if test not in picked))
        return 0
    files = sorted({*git('diff', '--name-only', '--no-renames', start), *git('ls-files', '--others', '--exclude-standard')})
    picked, why = pick(tests, files)
    print(f'{len(files)} files differ from {base}. They touch {len(picked)} of {len(tests)} contracts; all of them run on main.', *why, sep='\n', file=sys.stderr)
    print(' '.join(sorted(picked)))
    return 0


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
