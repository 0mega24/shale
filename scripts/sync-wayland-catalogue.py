#!/usr/bin/env python3
"""Render the 58-entry protocol catalogue from vault-owned structured records."""
import argparse
import json
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true')
parser.add_argument('--vault', type=Path,
                    default=Path.home() / 'Vault/Projects/Shale research')
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
canonical = args.vault / 'wayland-protocols.json'
snapshot = repo / '.wiki/reference/wayland-protocols.json'
source = canonical if canonical.exists() else snapshot
data = json.loads(source.read_text())
entries = data['entries']
assert len(entries) == 58, 'The audit has exactly 58 entries'
assert len({row['id'] for row in entries}) == 58
for row in entries:
    for key in ('id', 'name', 'area', 'what', 'why', 'implementation',
                'implementation_state', 'code_surface', 'acceptance'):
        assert row.get(key), (row['id'], key)
    assert row.get('specifications'), (row['id'], 'missing specification')
    assert row.get('commits'), (row['id'], 'missing protocol commit')
    assert any(e['path'] == '.wiki/evidence/wayland/' + row['id'] + '.txt'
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
        'Structured source: ' + ('wayland-protocols.json in this vault folder.' if vault else
        'vault-owned wayland-protocols.json, mirrored here for standalone clones.') +
        ' Regenerate with python3 scripts/sync-wayland-catalogue.py; --check verifies both snapshots.', '',
        '## Implementation progress', '',
        str(sum(bool([e for e in row['evidence'] if e['path'].startswith('.wiki/evidence/wayland/')]) for row in entries)) +
        ' entries have dedicated implementation, fix or verification records. ' +
        str(sum(row['implementation_state'] == 'missing' for row in entries)) +
        ' entries remain unimplemented. This is not a count of fully conformant protocols.', '',
        'Per-protocol logs live in .wiki/evidence/wayland/. Each implementation slice has its own Conventional Commit. '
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
           (repo / '.wiki/reference/wayland-protocols.md', render(False))]
if canonical.exists():
    targets += [(args.vault / 'Wayland protocol catalogue.md', render(True))]
for path, content in targets:
    if args.check:
        assert path.exists() and path.read_text() == content, f'Stale catalogue: {path}'
    else:
        path.write_text(content)
print('Wayland catalogue: 58 entries validated; ' +
      ('snapshots match' if args.check else 'snapshots refreshed'))
