#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Check the docs: each link and heading in it exists, docs/README.md lists each page, each script has a caller."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINK = re.compile(r'\[[^\]]*\]\(([^)\s]+)(?:\s+"[^"]*")?\)')
FENCE = re.compile(r'^(```|~~~).*?^\1', re.M | re.S)


def tracked(*paths):
    out = subprocess.run(['git', 'ls-files', '-z', '--', *paths], cwd=ROOT, check=True, capture_output=True, text=True)
    return [Path(name) for name in out.stdout.split('\0') if name and (ROOT / name).is_file()]


def prose(path):
    return FENCE.sub('', (ROOT / path).read_text())


def anchors(path):
    """The heading ids as GitHub makes them."""
    return {re.sub(r'[^\w\- ]', '', re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', h).lower()).replace(' ', '-')
            for h in re.findall(r'^#+ +(.+?) *$', prose(path), re.M)}


def main():
    bad = []
    pages = tracked('*.md')
    links = {page: LINK.findall(prose(page)) for page in pages}
    for page, targets in links.items():
        for target in targets:
            # A page of the docs site is the file of that name here.
            if m := re.fullmatch(r'https://docs\.omega24\.dev/shale/([\w/-]+)/(#[\w-]+)?', target):
                file = next((f for f in (f'docs/{m[1]}.md', f'docs/{m[1]}/index.md') if (ROOT / f).exists()), f'docs/{m[1]}.md')
                target = f'{"../" * (len(page.parts) - 1)}{file}{m[2] or ""}'
            if re.match(r'[a-zA-Z][\w+.-]*:', target):
                continue
            name, _, anchor = target.partition('#')
            file = (ROOT / page.parent / name).resolve() if name else ROOT / page
            if not file.exists():
                bad.append(f'{page}: broken link {target}')
            elif anchor and anchor not in anchors(file):
                bad.append(f'{page}: no heading for {target}')
    index = {(ROOT / 'docs' / target).resolve() for target in links[Path('docs/README.md')]}
    bad += [f'{page}: not in docs/README.md' for page in pages
            if page.parts[0] == 'docs' and page.name != 'README.md' and ROOT / page not in index]

    # README.md names what a user runs by hand.
    callers = {path: (ROOT / path).read_text(errors='ignore') for path in tracked()
               if path.suffix != '.md' or path == Path('README.md')}
    bad += [f'{script}: nothing calls it' for script in tracked('scripts')
            if not any(script.name in text for path, text in callers.items() if path != script)]
    for path, text in callers.items():
        bad += [f'{path}: names {doc}, which does not exist' for doc in re.findall(r'\bdocs/[\w/-]+\.md', text)
                if not (ROOT / doc).exists()]
    print('\n'.join(bad) or f'docs ok: {sum(map(len, links.values()))} links in {len(pages)} pages')
    return bool(bad)


sys.exit(main())
