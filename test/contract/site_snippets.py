#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Each shalec command on the pages of the site is one that shale understands: the lines of the sh blocks and the shalec
commands of bind() and gesture() in the Lua blocks. A command may be refused for the state of this session (no such
monitor, no tab row), but not for its words: an unknown flag, a wrong value, a missing argument."""
import re
import shlex
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402

PAGES = Path(__file__).resolve().parents[2]/'site/src/content/docs'
# How shale words a command that it does not understand: also "no option", "no layout" and "must be". A refusal for the state
# reads "no such ...", "not in ...".
WORDS = re.compile(r"^(unknown|invalid)\b|^no (option|layout)\b|\brequires\b|not one of|must be")
# What shalec does itself, without shale.
OWN = {'watch'}
# What would end this session before the other commands run.
END = (['wm', '--quit'], ['wm', '-q'])


def commands():
    for page in sorted(PAGES.rglob('*.mdx')):
        text = page.read_text()
        for lang, code in re.findall(r'```(lua|sh)\n(.*?)```', text, re.S):
            lines = [line for line in code.split('\n') if line.strip().startswith('shalec ')] if lang == 'sh' else \
                re.findall(r'(?:bind|gesture)\([^,]+,\s*"(shalec [^"]*)"', code)
            for line in lines:
                args = shlex.split(line, comments=True)[1:]
                if args and args[0] not in OWN and args[:2] not in END:
                    yield page.relative_to(PAGES), args


found = list(commands())
assert len(found) > 50, f'only {len(found)} commands on the pages: is the pattern still right?'
# The layouts that a page defines with layout(), so that its `subspace -l NAME` has one: each fills the area.
names = sorted({n for page in PAGES.rglob('*.mdx') for n in re.findall(r'layout\("(\w+)"', page.read_text())})
config = 'config("tabs.enabled", true)\n' + ''.join(
    f'layout("{n}", function(area, windows)\n'
    '    local boxes = {}\n'
    '    for i in ipairs(windows) do boxes[i] = {x = 0, y = 0, width = area.width, height = area.height} end\n'
    '    return boxes\nend)\n' for n in names)
wrong = []
with Session(config, WLR_HEADLESS_OUTPUTS='2') as session:
    for name in 'abc':
        session.client()('open', name)
    for page, args in found:
        done = session.command(*args)
        if not done['ok'] and WORDS.search(done['error']):
            wrong.append(f"{page}: shalec {' '.join(args)}: {done['error']}")
assert not wrong, '\n'.join(wrong)
print(f'{len(found)} commands of the site understood')
