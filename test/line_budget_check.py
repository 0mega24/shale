#!/usr/bin/env python3
"""Cases for scripts/check-line-budget.py: a scope over its budget fails, at or under passes."""
import importlib.util
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('budget', ROOT / 'scripts' / 'check-line-budget.py')
BUDGET = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUDGET)

TABLE = '''# comment
code  100  src shalec

test  50   test
'''
COUNTS = {('src', 'shalec'): 100, ('test',): 51}

failures = 0


def check(name, got, want):
    global failures
    if got != want:
        failures += 1
        print(f'FAIL {name}: got {got!r}, want {want!r}')


scopes = BUDGET.parse(TABLE)
check('parse', scopes, [('code', 100, ('src', 'shalec')), ('test', 50, ('test',))])
over = BUDGET.over_budget(scopes, lambda paths: COUNTS[paths])
check('one scope over', over, [('test', 51, 50)])
check('all under', BUDGET.over_budget(scopes, lambda paths: 1), [])
try:
    BUDGET.parse('code ten src\n')
    check('bad budget raises', 'no error', 'ValueError')
except ValueError:
    pass
check('repo budget file parses', len(BUDGET.parse((ROOT / 'scripts' / 'line-budget').read_text())) > 0,
      True)
sys.exit(1 if failures else 0)
