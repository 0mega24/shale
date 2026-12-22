#!/usr/bin/env python3
"""Write the protocol table in docs/features.md from the inventory in docs/wayland-protocols.md."""
import argparse
import re
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true', help='verify the table, do not write it')
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
rows = [[c.strip() for c in line.strip('|\n').split(' | ')]
        for line in (repo / 'docs/wayland-protocols.md').read_text().splitlines(True)
        if re.match(r'\| WL-\d+ ', line)]
assert len({r[0] for r in rows}) == len(rows) and all(len(r) == 4 for r in rows), 'bad inventory row'

# Entries that work only with a build option, a backend or a hardware feature.
OPTIONAL = {
    'WL-04': 'Needs DRM timeline support in the driver.',
    'WL-05': 'Legacy; only when the renderer has a DRM device.',
    'WL-20': 'Needs XCB at build time and Xwayland at run time.',
    'WL-49': 'Needs a gamma LUT on the output.',
    'WL-53': 'DRM backend only.',
}
OPEN = re.compile(r'\b(open|pending|tracked separately|not advertised)\b')

lines = ['| Protocol | Status | Notes |', '| --- | --- | --- |']
for id, name, _, state in rows:
    assert state != 'missing', (id, 'unimplemented entry')
    status = 'optional' if id in OPTIONAL else 'partial' if OPEN.search(state) else 'supported'
    note = (OPTIONAL[id] + ' ' if id in OPTIONAL else '') + state
    lines.append(f'| {name} | {status} | {note} |')

page = repo / 'docs/features.md'
begin, end = '<!-- protocols:begin -->\n', '<!-- protocols:end -->'
text = page.read_text()
head, rest = text.split(begin, 1)
_, tail = rest.split(end, 1)
new = head + begin + '\n'.join(lines) + '\n' + end + tail
if args.check:
    assert new == text, f'Stale protocol table: {page}'
else:
    page.write_text(new)
print(f'Wayland features table: {len(rows)} entries ' + ('match' if args.check else 'written'))
