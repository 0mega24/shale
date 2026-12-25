// SPDX-License-Identifier: BSD-2-Clause
// Lists the clips and stills that the pages name and that are missing: in a folder, or by default on the branch media.
// Usage: node site/clips.mjs [dir]. Exits 1 when one is missing.
import { execFileSync } from 'node:child_process';
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';

const pages = join(import.meta.dirname, 'src/content/docs');
const named = new Set();
for (const f of readdirSync(pages, { recursive: true })) {
	if (!f.endsWith('.mdx')) continue;
	for (const [tag] of readFileSync(join(pages, f), 'utf8').matchAll(/<Clip\b[^>]*>/g)) {
		const src = tag.match(/src="([^"]+)"/)[1];
		named.add(src);
		if (!/still=\{false\}/.test(tag)) named.add(src.replace(/\.mp4$/, '.jpg').replace(/\.webp$/, '-still.jpg'));
	}
}
const dir = process.argv[2];
const there = dir
	? (name) => existsSync(join(dir, name))
	: ((list) => (name) => list.has(name))(
			new Set(execFileSync('git', ['ls-tree', '--name-only', 'origin/media'], { encoding: 'utf8' }).split('\n')),
		);
const missing = [...named].filter((name) => !there(name)).sort();
console.log(missing.length ? missing.join('\n') : `all ${named.size} files are there`);
process.exitCode = missing.length ? 1 : 0;
