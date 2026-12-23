#!/usr/bin/env python3
"""Compare the names in the code with those in the docs, and generate the files that list every setting.

The parser, the defaults and each `shale_config_get*` call in src/ are the truth. A table is found by its name, in any file.
docs/ipc.md and docs/configuration-and-features.md have the words for people.

  gen-reference.py --check             fail on a difference or an old generated file (make docs-check)
  gen-reference.py --lua [out.lua]     every setting with its default
  gen-reference.py --nix [out.json]    settings and rule options with their types, for nix/
  gen-reference.py --json out.json     the model, for the tests
"""
import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
IPC_DOC = ROOT / 'docs/ipc.md'
CONFIG_DOC = ROOT / 'docs/configuration-and-features.md'
LUA_CONFIG = ROOT / 'contrib/reference-config.lua'
NIX_CONFIG = ROOT / 'nix/config.json'
CONFIG_TABLE = 'struct default_kv defaults[] = {'


def strip_comments(text):
    """Remove C comments while keeping string literals intact."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith('/*', i):
            end = text.find('*/', i + 2)
            out.append(' ' * (end + 2 - i))
            i = end + 2
        elif text.startswith('//', i):
            end = text.find('\n', i)
            i = n if end < 0 else end
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def function_bodies(text):
    """Map top-level C function name -> (start offset, body text)."""
    bodies = {}
    for m in re.finditer(r'^(?:static\s+)?[\w\s\*]+?\b(\w+)\s*\([^;{]*\)\s*\{',
                         text, re.M):
        depth, i = 0, m.end() - 1
        while i < len(text):
            if text[i] == '{':
                depth += 1
            elif text[i] == '}':
                depth -= 1
                if depth == 0:
                    break
            elif text[i] == '"':
                i += 1
                while text[i] != '"':
                    i += 2 if text[i] == '\\' else 1
            i += 1
        bodies[m.group(1)] = (m.start(), text[m.end():i])
    return bodies


def line_of(text, offset):
    return text.count('\n', 0, offset) + 1


# --------------------------------------------------------------------- IPC

TOKEN = re.compile(
    r'flag_is\(\s*\w+\s*,\s*"(?P<short>[^"]+)"\s*,\s*"(?P<long>[^"]+)"\s*\)'
    r'|strcmp\(\s*(?P<expr>[^,()]+(?:\[[^\]]*\])?)\s*,\s*"(?P<lit>[^"]*)"\s*\)\s*[!=]=\s*0')
VERB_EXPRS = {'v', 'verb', 'argv[0]'}


def extract_parser(body):
    """The flags of one parser, each with its two names, and the verbs before the first flag."""
    entries, flags_seen = [], False
    for m in TOKEN.finditer(body):
        names = [m.group('short'), m.group('long')] if m.group('short') else [m.group('lit')]
        if names[0] in ('', '--'):
            continue
        flag = names[0].startswith('-')
        flags_seen |= flag
        if not flag and (flags_seen or m.group('expr').strip() not in VERB_EXPRS):
            continue
        if not any(set(names) & set(e) for e in entries):
            entries.append(names)
    return entries


def ipc_model(parse_src):
    """Subject name -> its flags and verbs."""
    bodies = function_bodies(parse_src)
    _, dispatcher = bodies['ipc_parse']
    subjects = {}
    for block in re.finditer(r'if \(((?:strcmp\(subj, "[^"]+"\) == 0(?:\s*\|\|\s*)?)+)\)\s*\{(.*?)\n\t\}',
                             dispatcher, re.S):
        name = re.search(r'"([^"]+)"', block.group(1)).group(1)
        call = re.search(r'(parse_\w+)\(', block.group(2))
        subjects[name] = extract_parser(bodies[call.group(1)][1]) if call else []
    return subjects


def ipc_docs():
    """Subject name -> the flags and verbs in its tables and usage blocks."""
    docs = {}
    for section in re.split(r'^### ', IPC_DOC.read_text(), flags=re.M)[1:]:
        head = re.match(r'`(\w+)`', section)
        if not head:
            continue
        subject = head.group(1)
        words = docs.setdefault(subject, set())
        for row in re.findall(r'^\|(.+)\|\s*$', section, re.M):
            cells = [c.strip() for c in re.split(r'(?<!\\)\|', row)]
            if len(cells) < 2 or set(cells[0]) <= set('-: '):
                continue
            words.update(w.strip(',') for tok in re.findall(r'`([^`]+)`', cells[0]) for w in tok.split())
        # Usage blocks: `shalec SUBJECT ...` plus indented continuation lines.
        for block in re.findall(r'```\n(.*?)```', section, re.S):
            usage = None
            for line in block.split('\n'):
                if line.startswith('shalec ' + subject):
                    usage = line[len('shalec ' + subject):]
                elif usage is not None and line.startswith((' ', '\t')):
                    usage = line
                else:
                    usage = None
                    continue
                text = usage.split('#', 1)[0]
                words.update(re.findall(r'(?<![\w<])(--?[a-zA-Z][\w-]*)', re.sub(r'"[^"]*"', '', text)))
                words.update(w for group in re.findall(r'\[([^\]]+)\]', text)
                             for w in group.split('|') if re.fullmatch(r'[a-z][\w-]*', w))
                words.update(re.findall(r'^\s*([a-z][\w-]*)', text))
    return docs


def table_names(src, table):
    """The first string of each row of a C table."""
    rows = re.search(re.escape(table) + r'\[\] = \{(.*?)\n\};', src, re.S)
    return re.findall(r'\{(?:\w+, )?"([^"]+)"', rows.group(1)) if rows else []


def setting_choices(config_src):
    """The words of each setting and rule option that takes one of a few."""
    rows = re.search(r'choices\[\] = \{(.*?)\n\};', config_src, re.S).group(1)
    return {key: words.split() for key, words in re.findall(r'"([^"]+)",\s*"([^"]+)"', rows)}


def config_doc_names(heading, cell):
    """Names in backticks in one column of the first table under a heading of the config doc."""
    section = CONFIG_DOC.read_text().split(f'\n{heading}\n', 1)[-1]
    table = re.search(r'(?:^\|.*\n)+', section, re.M).group(0)
    return {n for row in table.splitlines() for n in re.findall(r'`([\w.]+)`', row.split('|')[cell])}


def event_catalogue():
    """Event names in the docs/ipc.md catalogue: terse lines and JSON objects."""
    section = re.search(r'^### Event catalogue\n(.*?)(?=^#{2,3} |\Z)', IPC_DOC.read_text(), re.M | re.S)
    body = section.group(1) if section else ''
    names = set()
    for block in re.findall(r'```\n(.*?)```', body, re.S):
        names.update(re.findall(r'^([a-z_]+)\b', block, re.M))
    names.update(re.findall(r'"event":"([a-z_]+)"', body))
    return names


# ------------------------------------------------------------------ config

STRING = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
GETTER = re.compile(r'\bshale_config_get(?:_(?P<type>int|bool|double|color))?'
                    r'(?:_for_(?P<scope>desktop|monitor))?\s*\(')


def split_args(text, start):
    """Split a C call's arguments starting just after '('."""
    args, depth, cur, i = [], 0, [], start
    while i < len(text):
        c = text[i]
        if c == '"':
            j = i + 1
            while text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        if c in '([{':
            depth += 1
        elif c in ')]}':
            if depth == 0:
                args.append(''.join(cur).strip())
                return args
            depth -= 1
        elif c == ',' and depth == 0:
            args.append(''.join(cur).strip())
            cur = []
            i += 1
            continue
        cur.append(c)
        i += 1
    return args


def literal(value):
    m = re.fullmatch(r'"([^"]*)"', value)
    if m:
        return m.group(1)
    m = re.fullmatch(r'\(?\s*(-?[0-9.]+)f?\s*\)?', value)
    if m:
        return m.group(1)
    if value in ('true', 'false'):
        return value
    return None


def same_default(a, b, kind):
    if a is None or b is None:
        return True
    if kind in ('int', 'double'):
        try:
            return float(a) == float(b)
        except ValueError:
            return False
    if kind == 'bool':
        truthy = lambda v: v in ('true', 'on', '1')
        return truthy(a) == truthy(b)
    return a == b


def config_model(sources):
    config_src = source_of(sources, CONFIG_TABLE)
    table = re.search(r'defaults\[\] = \{(.*?)\n\};', config_src, re.S).group(1)
    defaults = {}
    for m in re.finditer(r'\{\s*"([^"]+)"\s*,\s*((?:"[^"]*"\s*)+)(?:,\s*CONFIG_\w+\s*)?\}', table):
        defaults[m.group(1)] = ''.join(re.findall(r'"([^"]*)"', m.group(2)))
    keys = {k: {'key': k, 'default': v, 'types': set(), 'scopes': set(),
                'sites': [], 'fallbacks': []}
            for k, v in defaults.items()}
    for path, text in sources.items():
        for m in GETTER.finditer(text):
            args = split_args(text, m.end())
            kind = m.group('type') or 'string'
            scope = m.group('scope')
            key_index = 2 if scope else 1
            if len(args) <= key_index:
                continue
            candidates = re.findall(r'"([^"]+)"', args[key_index])
            if not candidates or not re.fullmatch(r'"[^"]*"|[^"]*\?\s*"[^"]*"\s*:\s*"[^"]*"', args[key_index]):
                continue
            fallback = None
            if kind not in ('string', 'color') and len(args) > key_index + 1:
                fallback = args[key_index + 1]
            for key in candidates:
                entry = keys.setdefault(key, {'key': key, 'default': None, 'types': set(),
                                              'scopes': set(), 'sites': [], 'fallbacks': []})
                entry['types'].add(kind)
                if scope:
                    entry['scopes'].add(scope)
                site = f'{path}:{line_of(text, m.start())}'
                entry['sites'].append(site)
                if fallback is not None:
                    entry['fallbacks'].append({'site': site, 'expr': fallback,
                                               'value': literal(fallback)})
    docs = {}
    for row in re.findall(r'^\| `([^`]+)` \| ([^|]+) \| ([^|]+) \| (.+) \|\s*$',
                          CONFIG_DOC.read_text(), re.M):
        key, kind, default, desc = (c.strip() for c in row)
        default = '' if default == 'empty' else default.strip('`')
        docs[key] = {'type': kind, 'default': default, 'desc': desc}
    # Keys reached through a variable (e.g. a ternary choosing the colour
    # key) count as read when their literal appears outside the table.
    outside = {lit for text in sources.values() if text != config_src
               for lit in STRING.findall(text)}
    for key, entry in keys.items():
        entry['doc'] = docs.get(key)
        entry['types'] = sorted(entry['types'])
        entry['scopes'] = sorted(entry['scopes'])
        entry['referenced'] = bool(entry['sites']) or key in outside
    return keys, docs


# --------------------------------------------------------------- problems

def problems(subjects, ipcdocs, keys, cfgdocs, events, lua, literals):
    found = []
    # What, the names in the code, the names in the doc, the doc.
    for what, code, doc, where in (
            ('IPC event', events, event_catalogue(), 'docs/ipc.md'),
            ('IPC subject', set(subjects), set(ipcdocs), 'docs/ipc.md'),
            ('Lua function', lua, config_doc_names('### Global API', 1), CONFIG_DOC.name)):
        if not code:
            found.append(('empty', what, '', 'no name found in src/, the scan is broken'))
        found += [('undocumented', what, name, f'not in {where}') for name in sorted(code - doc)]
        found += [('stale', what, name, f'in {where} but not in the code') for name in sorted(doc - code)]
    for subject, entries in subjects.items():
        doc = ipcdocs.get(subject, set())
        # A flag must be in this parser. Another word can be a value that a later step reads.
        flags = {name for names in entries for name in names}
        found += [('stale', 'IPC word', f'{subject} {word}', 'in docs/ipc.md but not in the code')
                  for word in sorted(doc)
                  if '.' not in word and word not in (flags if word.startswith('-') else literals)]
        found += [('ipc-undocumented', subject, '/'.join(names), f'not described in docs/ipc.md under `{subject}`')
                  for names in entries if not doc & set(names)]
    for key, entry in sorted(keys.items()):
        if entry['default'] is None:
            found.append(('config-no-default', key, '', 'read in code but missing from the table of defaults'))
        if not entry['referenced']:
            found.append(('config-unused', key, '', 'has a compiled default but nothing reads it'))
        kind = (entry['types'] or ['string'])[0]
        for fb in entry['fallbacks']:
            if fb['value'] is not None and entry['default'] not in (None, '') and \
                    not same_default(fb['value'], entry['default'], kind):
                found.append(('config-fallback-mismatch', key, fb['site'],
                              f'call-site fallback {fb["expr"]} differs from default {entry["default"]!r}'))
        doc = entry['doc']
        if doc is None:
            found.append(('config-undocumented', key, '', 'no row in configuration-and-features.md'))
        elif entry['default'] is not None and not same_default(doc['default'], entry['default'], kind):
            found.append(('config-doc-default-mismatch', key, '',
                          f'documented default {doc["default"]!r} but compiled default {entry["default"]!r}'))
    for key in cfgdocs:
        if key not in keys:
            found.append(('config-doc-stale', key, '', 'documented but neither compiled nor read'))
    return found


# --------------------------------------------------------------- outputs

def lua_value(value, kinds):
    if 'bool' in kinds or value in ('true', 'false'):
        return value if value in ('true', 'false') else json.dumps(value)
    if ('int' in kinds or 'double' in kinds) and re.fullmatch(r'-?[0-9]+(\.[0-9]+)?', value or ''):
        return value
    return json.dumps(value)


def render_lua(keys):
    lines = [
        '-- Generated by scripts/gen-reference.py from the table of defaults and the',
        '-- configuration reference. Every runtime key appears with its compiled',
        '-- default, so loading this file changes nothing; copy the lines you want',
        '-- to change into ~/.config/shale/init.lua. Regenerate with',
        '--   ninja -C build reference',
        '',
        'config({',
    ]
    groups = {}
    for key, entry in sorted(keys.items()):
        if entry['default'] is None:
            continue
        groups.setdefault(key.split('.')[0] if '.' in key else 'general', []).append(entry)
    for group in sorted(groups, key=lambda g: (g != 'general', g)):
        lines.append(f'    -- {group}')
        for entry in groups[group]:
            doc = entry['doc'] or {}
            note = doc.get('desc', '')
            kind = doc.get('type') or '/'.join(entry['types']) or 'string'
            if note:
                lines.append(f'    -- {kind}: {note}')
            types = entry['types'] + ['double'] * (kind == 'number')
            lines.append(f'    [{json.dumps(entry["key"])}] = {lua_value(entry["default"], types)},')
        lines.append('')
    if lines[-1] == '':
        lines.pop()
    lines.append('})')
    return '\n'.join(lines) + '\n'


def render_nix(keys):
    """The types, ranges and choices are those of the schema beside the defaults, which checks every write."""
    src = source_of(read_sources(), CONFIG_TABLE)

    def rows(table, row):
        return re.findall(row, re.search(table + r'\[\] = \{(.*?)\};', src, re.S).group(1))

    types = dict(rows('defaults', r'"([^"]+)",\s*(?:"[^"]*"\s*)+,\s*CONFIG_(\w+)'))
    ranges = {key: [float(low), float(high)] for key, low, high in
              rows('ranges', r'"([^"]+)", (-?[\d.]+), (-?[\d.]+)')}
    choices = setting_choices(src)
    section = CONFIG_DOC.read_text().split('\n## Rules\n', 1)[-1].split('\n## ', 1)[0]
    rule_help = {name: text.strip() for names, text in
                 re.findall(r'^\| ([^|]+) \| [^|]+ \| ([^|]+) \|$', section, re.M)
                 for name in re.findall(r'`(\w+)`', names)}
    model = {
        'settings': [{'key': key, 'type': types[key].lower(), 'default': entry['default'],
                      'help': entry['doc']['desc'] if entry['doc'] else '',
                      **({'range': ranges[key]} if key in ranges else {}),
                      **({'choices': choices[key]} if key in choices else {})}
                     for key, entry in sorted(keys.items()) if key in types],
        'rules': [{'key': key, 'type': kind.lower(), 'help': rule_help.get(key, ''),
                   **({'choices': choices[key]} if key in choices else {})}
                  for key, kind in rows('rule_options', r'"(\w+)", CONFIG_(\w+)')],
        'dynamic': rows('dynamic_prefixes', r'"([^"]+)"'),
    }
    return json.dumps(model, indent=1) + '\n'


def read_sources():
    return {str(p.relative_to(ROOT)): strip_comments(p.read_text()) for p in sorted(SRC.rglob('*.c'))}


def source_of(sources, text):
    """The file that has this text, wherever it is. Empty when none has it, which the checks report."""
    return next((source for source in sources.values() if text in source), '')


def build_model():
    sources = read_sources()
    subjects = ipc_model(source_of(sources, 'strcmp(subj, '))
    events = set(table_names(source_of(sources, 'ipc_event_types[] = {'), 'ipc_event_types'))
    keys, cfgdocs = config_model(sources)
    lua_src = source_of(sources, 'lua_apis[] = {')
    shale_table = re.findall(r'lua_pushcfunction\(L, shale_lua_call_\w+\);\s*lua_setfield\(L, -2, "(\w+)"\)', lua_src)
    values = re.findall(r'lua_pushcfunction\(L, \w+\);\s*lua_setglobal\(L, "(\w+)"\)', lua_src)  # such as each(), which stages nothing
    lua = {*table_names(lua_src, 'lua_apis'), *values, *('shale.' + name for name in shale_table)}
    literals = {lit for text in sources.values() for lit in STRING.findall(text)}
    literals.update(*setting_choices(source_of(sources, CONFIG_TABLE)).values())
    found = problems(subjects, ipc_docs(), keys, cfgdocs, events, lua, literals)
    return {
        'subjects': subjects,
        'config': [v for _, v in sorted(keys.items())],
        'problems': [dict(zip(('kind', 'item', 'where', 'detail'), p)) for p in found],
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--json')
    ap.add_argument('--lua', nargs='?', const=str(LUA_CONFIG))
    ap.add_argument('--nix', nargs='?', const=str(NIX_CONFIG))
    ap.add_argument('--check', action='store_true',
                    help='exit 1 on undocumented/defaultless items or a stale generated file')
    args = ap.parse_args()
    model = build_model()
    if args.json:
        Path(args.json).write_text(json.dumps(model, indent=1) + '\n')
    keys = {c['key']: c for c in model['config']}
    if args.lua:
        Path(args.lua).write_text(render_lua(keys))
    if args.nix:
        Path(args.nix).write_text(render_nix(keys))
    if args.check:
        status = 0
        for p in model['problems']:
            print(f"{p['kind']}: {p['item']} {p['where']} — {p['detail']}".replace('  ', ' '))
            status = 1
        for path, text in ((LUA_CONFIG, render_lua(keys)), (NIX_CONFIG, render_nix(keys))):
            if not path.exists() or path.read_text() != text:
                print(f'stale: {path.relative_to(ROOT)} — run ninja -C build reference')
                status = 1
        if status == 0:
            print(f"reference ok: {sum(map(len, model['subjects'].values()))} IPC entries, "
                  f"{len(model['config'])} config keys")
        return status
    return 0


if __name__ == '__main__':
    sys.exit(main())
