#!/usr/bin/env python3
"""Render the 58-entry protocol catalogue from the structured records in docs/wayland-protocols.json."""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true')
parser.add_argument('--features', action='store_true',
                    help='only rewrite the protocol table in docs/features.md '
                         '(with --check: only verify it)')
parser.add_argument('--vault', type=Path,
                    help='optional folder with a newer wayland-protocols.json and a copy of the '
                         'rendered catalogue; without it only the repository snapshot is used')
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
snapshot = repo / 'docs/wayland-protocols.json'
canonical = args.vault / 'wayland-protocols.json' if args.vault else snapshot
source = canonical if canonical.exists() else snapshot
data = json.loads(source.read_text())
entries = data['entries']

# Entries that work only with a build option, a backend or a hardware feature.
OPTIONAL = {
    'WL-04': 'Needs DRM timeline support in the driver.',
    'WL-05': 'Legacy; only when the renderer has a DRM device.',
    'WL-20': 'Needs XCB at build time and Xwayland at run time.',
    'WL-49': 'Needs a gamma LUT on the output.',
    'WL-53': 'DRM backend only.',
}
# Entries that Shale will not implement (scope rule). Give the reason.
NOT_PLANNED = {}
OPEN = re.compile(r'\b(open|pending|tracked separately|not advertised)\b')


def protocol_status(row):
    if row['id'] in NOT_PLANNED:
        return 'not planned'
    if row['id'] in OPTIONAL:
        return 'optional'
    assert row['implementation_state'] != 'missing', \
        (row['id'], 'unimplemented entry: add it to NOT_PLANNED or implement it')
    return 'partial' if OPEN.search(row['implementation_state']) else 'supported'


def features_table():
    lines = ['| Protocol | Status | Notes |', '| --- | --- | --- |']
    for row in entries:
        note = row['implementation_state'].replace('|', '/')
        reason = NOT_PLANNED.get(row['id']) or OPTIONAL.get(row['id'])
        if reason:
            note = reason + ' ' + note
        lines.append('| ' + row['name'] + ' | ' + protocol_status(row) +
                     ' | ' + note + ' |')
    return '\n'.join(lines) + '\n'


if args.features:
    page = repo / 'docs/features.md'
    begin, end = '<!-- protocols:begin -->\n', '<!-- protocols:end -->'
    text = page.read_text()
    head, rest = text.split(begin, 1)
    _, tail = rest.split(end, 1)
    new = head + begin + features_table() + end + tail
    if args.check:
        assert new == text, f'Stale protocol table: {page}'
    else:
        page.write_text(new)
    print('Wayland features table: ' + str(len(entries)) + ' entries ' +
          ('match' if args.check else 'written'))
    sys.exit(0)
assert len(entries) == 58, 'The audit has exactly 58 entries'
assert len({row['id'] for row in entries}) == 58
for row in entries:
    for key in ('id', 'name', 'area', 'what', 'why', 'implementation',
                'implementation_state', 'code_surface', 'acceptance'):
        assert row.get(key), (row['id'], key)
    assert row.get('specifications'), (row['id'], 'missing specification')
    assert row.get('commits'), (row['id'], 'missing protocol commit')
    assert any(e['path'] == 'evidence/wayland/' + row['id'] + '.txt'
               for e in row['evidence']), (row['id'], 'missing dedicated evidence')
    for commit in row['commits']:
        subprocess.run(['git', '-C', str(repo), 'cat-file', '-e',
                        commit.split()[0] + '^{commit}'], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    for evidence in row['evidence']:
        assert (repo / evidence['path']).is_file(), evidence
    for surface in row['code_surface']:
        if 'planned' not in surface['symbol']:
            assert (repo / surface['path']).is_file(), surface

def render(vault):
    text = [
        '---', 'type: reference', 'title: Wayland protocol catalogue',
        'updated: ' + data['updated'], 'tags:', '  - shale', '  - wayland', '---', '',
        '# Wayland protocol catalogue', '',
        ('[[Master record#Daily-driver remediation plan|Master scope and gates]]'
         if vault else '[Master scope and gates](../MASTER.md#daily-driver-remediation-plan)'), '',
        'Target: handle all 58 original audit entries with implementation, policy, tests and explicit evidence. '
        'The inventory includes protocol families, Xwayland and portal/session configuration; it is not 58 independent globals.', '',
        '> Source baseline: ' + data['baseline_commit'] + '. Advertisement, source wiring, automated behavior and hardware acceptance '
        'are different evidence levels. Missing or partial entries remain open. A test file is not a test pass.', '',
        'Structured source: ' + ('wayland-protocols.json in the given folder.' if vault else
        'wayland-protocols.json, mirrored here for standalone clones.') +
        ' Regenerate with python3 scripts/sync-wayland-catalogue.py; --check verifies both snapshots.', '',
        '## Implementation progress', '',
        str(sum(bool([e for e in row['evidence'] if e['path'].startswith('evidence/wayland/')]) for row in entries)) +
        ' entries have dedicated implementation, fix or verification records. ' +
        str(sum(row['implementation_state'] == 'missing' for row in entries)) +
        ' entries remain unimplemented. This is not a count of fully conformant protocols.', '',
        'Per-protocol logs are kept outside this repository. Each implementation slice has its own Conventional Commit. '
        'The shared lifecycle and client harness have separate infrastructure commits. '
        'No production session was replaced or restarted.', '',
        '## Inventory', '',
        '| ID | Entry | Area | Current evidence/state |',
        '| --- | --- | --- | --- |',
    ]
    for row in entries:
        text.append('| ' + row['id'] + ' | ' + row['name'] + ' | ' + row['area'] +
                    ' | ' + row['implementation_state'] + ' |')
    for row in entries:
        text += ['', '## ' + row['id'] + ' — ' + row['name'], '',
                 '**What:** ' + row['what'] + '.', '',
                 '**Why:** ' + row['why'], '',
                 '**Implementation and policy:** ' + row['implementation'], '',
                 '**Code surface:**', '']
        for surface in row['code_surface']:
            label = surface['path']
            if vault or not (repo / label).is_file():
                text.append('- ' + label + ' — ' + surface['symbol'] +
                            (' (proposed, no implementation claimed)' if 'planned' in surface['symbol'] else ''))
            else:
                text.append('- [' + label + '](../../' + label + ') — ' + surface['symbol'])
        text += ['', '**Evidence:** ' + row['implementation_state'] + '.']
        for evidence in row['evidence']:
            text += ['- ' + evidence['path'] + ': ' + evidence['level']]
        if not row['evidence']:
            text += ['- No dedicated execution evidence recorded.']
        text += ['', '**Remaining acceptance:** ' + row['acceptance'], '',
                 '**Original audit observation:** ' + row['original_audit']]
        text += ['', '**Protocol commits:**', '']
        text += ['- ' + commit for commit in row.get('commits', [])]
        for spec in row.get('specifications', []):
            text += ['', '**Specification:** ' + spec]
    return '\n'.join(text) + '\n'

targets = [(snapshot, json.dumps(data, indent=2) + '\n'),
           (repo / 'docs/wayland-protocols.md', render(False))]
if args.vault:
    targets += [(args.vault / 'Wayland protocol catalogue.md', render(True))]
for path, content in targets:
    if args.check:
        assert path.exists() and path.read_text() == content, f'Stale catalogue: {path}'
    else:
        path.write_text(content)
print('Wayland catalogue: 58 entries validated; ' +
      ('snapshots match' if args.check else 'snapshots refreshed'))
