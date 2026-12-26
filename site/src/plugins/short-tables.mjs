// SPDX-License-Identifier: BSD-2-Clause
// A Sätteri hast plugin: gives each table head, and each cell of a table's first column, of at most 32 characters the class
// short, so theme.css keeps it on one line where there is room. A longer cell wraps as before.
export const MAX = 32;
const short = (node, ctx) => {
	if (ctx.textContent(node).trim().length > MAX) return;
	const cls = node.properties?.className ?? [];
	ctx.setProperty(node, 'className', [...(Array.isArray(cls) ? cls : [cls]), 'short']);
};

export const shortTables = {
	name: 'short-tables',
	element: [
		{ filter: ['th'], visit: short },
		{
			filter: ['td'],
			visit(td, ctx) {
				if (ctx.parent(td).children.findIndex((c) => c.type === 'element') === ctx.indexOf(td)) short(td, ctx);
			},
		},
	],
};
