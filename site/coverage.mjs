// SPDX-License-Identifier: BSD-2-Clause
// Everything a user can use, read from the sources, and where the site shows it. A page names what it shows with
// shows={['setting:blur.enabled', 'shalec:node --swap']} on a component, each item by its full id: no patterns, so a
// new setting is shown nowhere until a page names it. `node coverage.mjs` fails and prints each item that no page shows; `--list` prints the inventory. sync.mjs uses the same data for its links.
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';

// Astro bundles this file when a page imports it; then the build runs in the site folder.
const site = existsSync(join(import.meta.dirname, 'coverage.mjs')) ? import.meta.dirname : process.cwd();
const root = join(site, '..');
const read = (path) => readFileSync(join(root, path), 'utf8');
// Heading ids as GitHub makes them, the same rule as scripts/check-docs.py (sync.mjs adds -1, -2 for repeats).
export const slugOf = (heading) =>
	heading
		.replace(/\[([^\]]*)\]\([^)]*\)/g, '$1')
		.toLowerCase()
		.replace(/[^\p{L}\p{M}\p{N}_\- ]/gu, '')
		.replace(/ /g, '-');
const codes = (cell) => [...cell.matchAll(/`([^`]+)`/g)].map((m) => m[1]);
// The rows of the first table after a heading that starts with `heading`.
const tableAfter = (text, heading, skip = 2) => {
	const start = text.indexOf(heading);
	if (start < 0) throw new Error(`no heading ${heading}`);
	const rows = [];
	for (const line of text.slice(start).split('\n').slice(1)) {
		if (line.startsWith('|')) rows.push(line.split(/(?<!\\)\|/).slice(1, -1).map((c) => c.trim()));
		else if (rows.length || /^#/.test(line)) break;
	}
	return rows.slice(skip);
};

export function inventory() {
	const items = [];
	// what: one line from the source; href: where the reference has it, from the root of the site.
	const add = (kind, name, what = '', href = '') => items.push({ id: `${kind}:${name}`, kind, name, what, href });
	const config = JSON.parse(read('nix/config.json'));

	for (const s of config.settings) add('setting', s.key, s.help, `docs/settings/#setting-${s.key}`);
	for (const prefix of config.dynamic) add('setting', `${prefix}<name>`, '', 'docs/settings/');
	for (const r of config.rules) add('rule', r.key, r.help, 'docs/windows/#rules');
	for (const [state, what] of tableAfter(read('docs/windows.md'), '## Window states')) {
		add('state', state.toLowerCase(), what, 'docs/windows/#window-states');
	}
	for (const [field, , what] of tableAfter(read('docs/monitors.md'), '## Monitor settings')) {
		add('monitor', codes(field)[0], what, 'docs/monitors/#monitor-settings');
	}

	// shalec: each flag in the tables of a command, each usage line, and the styles of the Overview.
	const ipc = read('docs/ipc.md');
	const subjects = [...ipc.matchAll(/^### (`(\w+)` —.*)$/gm)];
	subjects.forEach((m, i) => {
		const section = ipc.slice(m.index, subjects[i + 1]?.index ?? ipc.indexOf('\n## ', m.index));
		const href = `docs/ipc/#${slugOf(m[1])}`;
		for (const [first, , what] of tableAfter(section, m[0])) {
			const names = codes(first);
			if (!names[0]?.startsWith('-')) continue;
			// `-f`, `--focus` name one flag twice; `-m`, `-w`, `-n` are three flags.
			for (const name of names.every((n) => /^-\w$/.test(n)) ? names : [names.at(-1)]) add('shalec', `${m[2]} ${name}`, what, href);
		}
		for (const [, rest, what] of section.matchAll(/^shalec \w+ ([^#\n]*?)\s*(?:#\s*(.*))?$/gm)) add('shalec', `${m[2]} ${rest}`, what, href);
		// Flags on the lines below a usage line: `    [--reverse]`.
		for (const [, flag] of section.matchAll(/^ +\[(--[\w-]+)/gm)) add('shalec', `${m[2]} ${flag}`, '', href);
		if (m[2] === 'overview') {
			for (const [style, what] of tableAfter(section, '| Style', 1)) add('shalec', `overview --style ${codes(style)[0]}`, what, href);
		}
	});
	add('shalec', 'watch', 'The full state, then each change, as JSON lines', 'docs/stream/#messages');
	add('shalec', 'watch --once', 'Only the full state', 'docs/stream/#messages');

	const calls = tableAfter(read('docs/configuration.md'), '## The calls');
	for (const [call, , what] of calls) add('lua', codes(call)[0], what, 'docs/configuration/#the-calls');
	const on = calls.find(([call]) => call === '`on`');
	for (const kind of codes(on[2]).filter((k) => /^[a-z_]+$/.test(k))) add('hook', kind, '', 'docs/lua/#hooks');
	for (const [, kind] of on[2].matchAll(/on\("(\w+)"/g)) add('hook', kind, '', 'docs/lua/#hooks');
	// The options in the tables of a call, as its row writes them: bind(..., {label="...", repeats=false}).
	for (const [call, form] of calls) {
		for (const [, key] of form.matchAll(/[{,]\s*(\w+)=/g)) {
			if (!['key', 'option'].includes(key)) add('lua', `${codes(call)[0]} ${key}`, '', 'docs/configuration/#the-calls');
		}
	}
	// What an animation() definition has: a table for each kind of change, and the fields of each table.
	const api = read('src/config/lua_api.c');
	for (const kind of codes(api.match(/names\[\] = \{("open"[^}]*)\}/)[1].replaceAll('"', '`'))) add('lua', `animation ${kind}`, '', 'docs/lua/#animations');
	for (const [, field] of api.matchAll(/KIND_FIELD\((\w+), KIND_/g)) add('lua', `animation ${field}`, '', 'docs/lua/#animations');

	for (const m of new Set([...read('docs/stream.md').matchAll(/"type":"(\w+)"/g)].map((m) => m[1]))) {
		add('stream', m, '', 'docs/stream/#messages');
	}
	const plugins = new Map(tableAfter(read('docs/lua.md'), '### Included plugins').map(([p, what]) => [codes(p)[0], what]));
	for (const p of readdirSync(join(root, 'contrib/plugins')).sort()) {
		add('plugin', p, plugins.get(p), 'docs/lua/#included-plugins');
		const href = new RegExp(`^### ${p}$`, 'm').test(read('docs/lua.md')) ? `docs/lua/#${p}` : 'docs/lua/#included-plugins';
		for (const [, option] of read(`contrib/plugins/${p}/init.lua`).matchAll(/\boptions\.(\w+)/g)) add('plugin', `${p} ${option}`, '', href);
	}
	for (const f of readdirSync(join(root, 'contrib/examples')).sort()) {
		const head = read(`contrib/examples/${f}`).match(/^-- (?!SPDX)(.+)$/m)?.[1] ?? '';
		add('example', f, head, `demos/examples/#${slugOf(f)}`);
	}

	// The programs, and the flags of shale from its help text.
	for (const m of read('src/main.c').matchAll(/^\s+"\s+(-\w)?,?\s*(--[\w-]+)?(?: <[^>]+>)?\s+(.+?)\\n"/gm)) {
		if (m[1] || m[2]) add('program', `shale ${m[2] ?? m[1]}`, m[3], 'demos/utilities/');
	}
	const programs = {
		shale: 'The compositor',
		shalec: 'The command line client: commands, queries and the event stream',
		'shale-session': 'Starts shale as a login session, with its environment and a log',
		'shale-doctor': 'Checks the parts of the session that shale does not start itself',
		'shale-keys': 'Prints the first keys, and how to create a config of your own',
	};
	for (const [p, what] of Object.entries(programs)) add('program', p, what, 'demos/utilities/');

	// The options of the Nix modules: the names one level below programs.shale.
	for (const file of ['nix/options.nix', 'nix/module.nix', 'nix/home-module.nix', 'nix/package-option.nix']) {
		const text = read(file);
		const start = text.indexOf('options.programs.shale = {');
		const block = start < 0 ? '' : text.slice(start, text.indexOf('\n  };', start) + 1);
		const names = [...block.matchAll(/^ {4}(\w+) =/gm), ...text.matchAll(/^\s*options\.programs\.shale\.(\w+) =/gm)];
		for (const [, name] of names) add('nix', `programs.shale.${name}`, '', 'docs/building/#the-configuration-in-nix');
	}
	// The options of the site module.
	const site = read('nix/site-module.nix');
	const siteBlock = site.slice(site.indexOf('options.services.shale-site = {'), site.indexOf('\n  };', site.indexOf('options.services.shale-site')));
	for (const [, name] of siteBlock.matchAll(/^ {4}(\w+) =/gm)) add('nix', `services.shale-site.${name}`, '', 'docs/building/#host-this-site');

	// The key bindings of the default config.
	for (const m of read('contrib/init.lua').matchAll(/^\s*bind\("([^"]+)"(?:\s*\.\.\s*(\w+))?.*?label = "([^"]+)"/gm)) {
		add('key', m[2] ? `${m[1]}<${m[2]}>` : m[1], m[2] ? `${m[3].trim()} (${m[2]})` : m[3], 'docs/keys/');
	}

	const seen = new Set();
	return items.filter((i) => !seen.has(i.id) && seen.add(i.id));
}

// item id -> pages that show it.
export function shown() {
	const dir = join(site, 'src/content/docs');
	const patterns = [];
	for (const f of readdirSync(dir, { recursive: true })) {
		if (!f.endsWith('.mdx')) continue;
		const page = f.replace(/(index)?\.mdx$/, '');
		// Without comments: a list in {/* */} or <!-- --> shows nothing.
		const text = readFileSync(join(dir, f), 'utf8').replace(/\{\/\*[\s\S]*?\*\/\}|<!--[\s\S]*?-->/g, '');
		for (const [, list] of text.matchAll(/shows=\{\[(.*?)\]\}/g)) {
			for (const [, p] of list.matchAll(/'([^']+)'/g)) patterns.push({ p, page });
		}
	}
	const ids = new Set(inventory().map((i) => i.id));
	for (const { p, page } of patterns) check(p, ids, page);
	const result = new Map([...ids].map((id) => [id, []]));
	for (const { p, page } of patterns) if (!result.get(p).includes(page)) result.get(p).push(page);
	return result;
}

const check = (id, ids, page) => {
	if (id.includes('*')) throw new Error(`shows on ${page}: ${id}: name each item, no *`);
	if (!ids.has(id)) throw new Error(`shows on ${page}: ${id} is no item (node coverage.mjs --list)`);
};

// The items of a shows list, in its order; an id that is no item is an error.
export function resolve(list) {
	const all = new Map(inventory().map((i) => [i.id, i]));
	for (const id of list) check(id, all, 'a page');
	return list.map((id) => all.get(id));
}

if (import.meta.main ?? process.argv[1] === import.meta.filename) {
	if (process.argv.includes('--list')) {
		for (const i of inventory()) console.log(i.id);
	} else {
		const missing = [...shown()].filter(([, pages]) => !pages.length).map(([id]) => id);
		console.log(missing.length ? `shown nowhere:\n${missing.join('\n')}` : 'every item is shown');
		process.exitCode = missing.length ? 1 : 0;
	}
}
