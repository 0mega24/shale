// @ts-check
// SPDX-License-Identifier: BSD-2-Clause
// The shale site. The pages under docs/ come from the repo's docs through sync.mjs; the start page, the demos and the
// comparison are in src/content/docs. The sidebar order is here. SITE_URL and SITE_BASE say where it is served (default.nix).
import { defineConfig, passthroughImageService } from 'astro/config';
import starlight from '@astrojs/starlight';
import { themes } from './src/code-themes.mjs';
import { shortTables } from './src/plugins/short-tables.mjs';
import { satteri } from '@astrojs/markdown-satteri';

const docs = (...items) => items.map(([label, slug]) => ({ label, slug: slug ? `docs/${slug}` : 'docs' }));

export default defineConfig({
	// An empty value, as from a workflow step that did not run, means none.
	site: process.env.SITE_URL || undefined,
	base: process.env.SITE_BASE || '/',
	trailingSlash: 'always',
	// No typographic quotes or dashes: "--" stays as in the docs, and so do the heading ids that GitHub makes from it.
	markdown: { smartypants: false, processor: satteri({ hastPlugins: [shortTables], features: { smartPunctuation: false } }) },
	// The site has no images to optimise, and sharp cannot be fetched in the Nix build.
	image: { service: passthroughImageService() },
	integrations: [
		starlight({
			title: 'shale',
			description: 'A tiling Wayland compositor for Linux, with a Lua config and its own effects.',
			favicon: '/favicon.svg',
			social: [{ icon: 'github', label: 'GitHub', href: 'https://github.com/0mega24/shale' }],
			lastUpdated: false,
			customCss: ['./src/generated/palette.css', './src/styles/theme.css'],
			components: { Hero: './src/components/Hero.astro' },
			expressiveCode: { themes, styleOverrides: { borderRadius: '0.5rem', frames: { frameBoxShadowCssValue: 'none' } } },
			pagination: true,
			sidebar: [
				{
					label: 'Start',
					items: [
						...docs(['Install', 'building'], ['First steps', 'first-steps'], ['Keys', 'keys']),
						{ label: 'Compared with others', slug: 'compare' },
					],
				},
				{ label: 'Demos', items: [{ autogenerate: { directory: 'demos' } }] },
				{
					label: 'Configure',
					items: docs(
						['Configuration', 'configuration'],
						['Settings', 'settings'],
						['Monitors and workspaces', 'monitors'],
						['Windows and layouts', 'windows'],
						['Lua', 'lua'],
						['Colors', 'colors'],
						['Session setup', 'session-integration'],
					),
				},
				{
					label: 'Script it',
					items: docs(['IPC', 'ipc'], ['Event stream', 'stream'], ['Wayland protocols', 'wayland-protocols']),
				},
				{
					label: 'Help',
					items: docs(
						['Known issues', 'known-issues'],
						['Changelog', 'changelog'],
						['Removed features', 'removed'],
						['All pages', ''],
					),
				},
				{
					label: 'Contribute',
					collapsed: true,
					items: docs(
						['Contributing', 'contributing'],
						['Style guide', 'style_guide'],
						['Code review', 'review'],
						['Architecture', 'architecture'],
						['Testing', 'testing'],
						['Performance', 'performance'],
						['Roadmap', 'roadmap'],
						['Release checklist', 'release-checklist'],
						['Security', 'security'],
					),
				},
			],
		}),
	],
});
