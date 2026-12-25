// SPDX-License-Identifier: BSD-2-Clause
// Copies the docs into Starlight's content folder, under docs/. The repo's .md files stay the one source: this adds the
// front matter (the title, from the first "# " line) and rewrites links. A link to another page becomes a site link, a link
// to any other file of the repo a link to it on GitHub. A link to nothing, or to a heading that does not exist, fails the
// build. Usage: node sync.mjs, from the site folder.
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { dirname, join, posix, relative } from 'node:path';

const root = join(import.meta.dirname, '..');
const out = join(import.meta.dirname, 'src/content/docs/docs');
const github = 'https://github.com/0mega24/shale';

// Source file (from the repo root) -> page slug.
const pages = new Map([
	['CHANGELOG.md', 'docs/changelog'],
	['CONTRIBUTING.md', 'docs/contributing'],
	['SECURITY.md', 'docs/security'],
]);
for (const f of readdirSync(join(root, 'docs')).sort()) {
	if (f.endsWith('.md')) pages.set(`docs/${f}`, f === 'README.md' ? 'docs' : `docs/${f.slice(0, -3).toLowerCase()}`);
}

// Fenced code is left alone: its "](" and "#" are not links and headings.
const FENCE = /^(```|~~~)[^\n]*\n[\s\S]*?^\1[ \t]*$/gm;
const outsideCode = (text, edit) => {
	let result = '';
	let last = 0;
	for (const m of text.matchAll(FENCE)) {
		result += edit(text.slice(last, m.index)) + m[0];
		last = m.index + m[0].length;
	}
	return result + edit(text.slice(last));
};

// Heading ids as GitHub makes them, the same rule as scripts/check-docs.py, with -1, -2 for repeats (github-slugger,
// which Starlight uses too).
const slugOf = (heading) =>
	heading
		.replace(/\[([^\]]*)\]\([^)]*\)/g, '$1')
		.toLowerCase()
		.replace(/[^\p{L}\p{M}\p{N}_\- ]/gu, '')
		.replace(/ /g, '-');
const parse = (src) => {
	const text = readFileSync(join(root, src), 'utf8');
	const title = text.match(/^# (.+)\n/m);
	if (!title) throw new Error(`${src}: no "# title" line`);
	const body = text.slice(title.index + title[0].length);
	// GitHub counts the title, Starlight does not: a heading with the title's id would get another id on each.
	const seen = new Map([[slugOf(title[1]), 1]]);
	const anchors = new Set();
	outsideCode(body, (part) => {
		for (const [, h] of part.matchAll(/^#{2,6} +(.+?)[ #]*$/gm)) {
			const base = slugOf(h);
			const n = seen.get(base) ?? 0;
			if (n && base === slugOf(title[1])) throw new Error(`${src}: heading "${h}" has the id of the title`);
			anchors.add(n ? `${base}-${n}` : base);
			seen.set(base, n + 1);
		}
		return part;
	});
	return { title: title[1], body, anchors };
};
const parsed = new Map([...pages.keys()].map((src) => [src, parse(src)]));

const link = (from, target) => {
	if (/^[a-z][\w+.-]*:/i.test(target)) return target;
	const [path, hash] = target.split('#');
	const file = path ? posix.normalize(posix.join(posix.dirname(from), path)) : from;
	const page = parsed.get(file);
	if (page) {
		if (hash && !page.anchors.has(hash)) throw new Error(`${from}: link to ${target}, which has no such heading`);
		if (file === from) return `#${hash}`;
		const rel = posix.relative(pages.get(from), pages.get(file)) || '.';
		return `${rel}/${hash ? `#${hash}` : ''}`;
	}
	if (file.startsWith('..') || !existsSync(join(root, file))) throw new Error(`${from}: link to ${target}, which does not exist`);
	const kind = statSync(join(root, file)).isDirectory() ? 'tree' : 'blob';
	return `${github}/${kind}/main/${file}${hash ? `#${hash}` : ''}`;
};

rmSync(out, { recursive: true, force: true });
for (const [src, slug] of pages) {
	const { title, body } = parsed.get(src);
	const text = outsideCode(body, (part) =>
		part.replace(/\]\(([^)\s]+)\)/g, (_, target) => `](${link(src, target)})`),
	);
	const file = join(out, `${slug.replace(/^docs\/?/, '') || 'index'}.md`);
	mkdirSync(dirname(file), { recursive: true });
	writeFileSync(file, `---\ntitle: ${JSON.stringify(title)}\n---\n\n${text.trimStart()}`);
}
console.log(`synced ${pages.size} pages to ${relative(root, out)}`);
