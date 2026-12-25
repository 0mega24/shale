// SPDX-License-Identifier: BSD-2-Clause
// Runs after `astro build`: each internal href, src, data-src, poster and srcset of the built pages must start with the
// base (SITE_BASE, as a host under a path serves it) and lead to a file of dist/, and a #fragment to an id of that page.
// A link to SITE_URL itself, such as the canonical one, counts as internal.
// The clips under media/ are only checked for the base: a server can serve them from elsewhere (nix/site-module.nix).
import { readFileSync, existsSync, readdirSync } from 'node:fs';
import { join } from 'node:path';

const base = (process.env.SITE_BASE || '/').replace(/\/?$/, '/');
const site = process.env.SITE_URL ? new URL(process.env.SITE_URL).origin : null;
const files = readdirSync('dist', { recursive: true }).filter((f) => f.endsWith('.html'));
if (!files.length) {
	console.error('links: dist/ has no page');
	process.exit(1);
}
const ids = new Map();
const idsOf = (file) => {
	if (!ids.has(file)) ids.set(file, new Set([...readFileSync(file, 'utf8').matchAll(/\sid="([^"]+)"/g)].map((m) => m[1])));
	return ids.get(file);
};
let bad = 0;
let n = 0;
const fail = (page, url, why) => {
	bad++;
	console.error(`${page}: ${url} ${why}`);
};

for (const page of files) {
	const html = readFileSync(join('dist', page), 'utf8');
	// The URL that the host serves this page at.
	const pageUrl = new URL(base + page.replace(/(^|\/)index\.html$/, '$1'), 'http://site');
	const urls = [...html.matchAll(/\s(?:href|src|data-src|poster)="([^"]*)"/g)].map((m) => m[1]);
	for (const [, set] of html.matchAll(/\ssrcset="([^"]*)"/g)) urls.push(...set.split(',').map((s) => s.trim().split(/\s+/)[0]));
	for (const raw of urls) {
		let url = raw.replaceAll('&amp;', '&');
		if (site && url.startsWith(site + '/')) url = url.slice(site.length);
		if (/^([a-z][a-z0-9+.-]*:|\/\/)/i.test(url) || url === '') continue;
		n++;
		if (url.startsWith('/') && !url.startsWith(base)) {
			fail(page, url, `does not start with the base ${base}`);
			continue;
		}
		const target = new URL(url, pageUrl);
		if (!target.pathname.startsWith(base)) {
			fail(page, url, `leaves the base ${base}`);
			continue;
		}
		const path = decodeURIComponent(target.pathname.slice(base.length));
		if (path.startsWith('media/')) continue;
		let file = join('dist', path === '' || path.endsWith('/') ? path + 'index.html' : path);
		// 404/ is 404.html, as Astro writes it.
		if (!existsSync(file) && path.endsWith('/') && existsSync(join('dist', path.slice(0, -1) + '.html'))) file = join('dist', path.slice(0, -1) + '.html');
		if (!existsSync(file)) {
			fail(page, url, 'has no file');
			continue;
		}
		const hash = decodeURIComponent(target.hash.slice(1));
		if (hash && file.endsWith('.html') && !idsOf(file).has(hash)) fail(page, url, `has no id ${hash}`);
	}
}
if (bad) {
	console.error(`links: ${bad} of ${n} internal links are wrong for the base ${base}`);
	process.exit(1);
}
console.log(`links ok: ${n} internal links in ${files.length} pages, base ${base}`);
