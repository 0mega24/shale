#!/usr/bin/env python3
"""Check current wiki links and preservation of superseded project records."""
import hashlib
import json
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
WIKI = ROOT / '.wiki'
errors = []
checked = 0
optional = 0


def check_links(path, text):
    global checked, optional
    # Code examples are not document links. Archived prose deliberately retains
    # historical references; only its supersession notice is passed here.
    text = re.sub(r'^```.*?^```[^\n]*', '', text, flags=re.M | re.S)
    text = re.sub(r'`[^`\n]*`', '', text)
    for raw in re.findall(r'!?\[[^\]]*\]\(([^\n]*?)\)', text):
        target = raw.strip().split(' "', 1)[0].strip('<>')
        parts = urlsplit(target)
        if parts.scheme or parts.netloc or not parts.path:
            continue
        dest = (path.parent / unquote(parts.path)).resolve()
        research_root = ROOT.parent / 'sources'
        if dest.is_relative_to(research_root) and not research_root.exists():
            optional += 1
            continue
        checked += 1
        if not dest.exists():
            errors.append(f'{path.relative_to(ROOT)}: missing link {target}')


pages = sorted(WIKI.rglob('*.md')) + [ROOT / 'README.md', ROOT / 'CONTRIBUTING.md']
for page in pages:
    if not page.exists():
        errors.append(f'Missing document: {page.relative_to(ROOT)}')
        continue
    text = page.read_text()
    if page.is_relative_to(WIKI / 'archive') and page.name != 'README.md':
        if not text.startswith('> Historical record, archived '):
            errors.append(f'{page.relative_to(ROOT)}: missing supersession notice')
        check_links(page, text.split('\n\n', 1)[0])
    else:
        check_links(page, text)

manifest = json.loads((WIKI / 'migration-manifest.json').read_text())
for entry in manifest:
    dest = ROOT / entry['destination']
    if entry.get('workspace_only') and not dest.exists():
        optional += 1
        continue
    if not dest.exists():
        errors.append(f'Migration destination missing: {entry["destination"]}')
        continue
    original = ROOT / entry['original']
    if original.exists():
        errors.append(f'Superseded duplicate still present: {entry["original"]}')
    content = dest.read_bytes()
    # References/research were edited to repair links and remove competing
    # status. Their manifest hashes describe originals, not revised content.
    if entry.get('historical'):
        content = content.split(b'\n\n', 1)[1]
    if entry.get('historical') or dest.suffix not in {'.md', '.markdown'}:
        if hashlib.sha256(content).hexdigest() != entry['original_sha256']:
            errors.append(f'Preserved content changed: {entry["destination"]}')

if errors:
    print('\n'.join(errors))
    raise SystemExit(1)
print(f'Wiki integrity passed: {len(pages)} documents, {checked} local links, '
      f'{len(manifest)} migration entries; {optional} optional workspace references skipped.')
