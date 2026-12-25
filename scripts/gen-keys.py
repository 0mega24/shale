#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Write the tables of docs/keys.md from the binds of contrib/init.lua and contrib/examples/, as shale itself loads them.

  gen-keys.py SHALE            write the page (ninja -C build keys)
  gen-keys.py SHALE --check    fail when the page is old (the test keys_page)

Both fail when an example has an error, alone or with all others over init.lua, when a key is bound twice or starts the chain
of another bind, and when a bind has no label.
"""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONTRIB = ROOT/'contrib'
PAGE = ROOT/'docs/keys.md'
FIRST = CONTRIB/'init.lua'
EXAMPLES = sorted((CONTRIB/'examples').glob('*.lua'))
# Stands before the config: writes the file, the line, the keys and the label of each bind.
SPY = '''
local seen = io.open("seen", "w")
for _, call in ipairs({"bind", "gesture"}) do
    local real = _G[call]
    _G[call] = function(keys, action, options)
        local at = debug.getinfo(2, "Sl")
        seen:write(at.source, "\\t", at.currentline, "\\t", keys, "\\t", options and options.label or "", "\\n")
        return real(keys, action, options)
    end
end
'''


def load(shale, folder, files):
    """The binds of these files as (file, line, keys, label), and what shale says against the files."""
    lines = [f'dofile("{file.name}")' if file == FIRST else f'require("{file.stem}")' for file in files]
    (folder/'config.lua').write_text(SPY + '\n'.join(lines) + '\nseen:close()\n')
    run = subprocess.run([shale, '--check-config', 'config.lua'], cwd=folder, capture_output=True, text=True, timeout=60)
    seen = [line.split('\t') for line in (folder/'seen').read_text().splitlines()]
    binds = [(Path(source.lstrip('@')).name, int(line), keys, label) for source, line, keys, label in seen]
    # require() of a module goes on after an error in it, so the status counts too.
    name = files[0].name if len(files) == 1 else 'all together'
    return binds, [f'{name}: {text}' for text in (run.stdout + run.stderr).splitlines()
                   or ['it fails and says nothing'] * run.returncode]


def chords(keys):
    """The keys as shale compares them: no order of the modifiers, no large letters."""
    return tuple(frozenset(chord.lower().split('+')) for chord in re.split('[;:]', keys))


def clashes(binds):
    """Two binds for the same keys, or one whose keys start the chain of the other."""
    for i, (file, line, keys, label) in enumerate(binds):
        if not label:
            yield f'{file}:{line}: {keys} has no label'
        for other_file, other_line, other_keys, _ in binds[:i]:
            if all(a == b for a, b in zip(chords(keys), chords(other_keys))):
                yield f'{file}:{line}: {keys} is bound in {other_file}:{other_line} too, as {other_keys}'


NAMES = {'lid_close': 'The lid closes', 'lid_open': 'The lid opens', 'scroll_up': 'wheel up', 'scroll_down': 'wheel down',
         'Return': 'Enter', 'equal': '=', 'minus': '-', 'comma': 'comma', 'period': 'period'}


def pretty(keys):
    if keys.startswith(('swipe:', 'pinch:')):
        kind, fingers, way = keys.split(':')
        return f'{kind.capitalize()} {way} with {fingers} fingers'
    names = ['+'.join(NAMES.get(part, part[0].upper() + part[1:]) for part in chord.split('+')) for chord in re.split('[;:]', keys)]
    return names[0] + ', twice' if names == names[:1] * 2 else ', then '.join(names)


def table(binds):
    """One row for each label. Binds that differ only in the number at the end are one row."""
    rows = {}
    for *_, keys, label in sorted(binds, key=lambda bind: (bind[1], len(bind[2]), bind[2])):
        numbered = re.fullmatch(r'(.*\D)(\d)', keys), re.fullmatch(r'(.*\D)(\d)', label)
        if all(numbered) and numbered[0][2] == numbered[1][2]:
            rows.setdefault((numbered[1][1], numbered[0][1]), []).append(keys)
        else:
            rows.setdefault((label, ''), []).append(keys)
    lines = ['| Key | What it does |', '|---|---|']
    for (label, number), keys in rows.items():
        if number:
            first, last = keys[0][-1], keys[-1][-1]
            lines.append(f'| {pretty(keys[0])} to {last} | {label}{first} to {last} |')
        else:
            lines.append(f'| {" or ".join(map(pretty, keys))} | {label} |')
    return '\n'.join(lines)


def main():
    shale, check = Path(sys.argv[1]).resolve(), sys.argv[2:] == ['--check']
    with tempfile.TemporaryDirectory() as path:
        folder = Path(path)
        for file in [FIRST, *EXAMPLES]:
            shutil.copy(file, folder)
        shutil.copytree(CONTRIB/'plugins', folder/'plugins')
        own = {}
        bad = []
        for file in [FIRST, *EXAMPLES]:
            own[file], errors = load(shale, folder, [file])
            bad += errors
        everything, errors = load(shale, folder, [FIRST, *EXAMPLES])
        bad += errors + list(clashes(everything))
    head = '## The first config: init.lua'  # what stands above it is written by hand
    parts = [PAGE.read_text().split(head)[0].rstrip(), head, table(own[FIRST])]
    for file in EXAMPLES:
        parts += [f'## [{file.name}](../contrib/examples/{file.name})', file.read_text().splitlines()[1].removeprefix('-- ')] + ([table(own[file])] if own[file] else [])
    text = '\n\n'.join(parts) + '\n'
    if not check and not bad:
        PAGE.write_text(text)
    elif PAGE.read_text() != text:
        bad.append(f'stale: {PAGE.relative_to(ROOT)} - run ninja -C build keys')
    print('\n'.join(bad) or f'keys ok: {len(everything)} binds in {len(own)} files')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
