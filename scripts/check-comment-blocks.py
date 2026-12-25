#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Check comment placement in C definition blocks (docs/STYLE_GUIDE.md, Comments).

A definition block is a run of members with no blank line between them: struct
or union fields, enum variants, or a run of file-scope `static`/`const` objects.
Function bodies and initializers are not checked.

Usage: check-comment-blocks.py FILE...
"""
import re
import sys

MAX_COLUMNS = 100
TAB = 8
RECORD = re.compile(r'\b(struct|union|enum)\b')
DIRECTIVE = re.compile(r'^(//|/\*)\s*(NOLINT|clang-format (on|off))')
PROTOTYPE = re.compile(r'[A-Za-z_]\w*\s*\(\s*[^*\s]')


class Source:
    """Code with comments and literals blanked, plus the comment spans."""

    def __init__(self, text):
        self.lines = text.split('\n')
        self.comments = []  # (start_line, start_col, end_line, after_code)
        out = []
        i, n, line, line_start = 0, len(text), 0, 0
        code_on_line = False
        while i < n:
            c = text[i]
            two = text[i:i + 2]
            if two in ('//', '/*'):
                if two == '//':
                    end = text.find('\n', i)
                    end = n if end < 0 else end
                else:
                    end = text.find('*/', i + 2)
                    end = n if end < 0 else end + 2
                body = text[i:end]
                breaks = body.count('\n')
                if not DIRECTIVE.match(body):
                    self.comments.append((line, i - line_start, line + breaks, code_on_line))
                out.append(re.sub(r'[^\n]', ' ', body))
                if breaks:
                    line += breaks
                    line_start = text.rfind('\n', 0, end) + 1
                    code_on_line = False
                i = end
                continue
            if c in '"\'':
                j = i + 1
                while j < n and text[j] not in (c, '\n'):
                    j += 2 if text[j] == '\\' else 1
                if j < n and text[j] == c:
                    j += 1
                out.append(' ' * (j - i))
                code_on_line = True
                i = j
                continue
            out.append(c)
            if c == '\n':
                line += 1
                line_start = i + 1
                code_on_line = False
            elif not c.isspace():
                code_on_line = True
            i += 1
        self.code_lines = ''.join(out).split('\n')
        self.pp = set()
        cont = False
        for number, code in enumerate(self.code_lines):
            if cont or code.lstrip().startswith('#'):
                self.pp.add(number)
                cont = code.rstrip().endswith('\\')
            else:
                cont = False

    def vcol(self, number, col):
        return len(self.lines[number][:col].expandtabs(TAB))

    def indent(self, number):
        line = self.lines[number].expandtabs(TAB)
        return len(line) - len(line.lstrip())

    def width(self, number):
        return len(self.lines[number].rstrip().expandtabs(TAB))


class Scope:
    """A record body or the file scope: its line range and member spans."""

    def __init__(self, kind, first, last=None):
        self.kind = kind  # 'struct', 'enum' or 'file'
        self.first = first
        self.last = last
        self.members = []  # (start_line, end_line)


class Frame:
    """One open brace level while scanning."""

    def __init__(self, kind, scope=None):
        self.kind = kind  # 'file', 'struct', 'enum', 'func', 'init' or 'other'
        self.scope = scope
        self.prefix = ''
        self.start = None

    def end_member(self, number):
        if self.start is not None:
            if self.kind != 'file' or file_member(self.prefix):
                self.scope.members.append((self.start, number))
        self.prefix = ''
        self.start = None


def file_member(text):
    """True for a file-scope static or const object declaration."""
    text = ' '.join(text.split())
    if not re.match(r'(static|const|extern\s+const)\b', text):
        return False
    return not PROTOTYPE.search(text.split('=', 1)[0])


def brace_kind(prefix):
    prefix = prefix.strip()
    if '=' in prefix:
        return 'init'
    if RECORD.search(prefix) and not prefix.endswith(')'):
        return 'enum' if re.search(r'\benum\b', prefix) else 'struct'
    if re.search(r'\)(\s*\w+)?$', prefix):
        return 'func'
    return 'other'


def scan(src):
    """Return the file scope and every struct, union and enum body outside functions."""
    file_scope = Scope('file', 0, len(src.code_lines) - 1)
    scopes = [file_scope]
    stack = [Frame('file', file_scope)]
    for number, code in enumerate(src.code_lines):
        if number in src.pp:
            continue
        for c in code:
            top = stack[-1]
            if top.kind in ('func', 'init', 'other'):
                if c == '{':
                    stack.append(Frame(top.kind))
                elif c == '}':
                    stack.pop()
                    parent = stack[-1]
                    if parent.kind == 'file' and top.kind == 'func':
                        parent.end_member(number)
                    elif parent.kind in ('file', 'struct', 'enum'):
                        parent.prefix += '}'
                continue
            if c.isspace():
                top.prefix += ' '
                continue
            if top.start is None:
                top.start = number
            if c == '{':
                kind = brace_kind(top.prefix)
                scope = None
                if kind in ('struct', 'enum'):
                    scope = Scope(kind, number + 1)
                    scopes.append(scope)
                top.prefix += '{'
                stack.append(Frame(kind, scope))
            elif c == '}' and len(stack) > 1:
                child = stack.pop()
                if child.kind == 'enum':
                    child.end_member(number)
                child.scope.last = number - 1
                stack[-1].prefix += '}'
            elif (c == ';' and top.kind in ('struct', 'file')) or (c == ',' and top.kind == 'enum'):
                top.end_member(number)
            else:
                top.prefix += c
        if stack[-1].kind in ('file', 'struct', 'enum'):
            stack[-1].prefix += ' '
    return [s for s in scopes if s.last is not None and s.members]


def check_scope(src, scope, comment_only, trailing):
    errors = []
    member_of = {}
    for index, (start, end) in enumerate(scope.members):
        for number in range(start, end + 1):
            member_of[number] = index

    def kind(number):
        if number < scope.first or number > scope.last:
            return 'edge'
        if number in member_of:
            return 'member'
        if number in comment_only:
            return 'comment'
        if src.lines[number].strip() == '':
            return 'blank'
        return 'other'

    # A note on one member stays on its line, within MAX_COLUMNS.
    for start, end in scope.members:
        for number in range(start, end + 1):
            if number not in trailing:
                continue
            if trailing[number][1] != number:
                errors.append((number, 'trailing note wraps; keep it on one line'))
            elif src.width(number) > MAX_COLUMNS:
                errors.append((number, f'trailing note passes column {MAX_COLUMNS}'))

    # Each comment run is the doc of the next member, a wrapped trailing note or a stray note.
    doc = {}
    number = scope.first
    while number <= scope.last:
        if kind(number) != 'comment':
            number += 1
            continue
        first = number
        while kind(number) == 'comment':
            number += 1
        prev = first - 1
        if kind(prev) == 'member' and prev in trailing:
            col, end = trailing[prev]
            if end >= first:
                continue
            if src.vcol(prev, col) == src.indent(first):
                errors.append((first, 'trailing note wraps; keep it on one line'))
                continue
        if kind(number) == 'member':
            doc[member_of[number]] = first
        elif scope.kind != 'file':
            errors.append((first, f'note is not above a member; move it to the {scope.kind} '
                           'doc comment or delete it'))

    # A documented member gets a blank line before and after it. This also keeps
    # a block from mixing documented and undocumented members.
    for index, first in doc.items():
        end = scope.members[index][1]
        if kind(first - 1) not in ('blank', 'edge') or kind(end + 1) not in ('blank', 'edge'):
            errors.append((first, 'documented member needs a blank line before and after it '
                           '(no mixed or stacked blocks)'))
    return errors


def check(path, text):
    src = Source(text)
    comment_only = set()
    trailing = {}
    for start, col, end, after_code in src.comments:
        if after_code:
            trailing[start] = (col, end)
        for number in range(start, end + 1):
            if number not in src.pp and src.code_lines[number].strip() == '':
                comment_only.add(number)
    errors = set()
    for scope in scan(src):
        errors.update(check_scope(src, scope, comment_only, trailing))
    return [f'{path}:{number + 1}: {msg}' for number, msg in sorted(errors)]


def main(argv):
    if not argv:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    findings = []
    for path in argv:
        with open(path, encoding='utf-8') as handle:
            findings += check(path, handle.read())
    for finding in findings:
        print(finding)
    if findings:
        print(f'check-comment-blocks: {len(findings)} finding(s); '
              'see docs/STYLE_GUIDE.md (Comments)', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
