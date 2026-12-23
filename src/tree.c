// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
#include "shale.h"

bool shale_is_leaf(struct shale_node *n) {
	return n != NULL && n->first_child == NULL && n->second_child == NULL;
}

bool shale_is_first_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->first_child == n;
}

static bool shale_is_second_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->second_child == n;
}

void scene_rect_color_apply_opacity(float color[4], double opacity) {
	if (opacity < 0.0) {
		opacity = 0.0;
	} else if (opacity > 1.0) {
		opacity = 1.0;
	}
	float o = (float)opacity;
	color[0] *= o;
	color[1] *= o;
	color[2] *= o;
	color[3] *= o;
}

double desktop_effective_opacity(struct shale_server *server, struct shale_desktop *d) {
	if (server == NULL ||
	    !shale_config_get_bool_for_desktop(server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	double opacity = shale_config_get_double_for_desktop(server, d, "opacity.default", 1.0);
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

static int min_axis_size(struct shale_server *server, struct shale_desktop *d, int basis,
			 const char *pixel_key, int pixel_fallback, const char *ratio_key,
			 double ratio_fallback) {
	int px = shale_config_get_int_for_desktop(server, d, pixel_key, pixel_fallback);
	double ratio = shale_config_get_double_for_desktop(server, d, ratio_key, ratio_fallback);
	if (ratio < 0) {
		ratio = 0;
	} else if (ratio > 0.5) {
		ratio = 0.5;
	}
	double exact = basis * ratio;
	int pct = (int)exact;
	if ((double)pct < exact) {
		pct++;
	}
	return max_int(px, pct);
}

int min_layout_width(struct shale_server *server, struct shale_desktop *d) {
	struct wlr_box basis = shale_desktop_layout_rect(d);
	return min_axis_size(server, d, basis.width, "layout.min_window_width", 80,
			     "layout.min_window_width_ratio", 0.10);
}

int min_layout_height(struct shale_server *server, struct shale_desktop *d) {
	struct wlr_box basis = shale_desktop_layout_rect(d);
	return min_axis_size(server, d, basis.height, "layout.min_window_height", 60,
			     "layout.min_window_height_ratio", 0.10);
}

/* The tile of the leaf. A pseudo-tiled window does not fill it. */
static struct wlr_box cell_of(struct shale_server *server, struct shale_desktop *d,
			      const struct shale_node *n) {
	return n->client != NULL && n->client->state == NODE_PSEUDO_TILED
		   ? shale_layout_box_of(server, d, n)
		   : n->rectangle;
}

static bool node_has_split_room(struct shale_server *server, struct shale_desktop *d,
				enum shale_split_type split_type, struct shale_node *n, int count) {
	if (n == NULL || !shale_is_leaf(n) || count < 2) {
		return false;
	}
	struct wlr_box cell = cell_of(server, d, n);
	if (split_type == TYPE_VERTICAL) {
		return cell.width >= min_layout_width(server, d) * count;
	}
	return cell.height >= min_layout_height(server, d) * count;
}

struct shale_node *shale_brother_tree(struct shale_node *n) {
	if (n == NULL || n->parent == NULL) {
		return NULL;
	}
	if (shale_is_first_child(n)) {
		return n->parent->second_child;
	} else {
		return n->parent->first_child;
	}
}

bool shale_node_has_space(struct shale_node *n) {
	if (shale_is_leaf(n)) {
		return n->place_of == NULL || (n->place_of->client->state == NODE_FULLSCREEN &&
					       n->place_of->client->fullscreen_from_tiled);
	}
	return shale_node_has_space(n->first_child) || shale_node_has_space(n->second_child);
}

struct shale_node *shale_node_outer(struct shale_node *n) {
	while (n->parent != NULL && !shale_node_has_space(shale_brother_tree(n))) {
		n = n->parent;
	}
	return n;
}

struct shale_node *shale_first_extrema(struct shale_node *n) {
	if (n == NULL || n->place_of != NULL) {
		return NULL;
	} else if (n->first_child == NULL) {
		return n;
	}
	struct shale_node *leaf = shale_first_extrema(n->first_child);
	return leaf != NULL ? leaf : shale_first_extrema(n->second_child);
}

struct shale_node *shale_second_extrema(struct shale_node *n) {
	if (n == NULL || n->place_of != NULL) {
		return NULL;
	} else if (n->second_child == NULL) {
		return n;
	}
	struct shale_node *leaf = shale_second_extrema(n->second_child);
	return leaf != NULL ? leaf : shale_second_extrema(n->first_child);
}

struct shale_node *shale_next_leaf(struct shale_node *n, const struct shale_node *r) {
	for (; n != NULL && n != r; n = n->parent) {
		struct shale_node *leaf =
		    shale_is_first_child(n) ? shale_first_extrema(n->parent->second_child) : NULL;
		if (leaf != NULL) {
			return leaf;
		}
	}
	return NULL;
}

struct shale_node *shale_prev_leaf(struct shale_node *n, const struct shale_node *r) {
	for (; n != NULL && n != r; n = n->parent) {
		struct shale_node *leaf =
		    shale_is_second_child(n) ? shale_second_extrema(n->parent->first_child) : NULL;
		if (leaf != NULL) {
			return leaf;
		}
	}
	return NULL;
}

void shale_rotate_tree(struct shale_node *n, int deg) {
	if (n == NULL || shale_is_leaf(n) || deg == 0) {
		return;
	}

	if ((deg == 90 && n->split_type == TYPE_HORIZONTAL) ||
	    (deg == 270 && n->split_type == TYPE_VERTICAL) || deg == 180) {
		struct shale_node *tmp = n->first_child;
		n->first_child = n->second_child;
		n->second_child = tmp;
		n->split_ratio = 1.0 - n->split_ratio;
	}

	if (deg != 180) {
		if (n->split_type == TYPE_HORIZONTAL) {
			n->split_type = TYPE_VERTICAL;
		} else {
			n->split_type = TYPE_HORIZONTAL;
		}
	}

	shale_rotate_tree(n->first_child, deg);
	shale_rotate_tree(n->second_child, deg);
}

void shale_flip_tree(struct shale_node *n, enum shale_flip flp) {
	if (n == NULL || shale_is_leaf(n)) {
		return;
	}

	if ((flp == FLIP_HORIZONTAL && n->split_type == TYPE_HORIZONTAL) ||
	    (flp == FLIP_VERTICAL && n->split_type == TYPE_VERTICAL)) {
		struct shale_node *tmp = n->first_child;
		n->first_child = n->second_child;
		n->second_child = tmp;
		n->split_ratio = 1.0 - n->split_ratio;
	}

	shale_flip_tree(n->first_child, flp);
	shale_flip_tree(n->second_child, flp);
}

void shale_equalize_tree(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	n->split_ratio = 0.5;
	shale_equalize_tree(n->first_child);
	shale_equalize_tree(n->second_child);
}

int shale_balance_tree(struct shale_node *n) {
	if (n == NULL) {
		return 0;
	} else if (shale_is_leaf(n)) {
		return shale_node_has_space(n) ? 1 : 0;
	} else {
		int b1 = shale_balance_tree(n->first_child);
		int b2 = shale_balance_tree(n->second_child);
		int b = b1 + b2;
		if (b1 > 0 && b2 > 0) {
			n->split_ratio = (double)b1 / b;
		}
		return b;
	}
}

/* The windows of two leaves change places. */
static void swap_windows(struct shale_node *a, struct shale_node *b) {
	struct shale_toplevel *client = a->client;
	a->client = b->client;
	b->client = client;
	shale_events_mark_window(a->client);
	shale_events_mark_window(b->client);
	if (a->client != NULL) {
		a->client->node = a;
	}
	if (b->client != NULL) {
		b->client->node = b;
	}
}

void shale_circulate_leaves(struct shale_desktop *d, enum shale_circulate_dir dir) {
	if (d->root == NULL || shale_is_leaf(d->root)) {
		return;
	}

	int count = 0;
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		count++;
	}
	if (count < 2) {
		return;
	}

	struct shale_node **leaves = (struct shale_node **)shale_xcalloc(count, sizeof(*leaves));
	int i = 0;
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		leaves[i++] = n;
	}

	/* Each window moves one leaf on, and the last one goes through all of them to the start. */
	for (int j = 1; j < count; j++) {
		int k = dir == CIRCULATE_FORWARD ? count - j : j;
		swap_windows(leaves[k - 1], leaves[k]);
	}

	free((void *)leaves);
}

struct shale_node *shale_make_node(struct shale_server *server) {
	struct shale_node *n = shale_xcalloc(1, sizeof(*n));
	n->split_ratio = shale_config_get_double(server, "split_ratio", 0.5);
	n->split_type = TYPE_VERTICAL;
	n->id = ++server->next_node_id;
	return n;
}

static struct shale_node *chain_equal_splits(struct shale_server *server,
					     struct shale_node **leaves, int index, int count,
					     enum shale_split_type split_type) {
	if (index == count - 1) {
		return leaves[index];
	}
	struct shale_node *c = shale_make_node(server);
	c->split_type = split_type;
	c->split_ratio = 1.0 / (count - index);
	c->first_child = leaves[index];
	c->second_child = chain_equal_splits(server, leaves, index + 1, count, split_type);
	c->first_child->parent = c;
	c->second_child->parent = c;
	return c;
}

static struct shale_node *first_accepting_empty_leaf(struct shale_desktop *d) {
	if (d == NULL || d->root == NULL) {
		return NULL;
	}
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->client == NULL && n->accepts_next_client) {
			return n;
		}
	}
	return NULL;
}

static enum shale_split_type insertion_split_type(struct shale_server *server,
						  struct shale_desktop *d, struct shale_node *n) {
	if (n != NULL && n->presel != NULL) {
		if (n->presel->split_dir == DIR_EAST || n->presel->split_dir == DIR_WEST) {
			return TYPE_VERTICAL;
		}
		return TYPE_HORIZONTAL;
	}
	if (n == NULL) {
		return TYPE_VERTICAL;
	}
	struct wlr_box cell = cell_of(server, d, n);
	return cell.width < cell.height ? TYPE_HORIZONTAL : TYPE_VERTICAL;
}

static struct shale_node *first_splittable_leaf(struct shale_server *server,
						struct shale_desktop *d,
						enum shale_split_type split_type) {
	if (d == NULL || d->root == NULL) {
		return NULL;
	}
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->client != NULL && node_has_split_room(server, d, split_type, n, 2)) {
			return n;
		}
	}
	return NULL;
}

static void emit_node_add(struct shale_server *server, struct shale_desktop *d,
			  struct shale_node *n) {
	shale_events_mark_window(n->client);
	struct shale_event e = {0};
	e.type = EVENT_NODE_ADD;
	if (d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	}
	e.desktop_id = d->id;
	if (n->parent != NULL) {
		e.node_id = n->parent->id;
	}
	e.node_id_b = n->id;
	shale_ipc_emit(server, &e);
}

static void emit_node_remove(struct shale_server *server, struct shale_desktop *d,
			     uint32_t node_id) {
	struct shale_event e = {0};
	e.type = EVENT_NODE_REMOVE;
	if (d != NULL && d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	}
	if (d != NULL) {
		e.desktop_id = d->id;
	}
	e.node_id = node_id;
	shale_ipc_emit(server, &e);
}

bool shale_tree_add_floating_toplevel_on_desktop(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 struct shale_desktop *d, struct wlr_box box,
						 bool log_overflow) {
	if (server == NULL || toplevel == NULL || d == NULL || toplevel->node != NULL) {
		return false;
	}
	struct shale_node *n = shale_make_node(server);
	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	n->client = toplevel;
	toplevel->state = NODE_FLOATING;
	n->rectangle = fit_box_to_bounds(box, shale_desktop_layout_rect(d));
	toplevel->node = n;

	shale_toplevel_apply_outer_box(toplevel, n->rectangle);
	shale_border_update(toplevel, false);
	shale_effects_apply_toplevel(toplevel);

	entry->toplevel = toplevel;
	entry->desktop = d;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	shale_scene_restack(server);

	if (log_overflow) {
		shale_log_info("bsp: desktop 0x%x is full (min window size reached), "
			       "floating node 0x%x instead of tiling",
			       d->id, n->id);
	}

	struct shale_event e = shale_node_event(server, EVENT_NODE_STATE, n);
	e.bool_val = true;
	snprintf(e.str_val, sizeof(e.str_val), "floating");
	shale_ipc_emit(server, &e);

	emit_node_add(server, d, n);
	return true;
}

static void insert_floating_toplevel_on_desktop(struct shale_server *server,
						struct shale_toplevel *toplevel,
						struct shale_desktop *d) {
	shale_tree_add_floating_toplevel_on_desktop(
	    server, toplevel, d, default_floating_box(server, toplevel, d), true);
}

struct shale_desktop *shale_node_owning_desktop(struct shale_server *server, struct shale_node *n) {
	if (n == NULL) {
		return NULL;
	}
	struct shale_node *top = n;
	while (top->parent != NULL) {
		top = top->parent;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			if (d->root == top) {
				return d;
			}
		}
	}
	return NULL;
}

/* A pointer resize can hold the split. */
static void end_resize(struct shale_server *server, const struct shale_node *split) {
	if (server->resize_fence_v == split) {
		server->resize_fence_v = NULL;
	}
	if (server->resize_fence_h == split) {
		server->resize_fence_h = NULL;
	}
}

/* The detached node survives, but its preselection and parent are freed and root can change. */
void shale_unlink_from_tree(struct shale_server *server, struct shale_desktop *d,
			    struct shale_node *n) {
	shale_presel_free(server, n);
	struct shale_node *p = n->parent;

	if (p == NULL) {
		d->root = NULL;
		d->focus = NULL;
		return;
	}

	struct shale_node *b = shale_brother_tree(n);
	struct shale_node *g = p->parent;

	end_resize(server, shale_node_outer(n)->parent);
	b->parent = g;
	if (g != NULL) {
		if (shale_is_first_child(p)) {
			g->first_child = b;
		} else {
			g->second_child = b;
		}
	} else {
		d->root = b;
	}

	n->parent = NULL;
	shale_presel_free(server, p);
	end_resize(server, p);
	free(p);

	if (d->focus == n) {
		struct shale_toplevel *recent = shale_focus_history(server, d, n->client, true);
		d->focus = recent != NULL ? recent->node : shale_first_extrema(b);
		if (d->focus == NULL) {
			d->focus = shale_first_extrema(d->root); /* b has only places */
		}
	}
}

static void replace_node(struct shale_desktop *d, struct shale_node *old, struct shale_node *n) {
	n->parent = old->parent;
	if (old->parent == NULL) {
		d->root = n;
	} else if (shale_is_first_child(old)) {
		old->parent->first_child = n;
	} else {
		old->parent->second_child = n;
	}
	old->parent = NULL;
}

/* Take the window out of the tree and keep its place. Its state is set before, because that says
 * whether the place has space. The caller lays the monitor out again once the window is in the
 * floating list, because core looks for it there. */
static void leave_place(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL) {
		return;
	}
	shale_presel_free(server, n);
	n->place = shale_make_node(server);
	n->place->place_of = n;
	n->place->rectangle = n->rectangle;
	replace_node(d, n, n->place);
	end_resize(server, shale_node_outer(n->place)->parent);
	if (d->focus == n) {
		struct shale_toplevel *recent = shale_focus_history(server, d, toplevel, true);
		d->focus = recent != NULL ? recent->node : shale_first_extrema(d->root);
	}
}

static void drop_place(struct shale_server *server, struct shale_node *n) {
	struct shale_node *place = n->place;
	if (place == NULL) {
		return;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, place);
	bool had_space = shale_node_has_space(place);
	n->place = NULL;
	shale_unlink_from_tree(server, d, place);
	free(place);
	if (had_space) {
		shale_tree_relayout_monitor(server, d->monitor);
	}
}

void shale_tree_drop_places(struct shale_server *server) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_node *n = entry->toplevel->node;
		if (n != NULL && n->place != NULL &&
		    (entry->desktop == NULL ||
		     shale_node_owning_desktop(server, n->place) != entry->desktop)) {
			drop_place(server, n);
		}
	}
}

/* Hang the parentless subtree r on d as one split next to d's root; r keeps its layout. */
void shale_tree_graft_subtree(struct shale_server *server, struct shale_desktop *d,
			      struct shale_node *r) {
	for (struct shale_node *n = shale_first_extrema(r); n != NULL; n = shale_next_leaf(n, r)) {
		shale_events_mark_window(n->client);
	}
	if (d->root == NULL) {
		d->root = r;
		d->focus = shale_first_extrema(r);
		return;
	}
	struct shale_node *c = shale_make_node(server);
	c->split_type =
	    d->root->rectangle.width >= d->root->rectangle.height ? TYPE_VERTICAL : TYPE_HORIZONTAL;
	c->first_child = d->root;
	c->second_child = r;
	d->root->parent = c;
	r->parent = c;
	d->root = c;
	if (d->focus == NULL) {
		d->focus = shale_first_extrema(r);
	}
}

struct shale_node *shale_presel_owner(struct shale_desktop *d, struct shale_node *leaf) {
	if (d == NULL || leaf->client != NULL) {
		return NULL;
	}
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->presel != NULL && n->presel->receptacle == leaf) {
			return n;
		}
	}
	return NULL;
}

/* The leaf where the next node goes. At a preselected space that is the owner of the space. */
static struct shale_node *insertion_leaf(struct shale_desktop *d) {
	struct shale_node *owner = d->focus != NULL ? shale_presel_owner(d, d->focus) : NULL;
	return owner != NULL ? owner : d->focus;
}

/* Puts the new split c in the place of f, with f and the new leaf n in it, n on the side dir. */
void shale_tree_split(struct shale_desktop *d, struct shale_node *f, struct shale_node *c,
		      struct shale_node *n, enum shale_dir dir) {
	replace_node(d, f, c);
	c->split_type = TYPE_HORIZONTAL;
	if (dir == DIR_WEST || dir == DIR_EAST) {
		c->split_type = TYPE_VERTICAL;
	}
	c->first_child = f;
	c->second_child = n;
	if (dir == DIR_WEST || dir == DIR_NORTH) {
		c->first_child = n;
		c->second_child = f;
	}
	f->parent = c;
	n->parent = c;
}

/* The side of f that the next window gets. */
static enum shale_dir insertion_side(struct shale_server *server, struct shale_desktop *d,
				     struct shale_node *f) {
	if (f->presel != NULL) {
		return f->presel->split_dir;
	}
	struct wlr_box cell = cell_of(server, d, f);
	return cell.width >= cell.height ? DIR_EAST : DIR_SOUTH;
}

static void insert_node_into_tree(struct shale_server *server, struct shale_desktop *d,
				  struct shale_node *n) {
	struct shale_node *f = insertion_leaf(d);
	if (f == NULL) {
		f = d->root;
	}
	if (f == NULL) {
		d->root = n;
	} else {
		struct shale_node *c = shale_make_node(server);
		enum shale_dir side = insertion_side(server, d, f);
		if (f->presel != NULL) {
			c->split_ratio = f->presel->split_ratio;
			/* This can free the parent of f, so it comes before the links are read. */
			shale_presel_free(server, f);
		}
		shale_tree_split(d, f, c, n, side);
	}
	d->focus = n;
	shale_tree_relayout_monitor(server, d->monitor);
}

/* End the preselection that has leaf as its receptacle; leaf stays, as a normal leaf. */
static void release_receptacle(struct shale_server *server, struct shale_desktop *d,
			       struct shale_node *leaf) {
	struct shale_node *owner = shale_presel_owner(d, leaf);
	if (owner != NULL) {
		owner->presel->receptacle = NULL;
		shale_presel_free(server, owner);
	}
}

enum next_place { PLACE_FILL, PLACE_SPLIT, PLACE_FLOAT };

/* Where the next window of d goes: into the empty *leaf, beside *leaf (NULL: the root), or nowhere.
 */
static enum next_place next_place(struct shale_server *server, struct shale_desktop *d,
				  struct shale_node **leaf) {
	struct shale_node *f = insertion_leaf(d);
	*leaf = first_accepting_empty_leaf(d);
	if (f != NULL && f->presel != NULL && f->presel->receptacle != NULL) {
		*leaf = f->presel->receptacle;
	} else if (*leaf == NULL && f != NULL && f->client == NULL &&
		   shale_first_extrema(d->root) == f && shale_second_extrema(d->root) == f) {
		*leaf = f;
	}
	if (*leaf != NULL) {
		return PLACE_FILL;
	}
	*leaf = f;
	if (f != NULL &&
	    !node_has_split_room(server, d, insertion_split_type(server, d, f), f, 2)) {
		*leaf = first_splittable_leaf(server, d, insertion_split_type(server, d, f));
		if (*leaf == NULL) {
			return PLACE_FLOAT;
		}
	}
	return PLACE_SPLIT;
}

struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   struct shale_desktop *d) {
	struct shale_node *f;
	enum next_place kind = next_place(server, d, &f);
	if (kind == PLACE_FLOAT) {
		return box_inset(default_floating_box(server, toplevel, d),
				 shale_desktop_border_width(server, d));
	}
	struct shale_node window = {.client = toplevel};
	struct shale_node split = {.split_ratio =
				       shale_config_get_double(server, "split_ratio", 0.5)};
	struct shale_node *put = &window;
	if (f == NULL) {
		f = d->root;
	}
	/* The window is in the tree only while its box is calculated. */
	toplevel->node = &window;
	if (f == NULL) {
		d->root = &window;
	} else if (kind == PLACE_FILL) {
		replace_node(d, f, &window);
	} else {
		if (f->presel != NULL) {
			split.split_ratio = f->presel->split_ratio;
		}
		shale_tree_split(d, f, &split, &window, insertion_side(server, d, f));
		put = &split;
	}
	struct wlr_box box = shale_layout_box_of(server, d, &window);
	box = box_inset(box, shale_toplevel_border_width(toplevel));
	if (f == NULL) {
		d->root = NULL;
	} else {
		replace_node(d, put, f);
	}
	toplevel->node = NULL;
	return box;
}

void shale_tree_insert_toplevel_on_desktop(struct shale_server *server,
					   struct shale_toplevel *toplevel,
					   struct shale_desktop *d) {
	struct shale_node *leaf;
	toplevel->state = NODE_TILED;
	switch (next_place(server, d, &leaf)) {
	case PLACE_FILL:
		release_receptacle(server, d, leaf);
		shale_feedback_apply(&leaf->queued, SHALE_RECTS_DESTROY);
		leaf->client = toplevel;
		leaf->accepts_next_client = false;
		toplevel->node = leaf;
		d->focus = leaf;
		shale_tree_relayout_monitor(server, d->monitor);
		emit_node_add(server, d, leaf);
		return;
	case PLACE_FLOAT:
		insert_floating_toplevel_on_desktop(server, toplevel, d);
		return;
	case PLACE_SPLIT:
		break;
	}
	if (leaf != insertion_leaf(d)) {
		d->focus = leaf;
	}
	struct shale_node *n = shale_make_node(server);
	n->client = toplevel;
	toplevel->node = n;
	insert_node_into_tree(server, d, n);
	emit_node_add(server, d, n);
}

void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_tree_insert_toplevel_on_desktop(server, toplevel,
					      shale_placement_open_blank(server, server->mon));
}

void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}

	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	/* Unmap clears focused_toplevel first, and a killed client's surface may leave the seat
	 * first: an empty seat still counts as this window's focus. */
	struct wlr_surface *seat_focus =
	    server->seat != NULL ? server->seat->keyboard_state.focused_surface : NULL;
	bool had_keyboard = server->focused_toplevel == NULL &&
			    (seat_focus == NULL || shale_toplevel_is_focused(server, toplevel));
	bool removed_focus = d->focus == n && had_keyboard;
	uint32_t removed_id = n->id;
	shale_unlink_from_tree(server, d, n);
	shale_history_remove(server, n);

	free(n);
	toplevel->node = NULL;
	shale_events_mark_window(toplevel);

	emit_node_remove(server, d, removed_id);
	shale_tree_relayout_monitor(server, d->monitor);
	if (removed_focus && shale_desktop_shown(d)) {
		/* Windows that never had focus are not in the history. */
		struct shale_toplevel *target = shale_focus_history(server, d, toplevel, false);
		if (target == NULL) {
			target = shale_desktop_focus_target(server, d);
		}
		if (target != NULL) {
			shale_focus_toplevel(target, shale_toplevel_surface(target));
		}
	}
}

bool shale_tree_detach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return false;
	}

	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	shale_unlink_from_tree(server, d, n);
	n->parent = NULL;
	n->first_child = NULL;
	n->second_child = NULL;

	shale_tree_relayout_monitor(server, d->monitor);
	return true;
}

bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return false;
	}
	if (toplevel->state == NODE_FLOATING) {
		return true;
	}

	struct shale_desktop *owner = shale_node_owning_desktop(server, n);
	toplevel->state = NODE_FLOATING;
	shale_events_mark_window(toplevel);
	leave_place(server, toplevel);
	if (owner == NULL) {
		owner = shale_focused_desktop(server);
	}
	struct wlr_box box = default_floating_box(server, toplevel, owner);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);

	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;
	entry->desktop = owner;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	if (owner != NULL && server->focused_toplevel == toplevel) {
		owner->focus_floating = true;
	}
	shale_tree_relayout_monitor(server, owner != NULL ? owner->monitor : NULL);
	shale_scene_restack(server);
	return true;
}

void shale_tree_remove_floating_toplevel(struct shale_server *server,
					 struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return;
	}
	struct shale_desktop *d = shale_focused_desktop(server);
	if (toplevel->floating_entry != NULL) {
		/* Read the owner before the entry is freed. */
		if (toplevel->floating_entry->desktop != NULL) {
			d = toplevel->floating_entry->desktop;
		}
		wl_list_remove(&toplevel->floating_entry->link);
		free(toplevel->floating_entry);
		toplevel->floating_entry = NULL;
	}
	uint32_t removed_id = toplevel->node->id;
	drop_place(server, toplevel->node);
	shale_history_remove(server, toplevel->node);
	shale_presel_free(server, toplevel->node);
	free(toplevel->node);
	toplevel->node = NULL;
	shale_events_mark_window(toplevel);

	emit_node_remove(server, d, removed_id);
}

void shale_tree_insert_receptacle(struct shale_server *server) {
	struct shale_node *n = shale_make_node(server);
	n->accepts_next_client = true;
	insert_node_into_tree(server, shale_focused_desktop(server), n);
}

void shale_tree_free_cells(struct shale_server *server, struct shale_desktop *d) {
	struct shale_node *n;
	while ((n = shale_first_extrema(d->root)) != NULL) {
		release_receptacle(server, d, n);
		shale_unlink_from_tree(server, d, n);
		shale_history_remove(server, n);
		free(n);
	}
}

bool shale_tree_insert_void(struct shale_server *server, struct shale_desktop *d,
			    struct shale_node *target) {
	if (target != NULL) {
		d = shale_node_owning_desktop(server, target);
	}
	if (d == NULL) {
		return false;
	}
	/* The insertion can free the focused leaf: the void then takes the place of a preselection.
	 */
	uint32_t prev_focus = d->focus != NULL ? d->focus->id : 0;
	if (target != NULL) {
		d->focus = target;
	}
	insert_node_into_tree(server, d, shale_make_node(server));
	struct shale_node *prev = shale_tree_find_node(server, prev_focus);
	if (prev != NULL) {
		d->focus = prev;
	}
	return true;
}

bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_node *target, int count) {
	if (target == NULL || !shale_is_leaf(target) || count < 2 || !shale_node_is_tiled(target)) {
		return false;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, target);
	if (d == NULL) {
		return false;
	}

	shale_presel_free(server, target);
	release_receptacle(server, d, target);
	struct shale_node *old_parent = target->parent;
	bool was_first = shale_is_first_child(target);
	struct shale_node **leaves = (struct shale_node **)shale_xcalloc(count, sizeof(*leaves));

	bool target_first = dir == DIR_EAST || dir == DIR_SOUTH;
	int target_index = count - 1;
	if (target_first) {
		target_index = 0;
	}
	for (int i = 0; i < count; i++) {
		if (i == target_index) {
			leaves[i] = target;
		} else {
			leaves[i] = shale_make_node(server);
		}
		if (i != target_index) {
			leaves[i]->accepts_next_client = true;
		}
	}

	enum shale_split_type split_type = TYPE_HORIZONTAL;
	if (dir == DIR_EAST || dir == DIR_WEST) {
		split_type = TYPE_VERTICAL;
	}
	if (!node_has_split_room(server, d, split_type, target, count)) {
		for (int i = 0; i < count; i++) {
			if (i != target_index) {
				free(leaves[i]);
			}
		}
		free((void *)leaves);
		return false;
	}
	struct shale_node *subtree = chain_equal_splits(server, leaves, 0, count, split_type);
	subtree->parent = old_parent;
	if (old_parent != NULL) {
		if (was_first) {
			old_parent->first_child = subtree;
		} else {
			old_parent->second_child = subtree;
		}
	} else {
		d->root = subtree;
	}
	d->focus = target;
	free((void *)leaves);
	shale_tree_relayout_monitor(server, d->monitor);
	return true;
}

bool shale_node_is_tiled(const struct shale_node *n) {
	return n->client == NULL || n->client->state == NODE_TILED ||
	       n->client->state == NODE_PSEUDO_TILED;
}

bool shale_node_drawn(const struct shale_desktop *d, const struct shale_node *n) {
	return shale_desktop_shown(d) && shale_monitor_live(d->monitor) &&
	       (n->client == NULL || !(n->client->flags & NODE_FLAG_HIDDEN));
}

bool shale_tree_reattach_toplevel_on_desktop(struct shale_server *server,
					     struct shale_toplevel *toplevel,
					     struct shale_desktop *desktop) {
	struct shale_node *n = toplevel->node;
	if (n == NULL || desktop == NULL) {
		return false;
	}
	shale_events_mark_window(toplevel);
	toplevel->flags &= ~(unsigned int)NODE_FLAG_STICKY; /* only a floating window is */

	struct shale_node *place = n->place;
	if (place != NULL && shale_node_owning_desktop(server, place) == desktop) {
		n->place = NULL;
		replace_node(desktop, place, n);
		free(place);
		desktop->focus = n;
		shale_tree_relayout_monitor(server, desktop->monitor);
	} else {
		drop_place(server, n);
		insert_node_into_tree(server, desktop, n);
	}
	if (server->focused_toplevel == toplevel) {
		desktop->focus = n;
		desktop->focus_floating = false;
	}
	bool visible = shale_node_drawn(desktop, n);
	if (toplevel->scene_tree != NULL) {
		bool was_visible = toplevel->scene_tree->node.enabled;
		shale_toplevel_set_enabled(toplevel, visible);
		if (was_visible && !visible) {
			shale_pointer_rebase(server);
		}
	}
	return true;
}

bool shale_tree_reattach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_desktop *d = shale_focused_desktop(server);
	struct shale_floating_entry *entry = toplevel->floating_entry;
	if (entry != NULL) {
		if (entry->desktop != NULL) {
			d = entry->desktop;
		}
		wl_list_remove(&entry->link);
		free(entry);
		toplevel->floating_entry = NULL;
	}
	return shale_tree_reattach_toplevel_on_desktop(server, toplevel, d);
}

bool shale_tree_move_toplevel_to_desktop(struct shale_server *server,
					 struct shale_toplevel *toplevel,
					 struct shale_desktop *dest) {
	struct shale_node *n = toplevel->node;
	if (n == NULL || dest == NULL) {
		return false;
	}
	dest = shale_placement_target(server, dest);

	struct shale_floating_entry *floating = toplevel->floating_entry;
	struct shale_desktop *src =
	    floating != NULL ? floating->desktop : shale_node_owning_desktop(server, n);
	if (src == NULL || dest == NULL) {
		return false;
	}
	if (src == dest) {
		return true;
	}
	shale_placement_open(server, dest);
	shale_events_mark_window(toplevel);

	if (floating != NULL) {
		shale_placement_tell(toplevel);
		floating->desktop = dest;
		shale_tree_drop_places(server);
		if (toplevel->state == NODE_FULLSCREEN) {
			/* One that was a tile keeps the space of its desktop. */
			shale_tree_relayout_monitor(server, src->monitor);
			shale_tree_relayout_monitor(server, dest->monitor);
		}
		shale_placement_place(toplevel);
		shale_effects_apply_toplevel(toplevel);
		if (toplevel->scene_tree != NULL) {
			shale_toplevel_set_enabled(toplevel,
						   shale_node_drawn(floating->desktop, n));
		}
		shale_scene_restack(server);
		shale_pointer_rebase(server);
		return true;
	}

	shale_unlink_from_tree(server, src, n);
	n->parent = NULL;
	n->first_child = NULL;
	n->second_child = NULL;
	shale_tree_relayout_monitor(server, src->monitor);

	insert_node_into_tree(server, dest, n);

	shale_toplevel_set_enabled(toplevel, shale_node_drawn(dest, n));

	shale_tree_relayout_monitor(server, dest->monitor);
	shale_pointer_rebase(server);
	return true;
}

struct shale_node *shale_tree_find_node(struct shale_server *server, uint32_t id) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
			     n = shale_next_leaf(n, d->root)) {
				if (n->id == id) {
					return n;
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL && entry->toplevel->node->id == id) {
			return entry->toplevel->node;
		}
	}
	return NULL;
}

void shale_tree_for_each_leaf(struct shale_node *root, void (*fn)(struct shale_node *n, void *data),
			      void *data) {
	for (struct shale_node *n = shale_first_extrema(root); n != NULL;
	     n = shale_next_leaf(n, root)) {
		fn(n, data);
	}
}

double shale_tree_leaf_area(struct shale_node *n) {
	if (n == NULL) {
		return 0;
	}
	return (double)n->rectangle.width * (double)n->rectangle.height;
}

void shale_tree_circulate(struct shale_server *server, enum shale_circulate_dir dir) {
	struct shale_desktop *d = shale_focused_desktop(server);
	if (d == NULL) {
		return;
	}
	/* A window must not rotate into a receptacle: its preselection still frees that leaf. */
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		shale_presel_free(server, n);
	}
	shale_circulate_leaves(d, dir);
	shale_tree_relayout_monitor(server, d->monitor);
}

/* Find the nearest ancestor split whose boundary borders n in dir. */
struct shale_node *shale_tree_find_fence(struct shale_node *n, enum shale_dir dir) {
	if (n == NULL) {
		return NULL;
	}
	for (struct shale_node *p = shale_node_outer(n)->parent; p != NULL;
	     p = shale_node_outer(p)->parent) {
		if ((dir == DIR_NORTH && p->split_type == TYPE_HORIZONTAL &&
		     p->rectangle.y < n->rectangle.y) ||
		    (dir == DIR_WEST && p->split_type == TYPE_VERTICAL &&
		     p->rectangle.x < n->rectangle.x) ||
		    (dir == DIR_SOUTH && p->split_type == TYPE_HORIZONTAL &&
		     p->rectangle.y + p->rectangle.height > n->rectangle.y + n->rectangle.height) ||
		    (dir == DIR_EAST && p->split_type == TYPE_VERTICAL &&
		     p->rectangle.x + p->rectangle.width > n->rectangle.x + n->rectangle.width)) {
			return p;
		}
	}
	return NULL;
}

bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir, struct shale_node *n,
			     int delta) {
	struct shale_node *fence = shale_tree_find_fence(n, dir);
	if (fence == NULL) {
		return false;
	}
	int span =
	    dir == DIR_WEST || dir == DIR_EAST ? fence->rectangle.width : fence->rectangle.height;
	if (span <= 0) {
		return false;
	}
	double ratio = fence->split_ratio + (double)delta / span;
	if (ratio < 0.0) {
		ratio = 0.0;
	} else if (ratio > 1.0) {
		ratio = 1.0;
	}
	fence->split_ratio = ratio;
	struct shale_desktop *owner = shale_node_owning_desktop(server, n);
	if (owner != NULL) {
		shale_tree_relayout_monitor(server, owner->monitor);
	}
	return true;
}

/* The window moves into the preselected space, so that it leaves no empty leaf behind. */
static bool take_presel_space(struct shale_server *server, struct shale_toplevel *window,
			      struct shale_node *space) {
	struct shale_desktop *d = shale_node_owning_desktop(server, space);
	struct shale_node *owner = shale_presel_owner(d, space);
	if (owner == NULL || window == NULL) {
		return false;
	}
	if (owner == window->node) {
		shale_presel_free(server, owner);
		return true;
	}
	shale_tree_detach_toplevel(server, window);
	d->focus = space;
	return shale_tree_reattach_toplevel_on_desktop(server, window, d);
}

void shale_tree_swap_clients(struct shale_server *server, struct shale_node *a,
			     struct shale_node *b) {
	struct shale_desktop *desktop_a = shale_node_owning_desktop(server, a);
	struct shale_desktop *desktop_b = shale_node_owning_desktop(server, b);
	if (take_presel_space(server, a->client, b) || take_presel_space(server, b->client, a)) {
		return;
	}
	release_receptacle(server, desktop_a, a);
	release_receptacle(server, desktop_b, b);
	swap_windows(a, b);
	struct shale_toplevel *ta = b->client;
	struct shale_toplevel *tb = a->client;
	/* A swap across a shown and a hidden desktop moves the drawn state with the client. */
	bool rebase = false;
	struct shale_toplevel *moved[] = {tb, ta};
	struct shale_desktop *dest[] = {desktop_a, desktop_b};
	for (size_t i = 0; i < 2; i++) {
		if (moved[i] == NULL || moved[i]->scene_tree == NULL || dest[i] == NULL) {
			continue;
		}
		bool visible = shale_node_drawn(dest[i], moved[i]->node);
		rebase |= moved[i]->scene_tree->node.enabled && !visible;
		shale_toplevel_set_enabled(moved[i], visible);
	}
	if (rebase) {
		shale_pointer_rebase(server);
	}
	if (desktop_a != NULL) {
		shale_tree_relayout_monitor(server, desktop_a->monitor);
	}
	if (desktop_b != NULL && desktop_b != desktop_a) {
		shale_tree_relayout_monitor(server, desktop_b->monitor);
	}
}

bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_node *target,
					  enum shale_tiled_drop_zone zone) {
	if (server == NULL || toplevel == NULL || toplevel->node == NULL || target == NULL ||
	    target == toplevel->node || !shale_is_leaf(target) || zone == SHALE_DROP_CENTER) {
		return false;
	}
	struct shale_desktop *dest = shale_node_owning_desktop(server, target);
	if (dest == NULL || dest->layout != DESKTOP_TILED) {
		return false;
	}
	enum shale_split_type split_type;
	if (zone == SHALE_DROP_WEST || zone == SHALE_DROP_EAST) {
		split_type = TYPE_VERTICAL;
	} else if (zone == SHALE_DROP_NORTH || zone == SHALE_DROP_SOUTH) {
		split_type = TYPE_HORIZONTAL;
	} else {
		return false;
	}

	/* Reject an existing sibling order; orthogonal edges still change axis.
	 */
	struct shale_node *moving = shale_node_outer(toplevel->node);
	if (moving->parent != NULL && moving->parent == shale_node_outer(target)->parent &&
	    moving->parent->split_type == split_type) {
		bool moving_is_first = moving->parent->first_child == moving;
		bool wants_moving_first = zone == SHALE_DROP_WEST || zone == SHALE_DROP_NORTH;
		if (moving_is_first == wants_moving_first) {
			return false;
		}
	}
	return node_has_split_room(server, dest, split_type, target, 2);
}

bool shale_tree_move_toplevel_to_edge(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node *target, enum shale_tiled_drop_zone zone) {
	if (!shale_tree_can_move_toplevel_to_edge(server, toplevel, target, zone)) {
		return false;
	}

	struct shale_node *moving = toplevel->node;
	struct shale_desktop *src = shale_node_owning_desktop(server, moving);
	struct shale_desktop *dest = shale_node_owning_desktop(server, target);
	if (src == NULL) {
		return false;
	}

	shale_presel_free(server, target);
	shale_unlink_from_tree(server, src, moving);
	moving->parent = NULL;
	moving->first_child = NULL;
	moving->second_child = NULL;

	/* Detaching can collapse the target's former parent when the two leaves
	 * were siblings, so resolve its placement only after the detach. */
	struct shale_node *old_parent = target->parent;
	bool target_was_first = shale_is_first_child(target);
	struct shale_node *split = shale_make_node(server);
	split->parent = old_parent;
	split->split_ratio = 0.5;
	if (zone == SHALE_DROP_WEST || zone == SHALE_DROP_EAST) {
		split->split_type = TYPE_VERTICAL;
	} else {
		split->split_type = TYPE_HORIZONTAL;
	}
	if (zone == SHALE_DROP_WEST || zone == SHALE_DROP_NORTH) {
		split->first_child = moving;
		split->second_child = target;
	} else {
		split->first_child = target;
		split->second_child = moving;
	}
	moving->parent = split;
	target->parent = split;
	if (old_parent != NULL) {
		if (target_was_first) {
			old_parent->first_child = split;
		} else {
			old_parent->second_child = split;
		}
	} else {
		dest->root = split;
	}
	dest->focus = moving;
	shale_events_mark_window(toplevel);

	bool visible = shale_node_drawn(dest, moving);
	if (toplevel->scene_tree != NULL) {
		shale_toplevel_set_enabled(toplevel, visible);
	}
	if (src != dest) {
		shale_tree_relayout_monitor(server, src->monitor);
	}
	shale_tree_relayout_monitor(server, dest->monitor);
	return true;
}

bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_node *target, enum shale_tiled_drop_zone zone) {
	if (toplevel == NULL || toplevel->node == NULL || target == NULL ||
	    target == toplevel->node || target->client == NULL ||
	    !shale_node_is_tiled(toplevel->node) || /* it left the tree during the move */
	    !shale_node_is_tiled(target)) {
		return false;
	}
	if (zone == SHALE_DROP_CENTER) {
		shale_tree_swap_clients(server, toplevel->node, target);
		return true;
	}
	return shale_tree_move_toplevel_to_edge(server, toplevel, target, zone);
}

static enum shale_tiled_drop_zone facing_zone(enum shale_dir dir) {
	switch (dir) {
	case DIR_WEST:
		return SHALE_DROP_EAST;
	case DIR_EAST:
		return SHALE_DROP_WEST;
	case DIR_NORTH:
		return SHALE_DROP_SOUTH;
	case DIR_SOUTH:
	default:
		return SHALE_DROP_NORTH;
	}
}

static int span_gap(int a0, int a1, int b0, int b1) {
	if (a1 <= b0) {
		return b0 - a1;
	}
	if (b1 <= a0) {
		return a0 - b1;
	}
	return 0;
}

/* Nearest tiled window on `d` lying in `dir` from `from`: windows that share
 * an edge span win, then the closest centre along the travel axis. */
static struct shale_node *tiled_leaf_toward(struct shale_desktop *d, struct shale_node *exclude,
					    struct wlr_box from, enum shale_dir dir,
					    bool require_in_dir) {
	if (d == NULL || d->root == NULL) {
		return NULL;
	}
	bool horizontal = dir == DIR_WEST || dir == DIR_EAST;
	int fx = from.x + from.width / 2, fy = from.y + from.height / 2;
	struct shale_node *best = NULL;
	long best_key[3] = {0};
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n == exclude || n->client == NULL || (n->client->flags & NODE_FLAG_HIDDEN) ||
		    !shale_node_is_tiled(n)) {
			continue;
		}
		struct wlr_box r = n->rectangle;
		int cx = r.x + r.width / 2, cy = r.y + r.height / 2;
		if (require_in_dir &&
		    !((dir == DIR_WEST && cx < fx) || (dir == DIR_EAST && cx > fx) ||
		      (dir == DIR_NORTH && cy < fy) || (dir == DIR_SOUTH && cy > fy))) {
			continue;
		}
		long key[3] = {
		    horizontal ? span_gap(from.y, from.y + from.height, r.y, r.y + r.height)
			       : span_gap(from.x, from.x + from.width, r.x, r.x + r.width),
		    horizontal ? labs((long)cx - fx) : labs((long)cy - fy),
		    horizontal ? labs((long)cy - fy) : labs((long)cx - fx),
		};
		bool better = best == NULL;
		for (int i = 0; !better && i < 3; i++) {
			if (key[i] != best_key[i]) {
				better = key[i] < best_key[i];
				break;
			}
		}
		if (better) {
			best = n;
			memcpy(best_key, key, sizeof(key));
		}
	}
	return best;
}

struct shale_node *shale_tree_drop_target_toward(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 enum shale_dir dir, struct shale_desktop **empty) {
	*empty = NULL;
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	struct shale_desktop *d = n != NULL ? shale_node_owning_desktop(server, n) : NULL;
	if (d == NULL) {
		return NULL;
	}
	struct shale_node *neighbor = tiled_leaf_toward(d, n, n->rectangle, dir, true);
	if (neighbor != NULL) {
		return neighbor;
	}
	/* The other desktops on this screen come before the next screen. */
	for (struct shale_desktop *other = d->monitor->desk_head; other != NULL;
	     other = other->next) {
		neighbor = tiled_leaf_toward(other, n, n->rectangle, dir, true);
		if (other != d && shale_desktop_shown(other) && neighbor != NULL) {
			return neighbor;
		}
	}
	struct shale_monitor *m = shale_monitor_in_direction(server, d->monitor, dir);
	if (m == NULL || m->desk == d) {
		return NULL;
	}
	if (m->desk == NULL) {
		*empty = &m->blank;
		return NULL;
	}
	if (shale_first_extrema(m->desk->root) == NULL) {
		*empty = m->desk;
		return NULL;
	}
	return tiled_leaf_toward(m->desk, n, n->rectangle, dir, false);
}

bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_dir dir) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL || !shale_node_is_tiled(n)) {
		return false;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	struct shale_desktop *empty = NULL;
	struct shale_node *target = shale_tree_drop_target_toward(server, toplevel, dir, &empty);
	if (empty != NULL) {
		return shale_tree_move_toplevel_to_desktop(server, toplevel, empty);
	}
	if (target == NULL) {
		return false;
	}
	/* The target's near edge, as a short drag would hit it. Within one
	 * desktop an order that already holds swaps like a centre drop; on
	 * another monitor the window joins that desktop instead. */
	enum shale_tiled_drop_zone zone = facing_zone(dir);
	if (shale_tree_can_move_toplevel_to_edge(server, toplevel, target, zone)) {
		return shale_tree_move_toplevel_to_edge(server, toplevel, target, zone);
	}
	if (shale_node_owning_desktop(server, target) == d) {
		return shale_tree_drop_toplevel(server, toplevel, target, SHALE_DROP_CENTER);
	}
	return shale_tree_move_toplevel_to_desktop(server, toplevel,
						   shale_node_owning_desktop(server, target));
}

void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	if ((toplevel->state == NODE_FULLSCREEN) == enable) {
		/* Repeated client requests must not overwrite the tiled
		 * restoration flag or convert a normal tiled window to float.
		 */
		shale_toplevel_set_fullscreen(toplevel, enable);
		return;
	}

	shale_toplevel_set_fullscreen(toplevel, enable);
	shale_events_mark_window(toplevel);

	if (enable) {
		shale_placement_tell(toplevel);
		bool was_tiled = toplevel->floating_entry == NULL;
		struct shale_desktop *d = was_tiled ? shale_node_owning_desktop(server, n)
						    : toplevel->floating_entry->desktop;
		if (d == NULL) {
			d = shale_focused_desktop(server);
		}
		toplevel->fullscreen_from_tiled = was_tiled;
		toplevel->state = NODE_FULLSCREEN;
		if (was_tiled) {
			leave_place(server, toplevel);
			struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
			entry->toplevel = toplevel;
			entry->desktop = d;
			wl_list_insert(server->floating.entries.prev, &entry->link);
			toplevel->floating_entry = entry;
			shale_tree_relayout_monitor(server, d != NULL ? d->monitor : NULL);
		}
		struct wlr_box box = shale_desktop_full_rect(d);
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
		if (toplevel->flags & NODE_FLAG_STICKY) {
			shale_placement_tell(toplevel); /* it stays on this desktop for now */
		}
		shale_scene_restack(server);
		return;
	}

	if (toplevel->fullscreen_from_tiled) {
		toplevel->fullscreen_from_tiled = false;
		struct shale_desktop *restore_desktop = toplevel->floating_entry
							    ? toplevel->floating_entry->desktop
							    : shale_focused_desktop(server);
		if (toplevel->floating_entry != NULL) {
			wl_list_remove(&toplevel->floating_entry->link);
			free(toplevel->floating_entry);
			toplevel->floating_entry = NULL;
		}
		toplevel->state = NODE_TILED;
		shale_tree_reattach_toplevel_on_desktop(server, toplevel, restore_desktop);
		shale_tree_relayout_node(server, n);
		shale_effects_apply_toplevel(toplevel);
		return;
	}

	toplevel->state = NODE_FLOATING;
	struct wlr_box box = shale_placement_box(toplevel);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);
	if (toplevel->flags & NODE_FLAG_STICKY) {
		shale_placement_place(toplevel); /* its screen can show another desktop now */
	}
	shale_scene_restack(server);
}

void shale_tree_set_layer(struct shale_toplevel *toplevel, enum shale_layer layer) {
	if (toplevel == NULL) {
		return;
	}
	shale_events_mark_window(toplevel);
	toplevel->layer = layer;
	if (toplevel->node != NULL) {
		shale_scene_restack(toplevel->server);
	}
}

void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value) {
	if (toplevel == NULL || (toplevel->node == NULL && toplevel->scratchpad_entry == NULL)) {
		return;
	}
	bool changed = ((toplevel->flags & bit) != 0) != value;
	shale_events_mark_window(toplevel);
	if (value) {
		toplevel->flags |= bit;
	} else {
		toplevel->flags &= ~bit;
	}
	if (toplevel->node == NULL) {
		return;
	}
	if (bit == NODE_FLAG_STICKY && changed) {
		bool restore =
		    value && toplevel->state == NODE_FULLSCREEN && toplevel->fullscreen_from_tiled;
		if (restore) {
			shale_tree_set_fullscreen(toplevel->server, toplevel, false);
		}
		if (value && toplevel->state != NODE_FULLSCREEN) {
			shale_tree_float_toplevel(toplevel->server, toplevel);
			toplevel->flags |= bit; /* its place in the tree took it */
		}
		if (restore) {
			shale_tree_set_fullscreen(toplevel->server, toplevel, true);
		}
		shale_placement_place(toplevel);
	}
	if (bit == NODE_FLAG_HIDDEN) {
		struct shale_desktop *d = shale_toplevel_desktop(toplevel);
		shale_toplevel_set_enabled(toplevel, shale_node_drawn(d, toplevel->node));
		shale_effects_apply_toplevel(toplevel);
		if (changed) {
			shale_pointer_rebase(toplevel->server);
		}
	}
	if (bit == NODE_FLAG_BORDERLESS && changed && toplevel->xwayland_surface == NULL) {
		/* The content takes the room of the border, or gives it back. X11 windows do this
		 * in shale_xwayland_reconfigure_decorations. */
		shale_toplevel_apply_outer_box(toplevel, toplevel->node->rectangle);
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
	if (bit == NODE_FLAG_URGENT && changed) {
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
		shale_workspaces_schedule(toplevel->server);
	}
}
