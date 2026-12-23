#!/usr/bin/env python3
"""Generate Shale's IPC and configuration reference from source.

The parser (`src/ipc/parse.c`), the compiled defaults (`src/config.c`) and
every `shale_config_get*` call site are the source of truth; the reference
pages under `docs/` supply descriptions. Adding a flag, verb or key
in C makes it appear here on the next build; anything without documentation,
a default, or with disagreeing defaults is reported as a problem.

  gen-reference.py --html out.html     interactive reference page
  gen-reference.py --json out.json     raw model
  gen-reference.py --lua out.lua       full config with every default
  gen-reference.py --nix out.json      settings and rule options with their types, for nix/
  gen-reference.py --check             fail on drift (used by meson test)
"""
import argparse
import html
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
    r'|strcmp\(\s*(?P<expr>[^,()]+(?:\[[^\]]*\])?)\s*,\s*"(?P<lit>[^"]*)"\s*\)\s*(?P<op>[!=]=)\s*0'
    r'|"(?P<hint>[^"]*requires[^"]*)"')
VERB_EXPRS = {'v', 'verb', 'argv[0]'}


def extract_parser(name, body):
    """Ordered flags and verbs of one parser with their accepted values."""
    entries, current = [], None
    for m in TOKEN.finditer(body):
        if m.group('short'):
            names = [m.group('short'), m.group('long')]
            current = next((e for e in entries if e['names'] == names), None)
            if current is None:
                current = {'kind': 'flag', 'names': names, 'values': [], 'hint': ''}
                entries.append(current)
            continue
        if m.group('hint') is not None:
            if current is not None and not current['hint']:
                current['hint'] = m.group('hint')
            continue
        expr, lit = m.group('expr').strip(), m.group('lit')
        if lit == '':
            continue
        if lit == '--':
            continue
        if lit.startswith('-'):
            names = [lit]
            current = next((e for e in entries if lit in e['names']), None)
            if current is None:
                current = {'kind': 'flag', 'names': names, 'values': [], 'hint': ''}
                entries.append(current)
            continue
        flags_seen = any(e['kind'] == 'flag' for e in entries)
        if expr in VERB_EXPRS and not flags_seen and (
                current is None or current['kind'] == 'verb'):
            current = next((e for e in entries if lit in e['names']), None)
            if current is None:
                current = {'kind': 'verb', 'names': [lit], 'values': [], 'hint': ''}
                entries.append(current)
            continue
        if current is not None and lit not in current['values']:
            current['values'].append(lit)
    return entries


def ipc_model(parse_src):
    bodies = function_bodies(parse_src)
    _, dispatcher = bodies['ipc_parse']
    subjects = []
    for block in re.finditer(r'if \(((?:strcmp\(subj, "[^"]+"\) == 0(?:\s*\|\|\s*)?)+)\)\s*\{(.*?)\n\t\}',
                             dispatcher, re.S):
        names = re.findall(r'"([^"]+)"', block.group(1))
        call = re.search(r'parse_(\w+)\(', block.group(2))
        parser = f'parse_{call.group(1)}' if call else None
        start, body = bodies.get(parser, (0, '')) if parser else (0, '')
        subjects.append({
            'name': names[0], 'aliases': names[1:], 'parser': parser,
            'line': line_of(parse_src, start) if parser else None,
            'entries': extract_parser(parser, body) if parser else [],
        })
    lists = {}
    _, selector = bodies.get('parse_selector', (0, ''))
    lists['selector_refs'] = [lit for expr, lit in re.findall(
        r'strcmp\(\s*(base)\s*,\s*"([^"]+)"\s*\)', selector)]
    return subjects, lists


def ipc_docs():
    """Per-subject documentation keyed by flag or verb token."""
    text = IPC_DOC.read_text()
    docs, prose = {}, {}
    for section in re.split(r'^### ', text, flags=re.M)[1:]:
        head = re.match(r'`(\w+)`', section)
        if not head:
            continue
        subject = head.group(1)
        entry = docs.setdefault(subject, {})
        entry['_summary'] = section.split('\n', 1)[0].split('—', 1)[-1].strip()
        for row in re.findall(r'^\|(.+)\|\s*$', section, re.M):
            cells = [c.strip() for c in re.split(r'(?<!\\)\|', row)]
            if len(cells) < 2 or set(cells[0]) <= set('-: '):
                continue
            tokens = re.findall(r'`([^`]+)`', cells[0])
            args = cells[1].strip('`').replace('\\|', '|') if len(cells) > 2 else ''
            desc = cells[-1].replace('\\|', '|')
            for tok in tokens:
                for word in tok.split():
                    entry.setdefault(word.strip(','), {'args': args, 'desc': desc})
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
                unquoted = re.sub(r'"[^"]*"', '', text)
                comment = usage.split('#', 1)[1].strip() if '#' in usage else ''
                words = re.findall(r'(?<![\w<])(--?[a-zA-Z][\w-]*)', unquoted)
                words += [w for group in re.findall(r'\[([^\]]+)\]', text)
                          for w in group.split('|') if re.fullmatch(r'[a-z][\w-]*', w)]
                first = re.match(r'\s*([a-z][\w-]*)', text)
                if first:
                    words.append(first.group(1))
                for word in words:
                    entry.setdefault(word, {'args': text.strip(), 'desc': comment})
    for para in re.split(r'\n\s*\n', text):
        m = re.match(r'`([\w-]+)` (is|removes|toggles|takes|returns|opens|closes|hides|cycles|shows|lists)\b', para.strip())
        if m:
            prose.setdefault(m.group(1), ' '.join(para.split()))
    for subject in docs.values():
        for word, item in subject.items():
            if word != '_summary' and not item['desc'] and word in prose:
                item['desc'] = prose[word]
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
    section = re.search(r'^### Event catalogue\n(.*?)(?=^#{2,3} )', IPC_DOC.read_text(), re.M | re.S)
    body = section.group(1) if section else ''
    names = set()
    for block in re.findall(r'```\n(.*?)```', body, re.S):
        names.update(re.findall(r'^([a-z_]+)\b', block, re.M))
    names.update(re.findall(r'"event":"([a-z_]+)"', body))
    return names


# ------------------------------------------------------------------ config

STRING = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
GETTER = re.compile(r'\bshale_config_get(?:_(?P<type>int|bool|double|color))?'
                    r'(?:_for_(?P<scope>desktop|monitor|role))?\s*\(')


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
    config_src = (SRC / 'config.c').read_text()
    table = re.search(r'defaults\[\] = \{(.*?)\n\};', config_src, re.S).group(1)
    defaults = {}
    for m in re.finditer(r'\{\s*"([^"]+)"\s*,\s*((?:"[^"]*"\s*)+)(?:,\s*CONFIG_\w+\s*)?\}', strip_comments(table)):
        defaults[m.group(1)] = ''.join(re.findall(r'"([^"]*)"', m.group(2)))
    keys = {k: {'key': k, 'default': v, 'types': set(), 'scopes': set(),
                'sites': [], 'fallbacks': []}
            for k, v in defaults.items()}
    patterns = {}
    for path, text in sources.items():
        for m in re.finditer(r'"([a-z][a-z0-9_.]*[._])%[su]"', text):
            patterns.setdefault(m.group(1) + '<name>', set()).add(path)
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
    outside = {lit for path, text in sources.items() if path != 'src/config.c'
               for lit in STRING.findall(text)}
    for key, entry in keys.items():
        entry['doc'] = docs.get(key)
        entry['types'] = sorted(entry['types'])
        entry['scopes'] = sorted(entry['scopes'])
        entry['referenced'] = bool(entry['sites']) or key in outside
    return keys, patterns, docs


# ------------------------------------------------------------- protocols

# Each call that passes the wl_display creates a Wayland global, except the three
# helpers below (a layout, a registry and the Xwayland server take the display too).
CREATE = re.compile(r'\bwlr_(\w+?)_create(?:_with_\w+)?\(\s*(?:\w+(?:->|\.))*wl_display\b')
GLOBAL = re.compile(r'\bwl_global_create\(\s*(?:\w+(?:->|\.))*wl_display\s*,\s*&(\w+)_interface')
NOT_GLOBAL = {'output_layout', 'xdg_foreign_registry', 'xwayland'}


def protocol_globals(sources):
    found = []
    for path, text in sources.items():
        hits = [(m.start(), m.group(1)) for m in CREATE.finditer(text)
                if m.group(1) not in NOT_GLOBAL]
        hits += [(m.start(), m.group(1)) for m in GLOBAL.finditer(text)]
        for offset, name in sorted(hits):
            found.append({'name': name, 'site': f'{path}:{line_of(text, offset)}'})
    return found


# --------------------------------------------------------------- problems

def problems(subjects, ipcdocs, keys, cfgdocs, lists, lua, literals):
    found = []
    names = {n for s in subjects for n in [s['name'], *s['aliases']]}
    # What, the names in the code, the names in the doc, the doc.
    for what, code, doc, where in (
            ('IPC event', set(lists['event_types']), event_catalogue(), 'docs/ipc.md'),
            ('IPC event', set(lists['event_types']), config_doc_names('### Events', 2), CONFIG_DOC.name),
            ('IPC subject', {s['name'] for s in subjects}, set(ipcdocs), 'docs/ipc.md'),
            ('IPC subject', names, config_doc_names('## IPC command inventory', 1), CONFIG_DOC.name),
            ('Lua function', lua, config_doc_names('### Global API', 1), CONFIG_DOC.name)):
        if not code:
            found.append(('empty', what, '', 'no name found in src/, the scan is broken'))
        found += [('undocumented', what, name, f'not in {where}') for name in sorted(code - doc)]
        found += [('stale', what, name, f'in {where} but not in the code') for name in sorted(doc - code)]
    for name in ('selector_filters', 'selector_refs'):
        if not lists[name]:
            found.append(('empty', name, '', 'no name found in src/, the scan is broken'))
    for subject in subjects:
        # A flag must be in this parser. Another word can be a value that a later step reads.
        flags = {n for entry in subject['entries'] for n in entry['names']}
        for word in ipcdocs.get(subject['name'], {}):
            if '.' not in word and word != '_summary' and \
                    word not in (flags if word.startswith('-') else literals):
                found.append(('stale', 'IPC word', f'{subject["name"]} {word}',
                              'in docs/ipc.md but not in the code'))
        doc = ipcdocs.get(subject['name'], {})
        for entry in subject['entries']:
            if not any(n in doc for n in entry['names']):
                found.append(('ipc-undocumented', subject['name'],
                              '/'.join(entry['names']),
                              f'not described in docs/ipc.md under `{subject["name"]}`'))
    for key, entry in sorted(keys.items()):
        if entry['default'] is None:
            found.append(('config-no-default', key, '', 'read in code but missing from the defaults table in src/config.c'))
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
        '-- Generated by scripts/gen-reference.py from src/config.c and the',
        '-- configuration reference. Every runtime key appears with its compiled',
        '-- default, so loading this file changes nothing; copy the lines you want',
        '-- to change into ~/.config/shale/config.lua. Regenerate with',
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
    """The types, ranges and choices are those of the schema in src/config.c, which checks every write."""
    src = strip_comments((SRC / 'config.c').read_text())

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


def render_html(model):
    data = json.dumps(model, separators=(',', ':')).replace('</', '<\\/')
    return PAGE.replace('/*DATA*/null', data)


def build_model():
    parse_src = strip_comments((SRC / 'ipc/parse.c').read_text())
    subjects, lists = ipc_model(parse_src)
    names_src = strip_comments((SRC / 'ipc/names.c').read_text())
    lists['event_types'] = table_names(names_src, 'ipc_event_types')
    lists['selector_filters'] = table_names(names_src, 'ipc_filters')
    ipcdocs = ipc_docs()
    for subject in subjects:
        doc = ipcdocs.get(subject['name'], {})
        subject['summary'] = doc.get('_summary', '')
        for entry in subject['entries']:
            d = next((doc[n] for n in entry['names'] if n in doc), None)
            entry['args'] = d['args'] if d else ''
            entry['desc'] = d['desc'] if d else ''
            entry['documented'] = d is not None
    sources = {str(p.relative_to(ROOT)): strip_comments(p.read_text())
               for p in sorted(SRC.rglob('*.c'))}
    keys, patterns, cfgdocs = config_model(sources)
    lua_src = sources['src/config/lua_api.c']
    shale_table = re.findall(r'lua_pushcfunction\(L, shale_lua_call_\w+\);\s*lua_setfield\(L, -2, "(\w+)"\)', lua_src)
    lua_globals = sorted(table_names(lua_src, 'lua_apis') + ['shale.' + name for name in shale_table])
    literals = {lit for text in sources.values() for lit in STRING.findall(text)}
    literals.update(*setting_choices(sources['src/config.c']).values())
    found = problems(subjects, ipcdocs, keys, cfgdocs, lists, set(lua_globals), literals)
    return {
        'subjects': subjects,
        'lists': lists,
        'config': [dict(v, doc=v['doc']) for _, v in sorted(keys.items())],
        'patterns': sorted(patterns),
        'lua_globals': lua_globals,
        'protocols': protocol_globals(sources),
        'problems': [dict(zip(('kind', 'item', 'where', 'detail'), p)) for p in found],
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--html')
    ap.add_argument('--json')
    ap.add_argument('--lua', nargs='?', const=str(LUA_CONFIG))
    ap.add_argument('--nix', nargs='?', const=str(NIX_CONFIG))
    ap.add_argument('--check', action='store_true',
                    help='exit 1 on undocumented/defaultless items or a stale generated file')
    args = ap.parse_args()
    model = build_model()
    if args.json:
        Path(args.json).write_text(json.dumps(model, indent=1) + '\n')
    if args.html:
        Path(args.html).write_text(render_html(model))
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
        # Parser sanity: an empty or broken protocol scan must not pass as "no protocols".
        if not any(p['name'] == 'xdg_shell' for p in model['protocols']):
            print('protocols: no xdg_shell global found in src/ — the protocol scan is broken')
            status = 1
        if status == 0:
            print(f"reference ok: {sum(len(s['entries']) for s in model['subjects'])} IPC entries, "
                  f"{len(model['config'])} config keys, {len(model['protocols'])} protocol globals")
        return status
    return 0


PAGE = (Path(__file__).with_name('reference-page.html')).read_text() \
    if Path(__file__).with_name('reference-page.html').exists() else '/*DATA*/null'

if __name__ == '__main__':
    sys.exit(main())
