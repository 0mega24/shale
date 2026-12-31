#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Check that a demo page shows everything a user can use: each setting, rule option, command, key and so on of the sources.

A page names what a clip or an example shows in a line of links to the reference:
  Shows: [`blur.enabled`](../settings.md#effects-and-animations), [`node --swap`](../ipc.md#node-...)
An item has its full name, no patterns, so a new setting is shown nowhere until a page names it. With --list: the items and where
the reference has them. A clip that a page links to must be on the branch media, with its still picture and its AV1 copy.
"""
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FENCE = re.compile(r'^(```|~~~).*?^\1', re.M | re.S)
SHOWS = re.compile(r'^Shows: (.*?)(?=\n\n|\Z)', re.M | re.S)
ITEM = re.compile(r'\[`([^`\n]+)`\]\(([^)\s]+)\)')
CLIP = re.compile(r'https://github\.com/0mega24/shale/(?:blob|raw)/media/([\w.-]+)')
PROGRAMS = ('shale', 'shalec', 'shale-session', 'shale-doctor', 'shale-keys')


def read(path):
    return (ROOT / path).read_text()


def slug(heading):
    """The heading id as GitHub makes it, as in check-docs.py."""
    return re.sub(r'[^\w\- ]', '', re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', heading).lower()).replace(' ', '-')


def codes(cell):
    return re.findall(r'`([^`]+)`', cell)


def tables(text, skip=2):
    """Each table as (heading id, rows), a row as its cells."""
    heading, table = '', []
    for line in FENCE.sub('', text).split('\n') + ['']:
        if line.startswith('|'):
            table.append([c.strip() for c in re.split(r'(?<!\\)\|', line)[1:-1]])
            continue
        if table:
            yield heading, table[skip:]
            table = []
        if m := re.match(r'#{2,6} +(.+?)[ #]*$', line):
            heading = slug(m[1])


def table(path, heading):
    """The rows of the first table below this heading."""
    return next(rows for at, rows in tables(read(path)) if at == heading)


def settings(config):
    where = {codes(row[0])[0]: at for at, rows in tables(read('docs/settings.md')) for row in rows if codes(row[0])}
    for s in config['settings']:
        yield s['key'], 'settings.md', where[s['key']]
    # The settings with a name of the user in them, in the section whose text explains them.
    for prefix in config['dynamic']:
        for page in 'monitors.md', 'settings.md':
            sections = re.split(r'^#{2,6} +(.+)$', FENCE.sub('', read(f'docs/{page}')), flags=re.M)
            found = [(m[1], slug(title)) for title, text in zip(sections[1::2], sections[2::2]) if title != 'Types'
                     for m in [re.search(rf'`({re.escape(prefix)}<\w+>)`', text)] if m]
            if found:
                yield found[0][0], page, found[0][1]
                break
        else:
            raise SystemExit(f'check-demos: no page explains {prefix}<name>')


def commands():
    """shalec: each flag in the tables of a command, each usage line, and the styles of the Overview."""
    ipc = read('docs/ipc.md')
    parts = re.split(r'^### (`\w+` for .*)$', ipc, flags=re.M)
    for title, section in zip(parts[1::2], parts[2::2]):
        section = section.split('\n## ')[0]
        name, at = codes(title)[0], slug(title)
        for _, rows in tables(section):
            for row in rows:
                names = codes(row[0])
                if not names or not names[0].startswith('-'):
                    continue
                # `-f`, `--focus` name one flag twice; `-m`, `-w`, `-n` are three flags.
                for flag in names if all(re.fullmatch(r'-\w', n) for n in names) else names[-1:]:
                    yield f'{name} {flag}', 'ipc.md', at
        for rest in re.findall(r'^shalec \w+ ([^#\n]*?)\s*(?:#.*)?$', section, re.M):
            yield f'{name} {rest}', 'ipc.md', at
        # Flags on the lines below a usage line: `    [--reverse]`.
        for flag in re.findall(r'^ +\[(--[\w-]+)', section, re.M):
            yield f'{name} {flag}', 'ipc.md', at
        if name == 'overview':
            styles = section[section.index('| Style'):]
            for row in next(tables(styles))[1]:
                yield f'overview --style {codes(row[0])[0]}', 'ipc.md', at
    yield 'watch', 'stream.md', 'messages'
    yield 'watch --once', 'stream.md', 'messages'


def lua():
    calls = table('docs/configuration.md', 'the-calls')
    for call, form, what in calls:
        name = codes(call)[0]
        yield name, 'configuration.md', 'the-calls'
        # The options in the tables of a call, as its row writes them: bind(..., {label="...", repeats=false}).
        for key in re.findall(r'[{,]\s*(\w+)=', form):
            if key not in ('key', 'option'):
                yield f'{name} {key}', 'configuration.md', 'the-calls'
        if name == 'on':
            for kind in [k for k in codes(what) if re.fullmatch('[a-z_]+', k)] + re.findall(r'on\("(\w+)"', what):
                yield kind, 'lua.md', 'hooks'
    # What an animation() definition has: a table for each kind of change, and the fields of each table.
    api = next((ROOT / 'src').rglob('lua_api.c')).read_text()
    for name in re.findall(r'"(\w+)"', re.search(r'names\[\] = \{("open"[^}]*)\}', api)[1]) + \
            re.findall(r'KIND_FIELD\((\w+), KIND_', api):
        yield f'animation {name}', 'lua.md', 'animations'


def files():
    headings = {slug(h) for h in re.findall(r'^### (.+)$', read('docs/lua.md'), re.M)}
    for folder in sorted((ROOT / 'contrib/plugins').iterdir()):
        yield folder.name, 'lua.md', 'included-plugins'
        for option in re.findall(r'\boptions\.(\w+)', (folder / 'init.lua').read_text()):
            yield f'{folder.name} {option}', 'lua.md', folder.name if folder.name in headings else 'included-plugins'
    for file in sorted((ROOT / 'contrib/examples').iterdir()):
        yield file.name, 'demos/examples.md', slug(file.name)


def programs():
    """The programs, and the flags of shale from its help text. No fixed section: the page has one for each topic."""
    for name in PROGRAMS:
        yield name, 'demos/utilities.md', None
    for short, long in re.findall(r'^\s+"\s+(-\w)?,?\s*(--[\w-]+)?(?: <[^>]+>)?\s+.+?\\n"', read('src/main.c'), re.M):
        if short or long:
            yield f'shale {long or short}', 'demos/utilities.md', None


def nix():
    """The options of the Nix modules: the names one level below programs.shale."""
    for file in 'nix/options.nix', 'nix/module.nix', 'nix/home-module.nix', 'nix/package-option.nix':
        text = read(file)
        _, _, block = text.partition('options.programs.shale = {')
        names = re.findall(r'^ {4}(\w+) =', block.split('\n  };')[0], re.M)
        for name in names + re.findall(r'^\s*options\.programs\.shale\.(\w+) =', text, re.M):
            yield f'programs.shale.{name}', 'install.md', 'the-configuration-in-nix'


def inventory():
    config = json.loads(read('nix/config.json'))
    yield from settings(config)
    for rule in config['rules']:
        yield rule['key'], 'windows.md', 'rules'
    for row in table('docs/windows.md', 'window-states'):
        yield row[0].lower(), 'windows.md', 'window-states'
    for row in table('docs/monitors.md', 'monitor-settings'):
        yield codes(row[0])[0], 'monitors.md', 'monitor-settings'
    yield from commands()
    yield from lua()
    for kind in re.findall(r'"type":"(\w+)"', read('docs/stream.md')):
        yield kind, 'stream.md', 'messages'
    yield from files()
    yield from programs()
    yield from nix()
    for row in table('docs/keys.md', 'default-keys-initlua'):
        yield row[0], 'keys.md', 'default-keys-initlua'


def main():
    items = set(inventory())
    if '--list' in sys.argv:
        print('\n'.join(sorted(f'{name}  docs/{page}#{at or ""}' for name, page, at in items)))
        return 0
    bad, shown, clips = [], set(), set()
    for file in sorted((ROOT / 'docs').rglob('*.md')):
        page = file.relative_to(ROOT / 'docs')
        text = FENCE.sub('', file.read_text())
        clips |= {(name, page) for name in CLIP.findall(re.sub('`[^`\n]*`', '', text))}
        for line in SHOWS.findall(text):
            for name, link in ITEM.findall(line):
                path, _, at = link.partition('#')
                target = str((file.parent / path).resolve().relative_to(ROOT / 'docs')) if path else str(page)
                item = (name, target, None if target == 'demos/utilities.md' else at)
                if item not in items:
                    bad.append(f'docs/{page}: shows {name} of {link}, which is no item (check-demos.py --list)')
                shown.add(item)
    bad += sorted(f'{name} (docs/{page}): no demo page shows it' for name, page, _ in items - shown)

    # Without the branch, as in a shallow clone of CI, its files are not known.
    branch = subprocess.run(['git', 'ls-tree', '--name-only', 'origin/media'], cwd=ROOT, capture_output=True, text=True)
    if branch.returncode:
        print('check-demos: no branch origin/media here, so the clips are not checked')
    else:
        there = set(branch.stdout.split('\n'))
        for name, page in sorted(clips):
            stem = name.removesuffix('-web.mp4')
            wanted = [name] if stem == name else [name, f'{stem}-web.av1.mp4', f'{stem}-still.jpg']
            bad += [f'docs/{page}: {file} is not on the branch media' for file in wanted if file not in there]
    print('\n'.join(bad) or f'demos ok: {len(items)} items shown, {len(clips)} links to clips')
    return bool(bad)


sys.exit(main())
