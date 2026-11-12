#!/usr/bin/env python3
"""Check that every relative link in the project docs resolves to a file."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINK = re.compile(r'(?<!!)\[[^\]]*\]\(([^)\s]+)(?:\s+"[^"]*")?\)|!\[[^\]]*\]\(([^)\s]+)\)')
FENCE = re.compile(r'^\s*(```|~~~)')


def documents():
    for name in ('README.md', 'CONTRIBUTING.md', 'AGENTS.md'):
        path = ROOT / name
        if path.is_file():
            yield path
    yield from sorted((ROOT / 'docs').rglob('*.md'))


def links(path):
    fenced = False
    for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        if FENCE.match(line):
            fenced = not fenced
            continue
        if fenced:
            continue
        for match in LINK.finditer(line):
            yield number, match.group(1) or match.group(2)


def main():
    bad = 0
    count = 0
    for path in documents():
        for number, target in links(path):
            if re.match(r'^[a-zA-Z][a-zA-Z0-9+.-]*:', target) or target.startswith('#'):
                continue
            count += 1
            file_part = target.split('#', 1)[0]
            if not file_part:
                continue
            resolved = (path.parent / file_part).resolve()
            if resolved.is_relative_to(ROOT / 'subprojects'):
                continue  # fetched dependency sources are git-ignored
            if not resolved.exists():
                bad += 1
                print(f'{path.relative_to(ROOT)}:{number}: broken link {target}')
    print(f'check-docs: {count} relative links checked, {bad} broken')
    return 1 if bad else 0


sys.exit(main())
