// SPDX-License-Identifier: BSD-2-Clause
// The site's colors from the palette table of docs/colors.md, the only place with their values: the CSS variables
// (--shale-NAME, dark and light), the colors of the code theme and the icon. It fails when a name is missing or a text
// color has less than 4.5:1 on the page or a panel. sync.mjs runs it; `node palette.mjs` alone checks and writes too.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const site = import.meta.dirname;
export const NAMES = ['page', 'deep', 'panel', 'line', 'text', 'muted', 'teal', 'coral', 'gold', 'green'];
const TEXT = ['text', 'muted', 'teal', 'coral', 'gold', 'green'];

// name -> { dark, light } from the rows | `name` | `#dark` | `#light` | use | of the section "The palette".
export function read() {
	const md = readFileSync(join(site, '../docs/colors.md'), 'utf8');
	const section = md.split(/^## /m).find((s) => s.startsWith('The palette\n'));
	if (!section) throw new Error('docs/colors.md: no section "The palette"');
	const colors = {};
	for (const [, name, dark, light] of section.matchAll(/^\| `(\w+)` \| `(#[0-9a-f]{6})` \| `(#[0-9a-f]{6})` \|/gim))
		colors[name] = { dark: dark.toLowerCase(), light: light.toLowerCase() };
	const missing = NAMES.filter((n) => !colors[n]);
	if (missing.length) throw new Error(`docs/colors.md: the palette has no ${missing.join(', ')}`);
	return colors;
}

// WCAG 2 contrast of two #rrggbb colors.
export function contrast(a, b) {
	const lum = (hex) => {
		const [r, g, bl] = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255).map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
		return 0.2126 * r + 0.7152 * g + 0.0722 * bl;
	};
	const [hi, lo] = [lum(a), lum(b)].sort((x, y) => y - x);
	return (hi + 0.05) / (lo + 0.05);
}

// Each text color on page and panel, and the page color on coral (the main button), in both modes.
export function low(colors) {
	const pairs = [...TEXT.flatMap((t) => ['page', 'panel'].map((bg) => [t, bg])), ['page', 'coral']];
	return ['dark', 'light'].flatMap((mode) =>
		pairs
			.map(([fg, bg]) => ({ mode, fg, bg, ratio: contrast(colors[fg][mode], colors[bg][mode]) }))
			.filter((p) => p.ratio < 4.5),
	);
}

export function write() {
	const colors = read();
	const bad = low(colors);
	if (bad.length)
		throw new Error(`docs/colors.md: under 4.5:1: ${bad.map((p) => `${p.fg} on ${p.bg} (${p.mode}) ${p.ratio.toFixed(2)}`).join(', ')}`);
	const vars = (mode) => NAMES.map((n) => `\t--shale-${n}: ${colors[n][mode]};`).join('\n');
	for (const dir of ['src/generated', 'public']) mkdirSync(join(site, dir), { recursive: true });
	writeFileSync(
		join(site, 'src/generated/palette.css'),
		`/* Written by site/palette.mjs from docs/colors.md. */\n:root,\n:root[data-theme='dark'] {\n${vars('dark')}\n}\n:root[data-theme='light'] {\n${vars('light')}\n}\n`,
	);
	writeFileSync(join(site, 'src/generated/palette.json'), `${JSON.stringify(colors, null, '\t')}\n`);
	const { teal, coral } = colors;
	writeFileSync(
		join(site, 'public/favicon.svg'),
		`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><style>rect{fill:${teal.light}}.c{fill:${coral.light}}@media (prefers-color-scheme:dark){rect{fill:${teal.dark}}.c{fill:${coral.dark}}}</style><rect x="2" y="4" width="15" height="24" rx="2"/><rect x="19" y="4" width="11" height="11" rx="2"/><rect class="c" x="19" y="17" width="11" height="11" rx="2"/></svg>\n`,
	);
	return colors;
}

if (process.argv[1] === import.meta.filename) {
	write();
	console.log('palette written from docs/colors.md');
}
