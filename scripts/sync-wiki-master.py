#!/usr/bin/env python3
"""Refresh the repository snapshot from the authoritative Obsidian note."""
import argparse
import hashlib
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--vault-note', type=Path,
                    default=Path.home() / 'Vault/Projects/Shale research/Master record.md')
parser.add_argument('--check', action='store_true', help='Check without writing')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
if not args.vault_note.exists():
    if args.check:
        print('Vault unavailable; repository snapshot remains usable.')
        raise SystemExit(0)
    parser.error(f'Vault note not found: {args.vault_note}')
source = args.vault_note.read_text()
body = source[source.index('# Shale master record\n'):]


def repository_link(match):
    label, target = match.groups()
    parsed = urlsplit(target)
    if parsed.scheme != 'file':
        return match.group(0)
    path = Path(unquote(parsed.path))
    try:
        relative = path.relative_to(root / '.wiki')
    except ValueError:
        try:
            relative = Path('..') / path.relative_to(root)
        except ValueError:
            return match.group(0)
    return f'[{label}]({relative.as_posix()}' + (f'#{parsed.fragment}' if parsed.fragment else '') + ')'

body = re.sub(r'\[([^\]]+)\]\(([^\n]*?)\)', repository_link, body)
sha = hashlib.sha256(source.encode()).hexdigest()
header = ('> Repository snapshot of the authoritative Obsidian note '
          '`~/Vault/Projects/Shale research/Master record.md`. Edit the vault note, '
          'then run `python3 scripts/sync-wiki-master.py`; do not maintain a second plan here.\n\n'
          f'<!-- vault-source-sha256: {sha} -->\n\n')
expected = header + body
output = root / '.wiki/MASTER.md'
if args.check:
    if output.read_text() != expected:
        raise SystemExit('Repository master snapshot differs from the vault; sync it.')
    print('Repository master snapshot matches the vault.')
else:
    output.write_text(expected)
    print(f'Refreshed {output}')
