#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Check the names that the files in the folders of src/ define (docs/STYLE_GUIDE.md, Words and Names).

The words that a name may not have are the "Not" columns of the style guide. They hold in all of src/, the shape of a
name only outside of OLD.
"""
import re
import subprocess
import sys
from pathlib import Path

GUIDE = Path('docs/STYLE_GUIDE.md')
OLD = tuple(f'src/{name}/' for name in 'base config input ipc output render shell window'.split())
COMMENT_OR_TEXT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:[^"\\\n]|\\.)*"', re.S)
FUNCTION = re.compile(r'^(static )?(?:inline )?(?:\w+[ *]+)+(\w+)\([^;{}]*\)[^;{}()]*[{;]', re.M)
RECORD = re.compile(r'\b(struct|union|enum)(?: (\w+))? \{')
# The log and the allocation have no object.
SHORT = re.compile(r'shale_(v?log|x[a-z]+)')


def banned():
    rows = re.findall(r'^\|[^|]+\|[^|]+\|([^|]+)\|$', GUIDE.read_text(), re.M)
    return {word for cell in rows for word in re.findall(r'`(\w+)`', cell)}


def problems(path, text, banned_words):
    names = []
    for static, name in FUNCTION.findall(text):
        names.append(name)
        parts = name.split('_')
        # A static function in a header is for all who include it.
        if static and path.endswith('.c'):
            if name.startswith('shale_') or len(parts) < 2:
                yield f'{name}: a static function has two words or more, and no shale_'
        elif not static and not SHORT.fullmatch(name) and not (parts[0] == 'shale' and len(parts) > 2):
            yield f'{name}: a public function is shale_<object>_<verb>'
    for record in RECORD.finditer(text):
        names += filter(None, [record[2]])
        if record[1] == 'enum':
            values = re.findall(r'(?:^|,)\s*(\w+)', text[record.end():text.index('}', record.end())])
            names += values
            yield from (f'{value}: a value of an enum starts with SHALE_' for value in values
                        if not value.startswith('SHALE_'))
    stem = Path(path).stem.split('_')
    for name in dict.fromkeys(names):
        for part in name.lower().split('_'):
            word = part if part in banned_words else part.removesuffix('s')
            if word in banned_words and word not in stem and stem[-1] != 'protocol':
                yield f'{name}: not "{word}"'


def main():
    words = banned()
    paths = subprocess.run(['git', 'ls-files', 'src/*/*.[ch]'], check=True, text=True,
                           capture_output=True).stdout.splitlines()
    if not words or not paths:
        sys.exit('check-names: no words or no files, the check is broken')
    bad = [f'{path}: {problem}' for path in paths
           for problem in problems(path, COMMENT_OR_TEXT.sub('', Path(path).read_text()), words)
           if ': not "' in problem or not path.startswith(OLD)]
    print('\n'.join(bad) or f'names ok: {len(paths)} files')
    if bad:
        print(f'The words and verbs are in {GUIDE}.')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
