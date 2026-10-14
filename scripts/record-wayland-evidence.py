#!/usr/bin/env python3
"""Copy a Meson protocol log without its inherited environment header."""
import argparse
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('protocol_id')
parser.add_argument('log', type=Path)
args = parser.parse_args()
assert args.protocol_id.startswith('WL-') and args.protocol_id[3:].isdigit()
root = Path(__file__).resolve().parents[1]
target = root / '.wiki/evidence/wayland' / (args.protocol_id + '.txt')
lines = args.log.read_text().splitlines()
# Meson prints every inherited variable, including credentials unrelated to the
# test. Keep commands, assertions and results; never preserve that header.
lines = [line.rstrip() for line in lines
         if not line.startswith('Inherited environment:')]
target.write_text('Protocol ' + args.protocol_id +
                  ' automated headless evidence; physical outputs were not exercised.\n\n' +
                  '\n'.join(lines) + '\n')
print(target.relative_to(root))
