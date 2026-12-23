// SPDX-License-Identifier: BSD-2-Clause
/* The trees of core as shale_node, for the code that reads them. Only this file writes the links. A
 * node stays with its cell, and moves with its window when the window gets a new cell. */
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_node *shale_make_node(struct shale_server *server) {
	struct shale_node *n = shale_xcalloc(1, sizeof(*n));
	n->split_ratio = 0.5;
	n->split_type = TYPE_VERTICAL;
	n->id = ++server->next_node_id;
	return n;
}

void shale_tree_free_node(struct shale_server *server, struct shale_node *n) {
	if (n->subspace != NULL && n->subspace->focus == n) {
		n->subspace->focus = NULL;
	}
	shale_history_remove(server, n);
	shale_feedback_apply(&n->queued, SHALE_RECTS_DESTROY);
	free(n);
}

static void free_space(struct shale_server *server, struct shale_presel *presel) {
	if (presel->space != NULL) {
		shale_tree_free_node(server, presel->space);
		shale_tree_free_node(server, presel->split);
		presel->space = presel->split = NULL;
	}
}

static void end_preselection(struct shale_server *server, struct shale_node *n) {
	if (n->presel != NULL) {
		free_space(server, n->presel);
		shale_feedback_apply(&n->presel->feedback, SHALE_RECTS_DESTROY);
		free(n->presel);
		n->presel = NULL;
	}
}

/* A node without a parent and without children. */
static void put_node(struct shale_node *n, struct shale_subspace *d) {
	n->parent = n->first_child = n->second_child = NULL;
	if (n->subspace != d) {
		n->subspace = d;
		shale_events_mark_window(n->client);
	}
}

static struct shale_node *join(struct shale_node *split, struct shale_node *first,
			       struct shale_node *second) {
	split->first_child = first;
	split->second_child = second;
	first->parent = second->parent = split;
	return split;
}

/* The space shows as an empty cell, and beside it the cell that keeps it. In the overlay mode it
 * lies on the window and has no cell. */
static struct shale_node *put_space(struct shale_server *server, struct shale_subspace *d,
				    struct shale_node *n, const struct shale_core_node *cell) {
	if (n->presel == NULL) {
		n->presel = shale_xcalloc(1, sizeof(*n->presel));
	}
	struct shale_presel *presel = n->presel;
	if (shale_core_subspace_find(&server->model, d->core_subspace)->settings.preselect_covers) {
		free_space(server, presel);
		return n;
	}
	if (presel->space == NULL) {
		presel->space = shale_make_node(server);
		presel->split = shale_make_node(server);
		presel->space->space_of = n;
		presel->space->core_node = presel->split->core_node = cell->id;
	}
	put_node(presel->space, d);
	put_node(presel->split, d);
	enum shale_direction side = cell->preselect_direction;
	bool stacked = side == SHALE_NORTH || side == SHALE_SOUTH;
	bool first = side == SHALE_NORTH || side == SHALE_WEST;
	presel->split->split_type = stacked ? TYPE_HORIZONTAL : TYPE_VERTICAL;
	presel->split->split_ratio = cell->preselect_ratio;
	presel->split->rectangle = shale_placement_node_box(server, cell->id);
	return first ? join(presel->split, presel->space, n)
		     : join(presel->split, n, presel->space);
}

/* A window that floats or is fullscreen keeps its cell in core, but does not show in the tree. */
static bool shows(const struct shale_model *model, const struct shale_core_node *cell) {
	const struct shale_window *window = shale_window_find(model, cell->window);
	return window == NULL || (window->mode != SHALE_WINDOW_FLOATING && window->fullscreen == 0);
}

static struct shale_node *link_tree(struct shale_server *server, struct shale_subspace *d,
				    shale_id id) {
	const struct shale_core_node *cell = shale_core_node_find(&server->model, id);
	if (cell == NULL) {
		return NULL;
	}
	struct shale_node *n = server->nodes[shale_id_row(id)];
	if (cell->child[0] == 0) {
		bool shown = shows(&server->model, cell);
		put_node(n, shown ? d : NULL);
		if (shown && cell->preselected) {
			return put_space(server, d, n, cell);
		}
		end_preselection(server, n);
		return shown ? n : NULL;
	}
	struct shale_node *first = link_tree(server, d, cell->child[0]);
	struct shale_node *second = link_tree(server, d, cell->child[1]);
	if (first == NULL || second == NULL) {
		put_node(n, NULL);
		return first != NULL ? first : second;
	}
	put_node(n, d);
	n->split_type = cell->stacked ? TYPE_HORIZONTAL : TYPE_VERTICAL;
	n->split_ratio = cell->ratio;
	n->rectangle = shale_placement_node_box(server, id);
	return join(n, first, second);
}

static void drop_dead_nodes(struct shale_server *server) {
	for (uint32_t row = 0; row < server->node_count; row++) {
		struct shale_node *n = server->nodes[row];
		if (n == NULL || shale_core_node_find(&server->model, n->core_node) != NULL) {
			continue;
		}
		server->nodes[row] = NULL;
		end_preselection(server, n);
		n->core_node = 0;
		if (n->client == NULL) {
			shale_tree_free_node(server, n);
		}
	}
}

static void fill_node(struct shale_server *server, const struct shale_core_node *cell) {
	struct shale_node **n = &server->nodes[shale_id_row(cell->id)];
	struct shale_toplevel *toplevel = shale_placement_window(server, cell->window);
	if (*n == NULL) {
		bool moves =
		    toplevel != NULL && toplevel->node != NULL && toplevel->node->core_node == 0;
		*n = moves ? toplevel->node : shale_make_node(server);
		(*n)->core_node = cell->id;
	}
	(*n)->accepts_next_client = cell->waits;
	if ((*n)->client != toplevel) {
		(*n)->client = toplevel;
		shale_events_mark_window(toplevel);
	}
	if (toplevel != NULL) {
		toplevel->node = *n;
	}
}

void shale_tree_sync(struct shale_server *server) {
	const struct shale_model *model = &server->model;
	drop_dead_nodes(server);
	if (server->node_count < model->nodes.count) {
		server->nodes = (struct shale_node **)shale_xrealloc(
		    (void *)server->nodes, model->nodes.count * sizeof(*server->nodes));
		memset((void *)(server->nodes + server->node_count), 0,
		       (model->nodes.count - server->node_count) * sizeof(*server->nodes));
		server->node_count = model->nodes.count;
	}
	shale_for_each(struct shale_core_node, cell, &model->nodes) {
		fill_node(server, cell);
	}
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		const struct shale_core_subspace *core_subspace =
		    shale_core_subspace_find(model, d->core_subspace);
		if (core_subspace == NULL) {
			d->root = d->focus = NULL;
			continue;
		}
		d->root = link_tree(server, d, core_subspace->root);
		d->layout = core_subspace->layout == SHALE_LAYOUT_MONOCLE ? SUBSPACE_MONOCLE
									  : SUBSPACE_TILED;
		shale_id cell = shale_core_subspace_find_cell(model, d->core_subspace);
		struct shale_node *focus = cell != 0 ? server->nodes[shale_id_row(cell)] : NULL;
		if (focus == NULL || d->focus == NULL || d->focus->space_of != focus) {
			d->focus = focus;
		}
	}
}

/* At the end of shale, when the scene and the clients are gone. */
void shale_tree_finish(struct shale_server *server) {
	for (uint32_t row = 0; row < server->node_count; row++) {
		struct shale_node *n = server->nodes[row];
		if (n != NULL && n->presel != NULL) {
			free(n->presel->space);
			free(n->presel->split);
			free(n->presel);
		}
		free(n);
	}
	free((void *)server->nodes);
	server->nodes = NULL;
	server->node_count = 0;
}

static struct shale_node *same_tree(struct shale_server *server, const struct shale_subspace *d,
				    shale_id id, bool *same) {
	const struct shale_core_node *cell = shale_core_node_find(&server->model, id);
	if (cell == NULL) {
		return NULL;
	}
	struct shale_node *n = server->nodes[shale_id_row(id)];
	*same = *same && n != NULL && n->core_node == id;
	if (!*same) {
		return NULL;
	}
	if (cell->child[0] == 0) {
		const struct shale_toplevel *toplevel =
		    shale_placement_window(server, cell->window);
		*same = n->client == toplevel && n->accepts_next_client == cell->waits;
		if (!shows(&server->model, cell)) {
			return NULL;
		}
		*same = *same && n->subspace == d && (n->presel != NULL) == cell->preselected;
		return *same && n->presel != NULL && n->presel->space != NULL ? n->presel->split
									      : n;
	}
	struct shale_node *first = same_tree(server, d, cell->child[0], same);
	struct shale_node *second = same_tree(server, d, cell->child[1], same);
	if (!*same || first == NULL || second == NULL) {
		return first != NULL ? first : second;
	}
	*same = n->first_child == first && n->second_child == second &&
		n->split_ratio == cell->ratio &&
		(n->split_type == TYPE_HORIZONTAL) == cell->stacked;
	return n;
}

bool shale_tree_is_synced(struct shale_server *server, const struct shale_subspace *d) {
	const struct shale_core_subspace *core_subspace =
	    shale_core_subspace_find(&server->model, d->core_subspace);
	bool same = core_subspace != NULL;
	const struct shale_node *root = same_tree(server, d, same ? core_subspace->root : 0, &same);
	return same && root == d->root;
}
