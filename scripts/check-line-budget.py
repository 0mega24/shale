#!/usr/bin/env python3
"""Fail when a scope of tracked files has more lines than its budget in scripts/line-budget.

Usage: check-line-budget.py [BUDGET_FILE]
"""
import subprocess
import sys
from pathlib import Path


def parse(text):
    """Return (scope, budget, pathspecs) for each line that is not blank or a comment."""
    scopes = []
    for line in text.splitlines():
        words = line.split('#', 1)[0].split()
        if not words:
            continue
        if len(words) < 3 or not words[1].isdigit():
            raise ValueError(f'expected "SCOPE BUDGET PATHSPEC...", got: {line}')
        scopes.append((words[0], int(words[1]), tuple(words[2:])))
    return scopes


def tracked_lines(pathspecs):
    names = subprocess.run(['git', 'ls-files', '-z', '--', *pathspecs], check=True,
                           capture_output=True).stdout.split(b'\0')
    return sum(Path(n.decode()).read_bytes().count(b'\n') for n in names if n)


def over_budget(scopes, count):
    """Return (scope, lines, budget) for each scope whose count is above its budget."""
    over = []
    for scope, budget, pathspecs in scopes:
        lines = count(pathspecs)
        print(f'line-budget: {scope:<5} {lines:>6} of {budget}')
        if lines > budget:
            over.append((scope, lines, budget))
    return over


def main():
    path = Path(sys.argv[1] if len(sys.argv) > 1 else 'scripts/line-budget')
    over = over_budget(parse(path.read_text()), tracked_lines)
    for scope, lines, budget in over:
        print(f'line-budget: {scope} is {lines - budget} lines over its budget. Delete code, or '
              f'raise the budget in {path} with a dated entry in docs/roadmap.md.')
    return 1 if over else 0


if __name__ == '__main__':
    sys.exit(main())
