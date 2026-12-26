// SPDX-License-Identifier: BSD-2-Clause
// Lists the clips and stills that the pages name and that are missing: in a folder, or by default on the branch media. A
// clip NAME needs NAME-web.av1.mp4, NAME-web.mp4 and NAME-still.jpg; a picture (the attribute still) only NAME-still.jpg.
// An empty file counts as missing.
// Usage: node site/clips.mjs [dir]. Exits 1 when one is missing. With --sizes DIR: the MB of the media of each page.
import { execFileSync } from 'node:child_process';
import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { join } from 'node:path';

// The pages, and the components that name a clip themselves, such as the start page's Hero.
const src = join(import.meta.dirname, 'src');
const named = new Set();
const pageFiles = new Map();
for (const f of readdirSync(src, { recursive: true })) {
	if (!/^(content\/docs\/.*\.mdx|components\/.*\.astro)$/.test(f)) continue;
	for (const [tag] of readFileSync(join(src, f), 'utf8').matchAll(/<Clip\b[^>]*>/g)) {
		// A literal name only: DemoCards has the tag in a regular expression.
		const name = tag.match(/name="([\w.-]+)"/)?.[1];
		if (!name) continue;
		// The attribute still, not the word in an alt text: quoted strings are left out of the test.
		const bare = tag.replace(/"(?:[^"\\]|\\.)*"/g, '""');
		const files = [`${name}-still.jpg`, ...(/\sstill(?=[\s/>])/.test(bare) ? [] : [`${name}-web.av1.mp4`, `${name}-web.mp4`])];
		for (const file of files) named.add(file);
		pageFiles.set(f, [...(pageFiles.get(f) ?? []), ...files]);
	}
}
if (process.argv[2] === '--sizes') {
	const mb = (files) =>
		(files.reduce((sum, f) => sum + (existsSync(join(process.argv[3], f)) ? statSync(join(process.argv[3], f)).size : 0), 0) / 1e6).toFixed(1);
	console.log('page | stills MB | AV1 MB | H.264 MB | files missing');
	for (const [page, files] of [...pageFiles].sort()) {
		const missing = files.filter((f) => !existsSync(join(process.argv[3], f))).length;
		console.log(`${page} | ${mb(files.filter((f) => f.endsWith('.jpg')))} | ${mb(files.filter((f) => f.endsWith('.av1.mp4')))} | ${mb(files.filter((f) => /-web\.mp4$/.test(f)))} | ${missing}`);
	}
	process.exit(0);
}
const dir = process.argv[2];
const there = dir
	? (name) => existsSync(join(dir, name)) && statSync(join(dir, name)).size > 0
	: ((list) => (name) => list.has(name))(
			new Set(execFileSync('git', ['ls-tree', '--name-only', 'origin/media'], { encoding: 'utf8' }).split('\n')),
		);
const missing = [...named].filter((name) => !there(name)).sort();
console.log(missing.length ? missing.join('\n') : `all ${named.size} files are there`);
process.exitCode = missing.length ? 1 : 0;
