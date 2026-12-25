// SPDX-License-Identifier: BSD-2-Clause
// The code colors, from the palette of docs/colors.md (src/generated/palette.json, written by palette.mjs): teal keywords,
// coral strings, gold numbers, green constants and names. The frame colors are values here too: Expressive Code
// resolves them, so CSS variables do not work.
import { readFileSync } from 'node:fs';
import { ExpressiveCodeTheme } from '@astrojs/starlight/expressive-code';

const palette = JSON.parse(readFileSync(new URL('./generated/palette.json', import.meta.url), 'utf8'));

const theme = (type) => {
	const c = Object.fromEntries(Object.entries(palette).map(([name, modes]) => [name, modes[type]]));
	return new ExpressiveCodeTheme({
		name: `shale-${type}`,
		type,
		colors: {
			'editor.background': c.panel,
			'editor.foreground': c.text,
			'titleBar.activeBackground': c.page,
			'titleBar.activeForeground': c.text,
			'titleBar.border': c.line,
			'editorGroupHeader.tabsBackground': c.page,
			'editorGroupHeader.tabsBorder': c.line,
			'tab.activeBackground': c.panel,
			'tab.activeForeground': c.text,
			'tab.activeBorder': c.panel,
			'tab.activeBorderTop': c.coral,
		},
		tokenColors: [
			{ scope: ['comment', 'punctuation.definition.comment'], settings: { foreground: c.muted, fontStyle: 'italic' } },
			{ scope: ['keyword', 'storage', 'keyword.operator.word', 'entity.name.function', 'support.function', 'meta.function-call'], settings: { foreground: c.teal } },
			{ scope: ['string', 'markup.inline.raw'], settings: { foreground: c.coral } },
			{ scope: ['constant.numeric'], settings: { foreground: c.gold } },
			{
				scope: ['constant', 'support.constant', 'variable.language', 'support.type.property-name', 'meta.object-literal.key', 'variable.other.property'],
				settings: { foreground: c.green },
			},
		],
	});
};

export const themes = [theme('dark'), theme('light')];
