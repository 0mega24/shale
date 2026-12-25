#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Cases for scripts/check-comment-blocks.py: each source gives the expected finding lines."""
import importlib.util
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('ccb', ROOT / 'scripts' / 'check-comment-blocks.py')
CCB = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CCB)

CASES = [
    ('undocumented block', '''struct a {
\tint x;
\tint y; /* short note */
};
''', []),
    ('documented and spaced', '''struct a {
\t/* doc x */
\tint x;

\t/* doc y */
\tint y;
};
''', []),
    ('mixed block', '''struct a {
\tint x;
\t/* doc y */
\tint y;
};
''', [3]),
    ('stacked documented block', '''enum e {
\t/* doc a */
\tE_A,
\t/* doc b */
\tE_B,
};
''', [2, 4]),
    ('spaced member in a big struct', '''struct a {
\tint x;
\tint w;

\t/* doc y */
\tint y;

\tint z;
};
''', []),
    ('stray note', '''struct a {
\tint x;
\t/* about the struct */

\tint y;
};
''', [3]),
    ('wrapped block trailing note', '''struct a {
\tint x; /* one
\t\t   two */
};
''', [2]),
    ('wrapped line trailing note', '''struct a {
\tint x; // one
\t       // two
\tint y;
};
''', [3]),
    ('long trailing note', 'struct a {\n\tint x; /* ' + 'n' * 100 + ' */\n};\n', [2]),
    ('function body not checked', '''static void f(void) {
\tstruct local {
\t\tint x;
\t\t/* doc */
\t\tint y;
\t};
\tint a;
\t/* step */
\tint b;
}
''', []),
    ('initializer not checked', '''static const struct a table = {
\t.x = 1,
\t/* why */
\t.y = 2,
};
''', []),
    ('const run mixed', '''static const int A = 1;
/* doc B */
static const int B = 2;
''', [2]),
    ('const run with header note', '''/* Limits for the frame loop. */

static const int A = 1;
static const int B = 2;
''', []),
    ('prototypes are not members', '''static int f(int x);
/* doc g */
static int g(int x);
''', []),
    ('lint directive is not a doc', '''struct a {
\tint x;
\t// NOLINTNEXTLINE(misc-foo): fixed signature
\tint y;
};
''', []),
    ('nested record', '''struct a {
\tstruct {
\t\tint p;
\t\t/* doc q */
\t\tint q;
\t} inner;
\tint z;
};
''', [4]),
]


def main():
    failed = 0
    for name, source, expected in CASES:
        got = [int(line.split(':')[1]) for line in CCB.check('case.c', source)]
        if got != expected:
            failed += 1
            print(f'FAIL {name}: expected lines {expected}, got {got}')
            for line in CCB.check('case.c', source):
                print('    ' + line)
    print(f'{len(CASES) - failed}/{len(CASES)} cases passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
