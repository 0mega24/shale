#include <assert.h>
#include <fnmatch.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <scenefx/types/fx/clipped_region.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

#define BORDER_WIDTH 2

bool shale_is_leaf(struct shale_node *n) {
	return n != NULL && n->first_child == NULL && n->second_child == NULL;
}

bool shale_is_first_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->first_child == n;
}

bool shale_is_second_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->second_child == n;
}

static int clamp_int(int v, int min, int max) {
	if (v < min) {
		return min;
	}
	if (v > max) {
		return max;
	}
	return v;
}

static int max_int(int a, int b) {
	if (a > b) {
		return a;
	}
	return b;
}

static int positive_or_one(int v) {
	if (v > 0) {
		return v;
	}
	return 1;
}

static int positive_or_zero(int v) {
	if (v > 0) {
		return v;
	}
	return 0;
}

static void scene_rect_color_apply_opacity(float color[4], double opacity) {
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

static double desktop_effective_opacity(struct shale_server *server,
					struct shale_desktop *d) {
	if (server == NULL || !shale_config_get_bool_for_desktop(
				  server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	double opacity = shale_config_get_double_for_desktop(
	    server, d, "opacity.default", 1.0);
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

static int min_axis_size(struct shale_server *server, struct shale_desktop *d,
			 int basis, const char *pixel_key, int pixel_fallback,
			 const char *ratio_key, double ratio_fallback) {
	int px = shale_config_get_int_for_desktop(server, d, pixel_key,
						  pixel_fallback);
	double ratio = shale_config_get_double_for_desktop(server, d, ratio_key,
							   ratio_fallback);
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

static int min_layout_width(struct shale_server *server,
			    struct shale_desktop *d) {
	struct wlr_box basis = shale_desktop_layout_rect(d);
	return min_axis_size(server, d, basis.width, "layout.min_window_width",
			     80, "layout.min_window_width_ratio", 0.10);
}

static int min_layout_height(struct shale_server *server,
			     struct shale_desktop *d) {
	struct wlr_box basis = shale_desktop_layout_rect(d);
	return min_axis_size(server, d, basis.height,
			     "layout.min_window_height", 60,
			     "layout.min_window_height_ratio", 0.10);
}

static bool node_has_split_room(struct shale_server *server,
				struct shale_desktop *d,
				enum shale_split_type split_type,
				struct shale_node *n, int count) {
	if (n == NULL || !shale_is_leaf(n) || count < 2) {
		return false;
	}
	if (split_type == TYPE_VERTICAL) {
		return n->rectangle.width >=
		       min_layout_width(server, d) * count;
	}
	return n->rectangle.height >= min_layout_height(server, d) * count;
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

struct shale_node *shale_first_extrema(struct shale_node *n) {
	if (n == NULL) {
		return NULL;
	} else if (n->first_child == NULL) {
		return n;
	} else {
		return shale_first_extrema(n->first_child);
	}
}

struct shale_node *shale_second_extrema(struct shale_node *n) {
	if (n == NULL) {
		return NULL;
	} else if (n->second_child == NULL) {
		return n;
	} else {
		return shale_second_extrema(n->second_child);
	}
}

struct shale_node *shale_next_leaf(struct shale_node *n,
				   const struct shale_node *r) {
	if (n == NULL) {
		return NULL;
	}
	struct shale_node *p = n;
	while (shale_is_second_child(p) && p != r) {
		p = p->parent;
	}
	if (p == r) {
		return NULL;
	}
	return shale_first_extrema(p->parent->second_child);
}

struct shale_node *shale_prev_leaf(struct shale_node *n,
				   const struct shale_node *r) {
	if (n == NULL) {
		return NULL;
	}
	struct shale_node *p = n;
	while (shale_is_first_child(p) && p != r) {
		p = p->parent;
	}
	if (p == r) {
		return NULL;
	}
	return shale_second_extrema(p->parent->first_child);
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
		return 1;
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

void shale_circulate_leaves(struct shale_desktop *d,
			    enum shale_circulate_dir dir) {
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

	struct shale_node **leaves =
	    (struct shale_node **)shale_xcalloc(count, sizeof(*leaves));
	int i = 0;
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		leaves[i++] = n;
	}

	if (dir == CIRCULATE_FORWARD) {
		struct shale_toplevel *carry = leaves[count - 1]->client;
		for (int j = count - 1; j > 0; j--) {
			leaves[j]->client = leaves[j - 1]->client;
			if (leaves[j]->client != NULL) {
				leaves[j]->client->node = leaves[j];
			}
		}
		leaves[0]->client = carry;
		if (leaves[0]->client != NULL) {
			leaves[0]->client->node = leaves[0];
		}
	} else {
		struct shale_toplevel *carry = leaves[0]->client;
		for (int j = 0; j < count - 1; j++) {
			leaves[j]->client = leaves[j + 1]->client;
			if (leaves[j]->client != NULL) {
				leaves[j]->client->node = leaves[j];
			}
		}
		leaves[count - 1]->client = carry;
		if (leaves[count - 1]->client != NULL) {
			leaves[count - 1]->client->node = leaves[count - 1];
		}
	}

	free((void *)leaves);
}

static struct shale_node *make_node(struct shale_server *server) {
	struct shale_node *n = shale_xcalloc(1, sizeof(*n));
	n->split_ratio = shale_config_get_double(server, "split_ratio", 0.5);
	n->split_type = TYPE_VERTICAL;
	n->id = ++server->next_node_id;
	n->layer = LAYER_NORMAL;
	n->opacity = 1.0;
	return n;
}

static struct shale_node *chain_equal_splits(struct shale_server *server,
					     struct shale_node **leaves,
					     int index, int count,
					     enum shale_split_type split_type) {
	if (index == count - 1) {
		return leaves[index];
	}
	struct shale_node *c = make_node(server);
	c->split_type = split_type;
	c->split_ratio = 1.0 / (count - index);
	c->first_child = leaves[index];
	c->second_child =
	    chain_equal_splits(server, leaves, index + 1, count, split_type);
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

static enum shale_split_type insertion_split_type(struct shale_node *n) {
	if (n != NULL && n->presel != NULL) {
		if (n->presel->split_dir == DIR_EAST ||
		    n->presel->split_dir == DIR_WEST) {
			return TYPE_VERTICAL;
		}
		return TYPE_HORIZONTAL;
	}
	if (n != NULL && n->rectangle.width < n->rectangle.height) {
		return TYPE_HORIZONTAL;
	}
	return TYPE_VERTICAL;
}

static struct wlr_box default_floating_box(struct shale_server *server,
					   struct shale_toplevel *toplevel,
					   struct shale_desktop *d);
static struct wlr_box fit_box_to_bounds(struct wlr_box box,
					struct wlr_box bounds);

static void schedule_toplevel_frame(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->server == NULL) {
		return;
	}
	if (toplevel->server->outputs.next == NULL ||
	    toplevel->server->outputs.prev == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &toplevel->server->outputs, link) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

static struct shale_node *
first_splittable_leaf(struct shale_server *server, struct shale_desktop *d,
		      enum shale_split_type split_type) {
	if (d == NULL || d->root == NULL) {
		return NULL;
	}
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->client != NULL &&
		    node_has_split_room(server, d, split_type, n, 2)) {
			return n;
		}
	}
	return NULL;
}

static void emit_node_add(struct shale_server *server, struct shale_desktop *d,
			  struct shale_node *n) {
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

static void emit_node_remove(struct shale_server *server,
			     struct shale_desktop *d, uint32_t node_id) {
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

bool shale_tree_add_floating_toplevel_on_desktop(
    struct shale_server *server, struct shale_toplevel *toplevel,
    struct shale_desktop *d, struct wlr_box box, bool log_overflow) {
	if (server == NULL || toplevel == NULL || d == NULL ||
	    toplevel->node != NULL) {
		return false;
	}
	struct shale_node *n = make_node(server);
	if (n == NULL) {
		return false;
	}
	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	if (entry == NULL) {
		free(n);
		return false;
	}
	n->client = toplevel;
	n->state = NODE_FLOATING;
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
		shale_log_info(
		    "bsp: desktop 0x%x is full (min window size reached), "
		    "floating node 0x%x instead of tiling",
		    d->id, n->id);
	}

	struct shale_event e = {0};
	e.type = EVENT_NODE_STATE;
	if (d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	}
	e.desktop_id = d->id;
	e.node_id = n->id;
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
	    server, toplevel, d, default_floating_box(server, toplevel, d),
	    true);
}

static void destroy_queued_feedback(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	if (n->queued_fill != NULL) {
		wlr_scene_node_destroy(&n->queued_fill->node);
		n->queued_fill = NULL;
	}
	for (int i = 0; i < 4; i++) {
		if (n->queued_border[i] != NULL) {
			wlr_scene_node_destroy(&n->queued_border[i]->node);
			n->queued_border[i] = NULL;
		}
		if (n->queued_border_corner[i] != NULL) {
			wlr_scene_node_destroy(
			    &n->queued_border_corner[i]->node);
			n->queued_border_corner[i] = NULL;
		}
	}
}

static void update_feedback_corner_nodes(struct wlr_scene_rect *corner[4],
					 const struct wlr_box *r, int radius,
					 int bw, const float color[4]) {
	if (radius <= 0) {
		for (int i = 0; i < 4; i++) {
			if (corner[i] != NULL) {
				wlr_scene_node_set_enabled(&corner[i]->node,
							   false);
			}
		}
		return;
	}
	struct fx_corner_radii radii[4] = {
	    corner_radii_new(radius, 0, 0, 0),
	    corner_radii_new(0, radius, 0, 0),
	    corner_radii_new(0, 0, radius, 0),
	    corner_radii_new(0, 0, 0, radius),
	};
	struct clipped_region clips[4] = {
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	};
	int inner_radius = positive_or_zero(radius - bw);
	if (inner_radius > 0) {
		clips[0] = (struct clipped_region){
		    .area = {bw, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(inner_radius, 0, 0, 0),
		};
		clips[1] = (struct clipped_region){
		    .area = {0, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, inner_radius, 0, 0),
		};
		clips[2] = (struct clipped_region){
		    .area = {0, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, inner_radius, 0),
		};
		clips[3] = (struct clipped_region){
		    .area = {bw, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, 0, inner_radius),
		};
	}
	int x[4] = {r->x, r->x + r->width - radius, r->x + r->width - radius,
		    r->x};
	int y[4] = {r->y, r->y, r->y + r->height - radius,
		    r->y + r->height - radius};
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&corner[i]->node, true);
		wlr_scene_rect_set_color(corner[i], color);
		wlr_scene_rect_set_size(corner[i], radius, radius);
		wlr_scene_rect_set_corner_radii(corner[i], radii[i]);
		wlr_scene_rect_set_clipped_region(corner[i], clips[i]);
		wlr_scene_node_set_position(&corner[i]->node, x[i], y[i]);
		wlr_scene_node_raise_to_top(&corner[i]->node);
	}
}

struct shale_desktop *shale_node_owning_desktop(struct shale_server *server,
						struct shale_node *n) {
	if (n == NULL) {
		return NULL;
	}
	struct shale_node *top = n;
	while (top->parent != NULL) {
		top = top->parent;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			if (d->root == top) {
				return d;
			}
		}
	}
	return NULL;
}

/* The detached node survives, but its parent is freed and root can change. */
static void unlink_from_tree(struct shale_server *server,
			     struct shale_desktop *d, struct shale_node *n) {
	struct shale_node *p = n->parent;

	if (p == NULL) {
		d->root = NULL;
		d->focus = NULL;
		return;
	}

	struct shale_node *b = shale_brother_tree(n);
	struct shale_node *g = p->parent;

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
	free(p);

	if (d->focus == n) {
		d->focus = shale_first_extrema(b);
		if (d->focus == NULL) {
			d->focus = shale_history_last_node(n);
		}
	}
}

static void insert_node_into_tree(struct shale_server *server,
				  struct shale_desktop *d,
				  struct shale_node *n) {
	struct shale_node *f = d->focus;
	if (f == NULL) {
		f = d->root;
	}

	if (f == NULL) {
		d->root = n;
	} else {
		struct shale_node *c = make_node(server);
		struct shale_node *p = f->parent;
		bool f_was_first_child = shale_is_first_child(f);

		n->parent = c;
		f->parent = c;
		c->parent = p;

		if (f->presel != NULL) {
			c->split_ratio = f->presel->split_ratio;
			switch (f->presel->split_dir) {
			case DIR_WEST:
				c->split_type = TYPE_VERTICAL;
				c->first_child = n;
				c->second_child = f;
				break;
			case DIR_EAST:
				c->split_type = TYPE_VERTICAL;
				c->first_child = f;
				c->second_child = n;
				break;
			case DIR_NORTH:
				c->split_type = TYPE_HORIZONTAL;
				c->first_child = n;
				c->second_child = f;
				break;
			case DIR_SOUTH:
			default:
				c->split_type = TYPE_HORIZONTAL;
				c->first_child = f;
				c->second_child = n;
				break;
			}
			shale_presel_free(server, f);
		} else {
			if (f->rectangle.width >= f->rectangle.height) {
				c->split_type = TYPE_VERTICAL;
			} else {
				c->split_type = TYPE_HORIZONTAL;
			}
			c->first_child = f;
			c->second_child = n;
		}

		if (p != NULL) {
			if (f_was_first_child) {
				p->first_child = c;
			} else {
				p->second_child = c;
			}
		} else {
			d->root = c;
		}
	}

	d->focus = n;
	shale_tree_relayout_monitor(server, d->monitor);
}

void shale_tree_insert_toplevel_on_desktop(struct shale_server *server,
					   struct shale_toplevel *toplevel,
					   struct shale_desktop *d) {
	struct shale_node *f = d->focus;

	if (f != NULL && f->presel != NULL && f->presel->receptacle != NULL) {
		struct shale_node *ghost = f->presel->receptacle;
		f->presel->receptacle = NULL;
		shale_presel_free(server, f);

		ghost->client = toplevel;
		toplevel->node = ghost;
		d->focus = ghost;
		shale_tree_relayout_monitor(server, d->monitor);
		emit_node_add(server, d, ghost);
		return;
	}

	struct shale_node *slot = first_accepting_empty_leaf(d);
	if (slot != NULL) {
		destroy_queued_feedback(slot);
		slot->client = toplevel;
		slot->accepts_next_client = false;
		toplevel->node = slot;
		d->focus = slot;
		shale_tree_relayout_monitor(server, d->monitor);
		emit_node_add(server, d, slot);
		return;
	}

	if (f != NULL && shale_is_leaf(f) && f->client == NULL &&
	    d->root == f) {
		f->client = toplevel;
		toplevel->node = f;
		shale_tree_relayout_monitor(server, d->monitor);
		emit_node_add(server, d, f);
		return;
	}

	if (f != NULL &&
	    !node_has_split_room(server, d, insertion_split_type(f), f, 2)) {
		struct shale_node *s =
		    first_splittable_leaf(server, d, insertion_split_type(f));
		if (s != NULL) {
			d->focus = s;
		} else {
			insert_floating_toplevel_on_desktop(server, toplevel,
							    d);
			return;
		}
	}

	struct shale_node *n = make_node(server);
	n->client = toplevel;
	toplevel->node = n;
	insert_node_into_tree(server, d, n);
	emit_node_add(server, d, n);
}

void shale_tree_insert_toplevel(struct shale_server *server,
				struct shale_toplevel *toplevel) {
	shale_tree_insert_toplevel_on_desktop(server, toplevel,
					      shale_focused_desktop(server));
}

void shale_tree_remove_toplevel(struct shale_server *server,
				struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}

	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	bool removed_focus = d->focus == n;
	uint32_t removed_id = n->id;
	unlink_from_tree(server, d, n);
	shale_history_remove(n);

	shale_presel_free(server, n);
	free(n);
	toplevel->node = NULL;

	emit_node_remove(server, d, removed_id);
	shale_tree_relayout_monitor(server, d->monitor);
	if (removed_focus && d->monitor != NULL && d->monitor->desk == d &&
	    d->focus != NULL && d->focus->client != NULL) {
		shale_focus_toplevel(d->focus->client,
				     shale_toplevel_surface(d->focus->client));
	}
}

bool shale_tree_detach_toplevel(struct shale_server *server,
				struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return false;
	}

	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	n->saved_geometry = n->rectangle;
	unlink_from_tree(server, d, n);
	n->parent = NULL;
	n->first_child = NULL;
	n->second_child = NULL;

	shale_tree_relayout_monitor(server, d->monitor);
	return true;
}

bool shale_tree_float_toplevel(struct shale_server *server,
			       struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return false;
	}
	if (n->state == NODE_FLOATING) {
		return true;
	}

	struct shale_desktop *owner = shale_node_owning_desktop(server, n);
	shale_tree_detach_toplevel(server, toplevel);
	n->state = NODE_FLOATING;
	if (owner == NULL) {
		owner = shale_focused_desktop(server);
	}
	struct wlr_box box = default_floating_box(server, toplevel, owner);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, false);
	shale_effects_apply_toplevel(toplevel);

	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;
	entry->desktop = owner;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	shale_scene_restack(server);
	return true;
}

void shale_tree_remove_floating_toplevel(struct shale_server *server,
					 struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return;
	}
	if (toplevel->floating_entry != NULL) {
		wl_list_remove(&toplevel->floating_entry->link);
		free(toplevel->floating_entry);
		toplevel->floating_entry = NULL;
	}
	uint32_t removed_id = toplevel->node->id;
	shale_history_remove(toplevel->node);
	shale_presel_free(server, toplevel->node);
	free(toplevel->node);
	toplevel->node = NULL;

	emit_node_remove(server, shale_focused_desktop(server), removed_id);
}

void shale_tree_insert_receptacle(struct shale_server *server) {
	struct shale_node *n = make_node(server);
	insert_node_into_tree(server, shale_focused_desktop(server), n);
}

bool shale_tree_insert_void(struct shale_server *server,
			    struct shale_node *target) {
	struct shale_desktop *d = shale_focused_desktop(server);
	if (target != NULL) {
		d = shale_node_owning_desktop(server, target);
	}
	if (d == NULL) {
		return false;
	}
	struct shale_node *prev_focus = d->focus;
	if (target != NULL) {
		d->focus = target;
	}
	struct shale_node *n = make_node(server);
	insert_node_into_tree(server, d, n);
	d->focus = n;
	if (prev_focus != NULL) {
		d->focus = prev_focus;
	}
	return true;
}

bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_node *target, int count) {
	if (target == NULL || !shale_is_leaf(target) || count < 2 ||
	    target->state == NODE_FLOATING ||
	    target->state == NODE_FULLSCREEN) {
		return false;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, target);
	if (d == NULL) {
		return false;
	}

	shale_presel_free(server, target);
	struct shale_node *old_parent = target->parent;
	bool was_first = shale_is_first_child(target);
	struct shale_node **leaves =
	    (struct shale_node **)shale_xcalloc(count, sizeof(*leaves));
	if (leaves == NULL) {
		return false;
	}

	bool target_first = dir == DIR_EAST || dir == DIR_SOUTH;
	int target_index = count - 1;
	if (target_first) {
		target_index = 0;
	}
	for (int i = 0; i < count; i++) {
		if (i == target_index) {
			leaves[i] = target;
		} else {
			leaves[i] = make_node(server);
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
	struct shale_node *subtree =
	    chain_equal_splits(server, leaves, 0, count, split_type);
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

void shale_tree_merge_desktops(struct shale_server *server,
			       struct shale_desktop *dest,
			       struct shale_desktop *src) {
	if (dest == NULL || src == NULL || src->root == NULL) {
		return;
	}
	if (dest->root == NULL) {
		dest->root = src->root;
		dest->focus = src->focus;
		src->root = NULL;
		src->focus = NULL;
		shale_tree_relayout_monitor(server, dest->monitor);
		return;
	}

	struct shale_node *c = make_node(server);
	if (dest->root->rectangle.width >= dest->root->rectangle.height) {
		c->split_type = TYPE_VERTICAL;
	} else {
		c->split_type = TYPE_HORIZONTAL;
	}
	c->split_ratio = 0.5;
	c->first_child = dest->root;
	c->second_child = src->root;
	c->first_child->parent = c;
	c->second_child->parent = c;
	dest->root = c;
	dest->focus = shale_first_extrema(src->root);
	if (src->focus != NULL) {
		dest->focus = src->focus;
	}
	src->root = NULL;
	src->focus = NULL;
	shale_tree_relayout_monitor(server, dest->monitor);
}

bool shale_tree_reattach_toplevel_on_desktop(struct shale_server *server,
					     struct shale_toplevel *toplevel,
					     struct shale_desktop *desktop) {
	struct shale_node *n = toplevel->node;
	if (n == NULL || desktop == NULL) {
		return false;
	}

	insert_node_into_tree(server, desktop, n);
	bool visible =
	    desktop->monitor != NULL && desktop->monitor->desk == desktop;
	if (toplevel->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node,
					   visible);
	}
	return true;
}

bool shale_tree_reattach_toplevel(struct shale_server *server,
				  struct shale_toplevel *toplevel) {
	return shale_tree_reattach_toplevel_on_desktop(
	    server, toplevel, shale_focused_desktop(server));
}

bool shale_tree_move_toplevel_to_desktop(struct shale_server *server,
					 struct shale_toplevel *toplevel,
					 struct shale_desktop *dest) {
	struct shale_node *n = toplevel->node;
	if (n == NULL || dest == NULL) {
		return false;
	}

	struct shale_floating_entry *floating = toplevel->floating_entry;
	struct shale_desktop *src = floating != NULL
					? floating->desktop
					: shale_node_owning_desktop(server, n);
	if (src == NULL) {
		return false;
	}
	if (src == dest) {
		return true;
	}

	if (floating != NULL) {
		floating->desktop = dest;
		struct wlr_box box = n->rectangle;
		struct wlr_box src_box = shale_desktop_layout_rect(src);
		struct wlr_box dest_box = shale_desktop_layout_rect(dest);
		box.x += dest_box.x - src_box.x;
		box.y += dest_box.y - src_box.y;
		box = n->state == NODE_FULLSCREEN
			  ? shale_desktop_full_rect(dest)
			  : fit_box_to_bounds(box, dest_box);
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
		shale_border_update(
		    toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
		bool visible = dest->monitor != NULL &&
			       dest->monitor->desk == dest &&
			       !(n->flags & NODE_FLAG_HIDDEN);
		if (toplevel->scene_tree != NULL) {
			wlr_scene_node_set_enabled(&toplevel->scene_tree->node,
						   visible);
		}
		shale_scene_restack(server);
		return true;
	}

	shale_presel_free(server, n);
	unlink_from_tree(server, src, n);
	n->parent = NULL;
	n->first_child = NULL;
	n->second_child = NULL;
	shale_tree_relayout_monitor(server, src->monitor);

	insert_node_into_tree(server, dest, n);

	bool visible = dest->monitor != NULL && dest->monitor->desk == dest;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, visible);

	shale_tree_relayout_monitor(server, dest->monitor);
	return true;
}

struct shale_node *shale_tree_find_node(struct shale_server *server,
					uint32_t id) {
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			for (struct shale_node *n =
				 shale_first_extrema(d->root);
			     n != NULL; n = shale_next_leaf(n, d->root)) {
				if (n->id == id) {
					return n;
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL &&
		    entry->toplevel->node->id == id) {
			return entry->toplevel->node;
		}
	}
	return NULL;
}

void shale_tree_for_each_leaf(struct shale_node *root,
			      void (*fn)(struct shale_node *n, void *data),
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

static double clamp_opacity(double opacity) {
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

static struct shale_desktop *
config_desktop_for_node(struct shale_server *server, struct shale_node *n) {
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d != NULL) {
		return d;
	}
	return shale_focused_desktop(server);
}

static bool node_in_borderless_monocle(struct shale_server *server,
				       struct shale_node *n) {
	/* Floating nodes never inherit monocle border policy from focus. */
	if (n->state == NODE_FLOATING) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return d != NULL && d->layout == DESKTOP_MONOCLE &&
	       shale_config_get_bool_for_desktop(server, d,
						 "borderless_monocle", true);
}

/* Explicit border rules take precedence over the client's Motif preference.
 * Keep the preference separate from NODE_FLAG_BORDERLESS so an IPC borderless
 * flag remains independently effective and hint changes cannot erase it. */
bool shale_toplevel_server_decorations(struct shale_toplevel *top) {
	if (!top) {
		return false;
	}
	if (!top->xwayland_surface) {
		return true;
	}
	char value[32];
	if (shale_rule_match_option(top->server, top, "border", value,
				    sizeof(value))) {
		if (!strcmp(value, "true") || !strcmp(value, "on") ||
		    !strcmp(value, "1")) {
			return true;
		}
		if (!strcmp(value, "false") || !strcmp(value, "off") ||
		    !strcmp(value, "0")) {
			return false;
		}
	}
	return !top->xwayland_surface ||
	       !(top->xwayland_surface->decorations &
		 WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER);
}

int shale_toplevel_border_width(struct shale_toplevel *toplevel) {
	struct shale_node *n = NULL;
	if (toplevel != NULL) {
		n = toplevel->node;
	}
	if (n == NULL || !shale_toplevel_server_decorations(toplevel) ||
	    node_in_borderless_monocle(toplevel->server, n) ||
	    n->state == NODE_FULLSCREEN ||
	    (n->flags & NODE_FLAG_BORDERLESS) != 0) {
		return 0;
	}
	struct shale_desktop *d = config_desktop_for_node(toplevel->server, n);
	int bw = shale_config_get_int_for_desktop(toplevel->server, d,
						  "border_width", BORDER_WIDTH);
	return positive_or_zero(bw);
}

static double clamp_ratio(double ratio, double fallback) {
	if (ratio <= 0.0 || ratio > 1.0) {
		return fallback;
	}
	return ratio;
}

static struct wlr_box fit_box_to_bounds(struct wlr_box box,
					struct wlr_box bounds) {
	if (box.width > bounds.width) {
		box.width = bounds.width;
	}
	if (box.height > bounds.height) {
		box.height = bounds.height;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	if (box.x < bounds.x) {
		box.x = bounds.x;
	}
	if (box.y < bounds.y) {
		box.y = bounds.y;
	}
	if (box.x + box.width > bounds.x + bounds.width) {
		box.x = bounds.x + bounds.width - box.width;
	}
	if (box.y + box.height > bounds.y + bounds.height) {
		box.y = bounds.y + bounds.height - box.height;
	}
	return box;
}

static struct wlr_box floating_bounds(struct shale_server *server,
				      struct shale_toplevel *toplevel) {
	struct shale_monitor *m = shale_toplevel_monitor(server, toplevel);
	if (m != NULL) {
		return m->rectangle;
	}
	return shale_desktop_layout_rect(shale_focused_desktop(server));
}

static struct wlr_box default_floating_box(struct shale_server *server,
					   struct shale_toplevel *toplevel,
					   struct shale_desktop *d) {
	struct wlr_box bounds = floating_bounds(server, toplevel);
	if (d != NULL) {
		bounds = shale_desktop_layout_rect(d);
	}
	double width_ratio =
	    clamp_ratio(shale_config_get_double_for_desktop(
			    server, d, "floating.width_ratio", 0.5),
			0.5);
	double height_ratio =
	    clamp_ratio(shale_config_get_double_for_desktop(
			    server, d, "floating.height_ratio", 0.6),
			0.6);
	int width = (int)((double)bounds.width * width_ratio);
	int height = (int)((double)bounds.height * height_ratio);
	struct wlr_box box = {
	    .x = bounds.x + (bounds.width - width) / 2,
	    .y = bounds.y + (bounds.height - height) / 2,
	    .width = width,
	    .height = height,
	};
	return fit_box_to_bounds(box, bounds);
}

static void apply_outer_box_with_border(struct shale_toplevel *toplevel,
					struct wlr_box box, int bw) {
	if (toplevel == NULL || toplevel->node == NULL ||
	    toplevel->scene_tree == NULL) {
		return;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	if (bw < 0) {
		bw = 0;
	}
	bool box_changed = toplevel->has_outer_box &&
			   (toplevel->last_outer_box.x != box.x ||
			    toplevel->last_outer_box.y != box.y ||
			    toplevel->last_outer_box.width != box.width ||
			    toplevel->last_outer_box.height != box.height);
	bool animate = box_changed;
	if (animate) {
		struct shale_animation_effect legacy =
		    shale_node_effective_animation(toplevel->server,
						   toplevel->node);
		bool resized = box.width != toplevel->last_outer_box.width ||
			       box.height != toplevel->last_outer_box.height;
		int legacy_duration = legacy.move;
		if (resized) {
			legacy_duration = legacy.resize;
		}
		struct shale_anim_kind_spec spec = shale_animation_resolve(
		    SHALE_ANIM_KIND_GEOMETRY, toplevel, legacy_duration);
		if (spec.duration_ms > 0 &&
		    (spec.tracks & SHALE_ANIM_TRACK_SCALE)) {
			/* Retarget from current rendered geometry to avoid
			 * snapping. */
			struct wlr_box from =
			    shale_toplevel_current_animated_box(
				toplevel, toplevel->last_outer_box);
			shale_toplevel_start_geometry_animation(
			    toplevel, from, box, spec.duration_ms, spec.curve);
		} else {
			animate = false;
		}
	}

	shale_xwayland_frame_extents(toplevel, bw);
	toplevel->applied_border_width = bw;
	toplevel->node->rectangle = box;
	int width = positive_or_one(box.width - bw * 2);
	int height = positive_or_one(box.height - bw * 2);
	if (!animate) {
		wlr_scene_node_set_position(&toplevel->scene_tree->node,
					    box.x + bw, box.y + bw);
	}
	bool is_tiled_state = toplevel->node->state == NODE_TILED ||
			      toplevel->node->state == NODE_PSEUDO_TILED ||
			      toplevel->node->state == NODE_FULLSCREEN;
	if (toplevel->xdg_toplevel != NULL) {
		uint32_t want_tiled_edges =
		    is_tiled_state ? (WLR_EDGE_TOP | WLR_EDGE_BOTTOM |
				      WLR_EDGE_LEFT | WLR_EDGE_RIGHT)
				   : WLR_EDGE_NONE;
		if (toplevel->last_tiled_edges_sent !=
		    (int32_t)want_tiled_edges) {
			wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel,
						   want_tiled_edges);
			toplevel->last_tiled_edges_sent =
			    (int32_t)want_tiled_edges;
		}
	}
	if (is_tiled_state) {
		shale_toplevel_request_tiled_size(toplevel, width, height);
	} else {
		shale_toplevel_set_size(toplevel, width, height);
	}
	schedule_toplevel_frame(toplevel);
	toplevel->last_outer_box = box;
	toplevel->has_outer_box = true;
	if (toplevel->node->state == NODE_FLOATING) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL && surface->current.width > 0 &&
		    surface->current.height > 0) {
			toplevel->last_synced_content_w =
			    surface->current.width;
			toplevel->last_synced_content_h =
			    surface->current.height;
		}
	}
}

void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel,
				    struct wlr_box box) {
	apply_outer_box_with_border(toplevel, box,
				    shale_toplevel_border_width(toplevel));
}

void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel,
					      struct wlr_box box) {
	if (toplevel != NULL) {
		toplevel->anim.active = false;
		toplevel->has_outer_box = false;
	}
	shale_toplevel_apply_outer_box(toplevel, box);
}

void shale_floating_update_desktop(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->server == NULL ||
	    toplevel->node == NULL || toplevel->floating_entry == NULL ||
	    toplevel->node->state != NODE_FLOATING) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct wlr_box box = toplevel->node->rectangle;
	struct shale_monitor *monitor = shale_monitor_at(
	    server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	if (monitor == NULL || monitor->desk == NULL) {
		return;
	}
	toplevel->floating_entry->desktop = monitor->desk;
	if (server->focused_toplevel == toplevel) {
		server->mon = monitor;
	}
}

double shale_node_effective_opacity(struct shale_server *server,
				    struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 1.0;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "opacity.enabled",
					       true)) {
		return 1.0;
	}
	if (n->opacity_override) {
		return clamp_opacity(n->opacity);
	}
	return clamp_opacity(shale_config_get_double_for_desktop(
	    server, d, "opacity.default", 1.0));
}

int shale_node_effective_corner_radius(struct shale_server *server,
				       struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 0;
	}
	if (node_in_borderless_monocle(server, n) ||
	    n->state == NODE_FULLSCREEN) {
		return 0;
	}
	if (n->corner_radius_override) {
		return positive_or_zero(n->corner_radius);
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	int radius =
	    shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	return positive_or_zero(radius);
}

bool shale_node_blur_excluded(struct shale_server *server,
			      struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "blur.enabled",
					       false)) {
		return false;
	}
	if (!n->blur) {
		return false;
	}
	const char *exclude =
	    shale_config_get_for_desktop(server, d, "blur.exclude");
	if (exclude == NULL || exclude[0] == '\0' || n->client == NULL) {
		return false;
	}
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", exclude);
	for (char *tok = strtok(buf, ", \t"); tok != NULL;
	     tok = strtok(NULL, ", \t")) {
		char *value = strchr(tok, '=');
		const char *subject = shale_toplevel_app_id(n->client);
		if (value != NULL) {
			*value++ = '\0';
			if (strcmp(tok, "app_id") == 0 ||
			    strcmp(tok, "class") == 0) {
				subject = shale_toplevel_app_id(n->client);
			} else if (strcmp(tok, "instance") == 0) {
				subject = shale_toplevel_instance(n->client);
			} else if (strcmp(tok, "title") == 0) {
				subject = shale_toplevel_title(n->client);
			} else {
				continue;
			}
		} else {
			value = tok;
		}
		if (subject == NULL) {
			subject = "";
		}
		if (fnmatch(value, subject, 0) == 0) {
			return true;
		}
	}
	return false;
}

bool shale_node_effective_blur(struct shale_server *server,
			       struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "blur.enabled",
					       false)) {
		return false;
	}
	if (!n->blur) {
		return false;
	}
	return !shale_node_blur_excluded(server, n);
}

bool shale_node_effective_blur_xray(struct shale_server *server,
				    struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	if (n->blur_xray_override) {
		return n->blur_xray;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return shale_config_get_bool_for_desktop(server, d, "blur.xray", false);
}

bool shale_node_effective_blur_ignore_transparent(struct shale_server *server,
						  struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	if (n->blur_ignore_transparent_override) {
		return n->blur_ignore_transparent;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return shale_config_get_bool_for_desktop(
	    server, d, "blur.ignore_transparent", false);
}

double shale_node_effective_dim_inactive(struct shale_server *server,
					 struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 0.0;
	}
	if (n->dim_inactive_override) {
		return clamp_opacity(n->dim_inactive);
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return clamp_opacity(shale_config_get_double_for_desktop(
	    server, d, "dim_inactive.default", 0.0));
}

static struct shale_desktop *
config_desktop_for_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->node != NULL) {
		return config_desktop_for_node(toplevel->server,
					       toplevel->node);
	}
	return shale_focused_desktop(toplevel->server);
}

double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 1.0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_opacity(toplevel->server,
						    toplevel->node);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	if (!shale_config_get_bool_for_desktop(toplevel->server, d,
					       "opacity.enabled", true)) {
		return 1.0;
	}
	if (toplevel->opacity_override) {
		return clamp_opacity(toplevel->opacity);
	}
	return clamp_opacity(shale_config_get_double_for_desktop(
	    toplevel->server, d, "opacity.default", 1.0));
}

int shale_toplevel_effective_corner_radius(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_corner_radius(toplevel->server,
							  toplevel->node);
	}
	if (toplevel->corner_radius_override) {
		return positive_or_zero(toplevel->corner_radius);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	int radius = shale_config_get_int_for_desktop(toplevel->server, d,
						      "corner.radius", 0);
	return positive_or_zero(radius);
}

bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur(toplevel->server,
						 toplevel->node);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d,
						 "blur.enabled", false) &&
	       toplevel->blur_override;
}

bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur_xray(toplevel->server,
						      toplevel->node);
	}
	if (toplevel->blur_xray_override) {
		return toplevel->blur_xray;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d,
						 "blur.xray", false);
}

bool shale_toplevel_effective_blur_ignore_transparent(
    struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur_ignore_transparent(
		    toplevel->server, toplevel->node);
	}
	if (toplevel->blur_ignore_transparent_override) {
		return toplevel->blur_ignore_transparent;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(
	    toplevel->server, d, "blur.ignore_transparent", false);
}

double shale_toplevel_effective_dim_inactive(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0.0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_dim_inactive(toplevel->server,
							 toplevel->node);
	}
	if (toplevel->dim_inactive_override) {
		return clamp_opacity(toplevel->dim_inactive);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return clamp_opacity(shale_config_get_double_for_desktop(
	    toplevel->server, d, "dim_inactive.default", 0.0));
}

bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL &&
	    toplevel->node->state == NODE_FULLSCREEN) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d,
						 "shadow.enabled", false);
}

static int clamp_duration(int duration) { return positive_or_zero(duration); }

struct shale_animation_effect
shale_node_effective_animation(struct shale_server *server,
			       struct shale_node *n) {
	struct shale_animation_effect animation = {0};
	if (server == NULL || n == NULL) {
		return animation;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	animation.window_open = clamp_duration(shale_config_get_int_for_desktop(
	    server, d, "animation.window_open", 0));
	animation.window_close =
	    clamp_duration(shale_config_get_int_for_desktop(
		server, d, "animation.window_close", 0));
	animation.move = clamp_duration(
	    shale_config_get_int_for_desktop(server, d, "animation.move", 0));
	animation.resize = clamp_duration(
	    shale_config_get_int_for_desktop(server, d, "animation.resize", 0));
	animation.workspace = clamp_duration(shale_config_get_int_for_desktop(
	    server, d, "animation.workspace", 0));
	return animation;
}

static bool box_eq(struct wlr_box a, struct wlr_box b) {
	return a.x == b.x && a.y == b.y && a.width == b.width &&
	       a.height == b.height;
}

static void emit_node_geometry_if_changed(struct shale_server *server,
					  struct shale_node *n,
					  struct wlr_box old_rect,
					  struct wlr_box new_rect) {
	if (n->client == NULL || box_eq(old_rect, new_rect)) {
		return;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	struct shale_event e = {0};
	e.type = EVENT_NODE_GEOMETRY;
	if (d != NULL && d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	}
	if (d != NULL) {
		e.desktop_id = d->id;
	}
	e.node_id = n->id;
	e.geometry = new_rect;
	shale_ipc_emit(server, &e);
}

enum {
	LAYOUT_EDGE_LEFT = 1 << 0,
	LAYOUT_EDGE_RIGHT = 1 << 1,
	LAYOUT_EDGE_TOP = 1 << 2,
	LAYOUT_EDGE_BOTTOM = 1 << 3,
};

static void apply_layout_edges(struct shale_server *server,
			       struct shale_node *n, struct wlr_box rect,
			       unsigned edges) {
	if (n == NULL) {
		return;
	}

	if (shale_is_leaf(n)) {
		struct shale_desktop *d = config_desktop_for_node(server, n);
		int outer = shale_config_get_int_for_desktop(server, d,
							     "window_gap", 0);
		int inner = shale_config_get_int_for_desktop(
		    server, d, "window_gap_inner", 0);
		int bw = shale_config_get_int_for_desktop(server, d,
							  "border_width", 2);
		int gap_left = inner / 2;
		if (edges & LAYOUT_EDGE_LEFT) {
			gap_left = outer;
		}
		int gap_right = inner / 2;
		if (edges & LAYOUT_EDGE_RIGHT) {
			gap_right = outer;
		}
		int gap_top = inner / 2;
		if (edges & LAYOUT_EDGE_TOP) {
			gap_top = outer;
		}
		int gap_bottom = inner / 2;
		if (edges & LAYOUT_EDGE_BOTTOM) {
			gap_bottom = outer;
		}
		int w = positive_or_one(rect.width - gap_left - gap_right);
		int h = positive_or_one(rect.height - gap_top - gap_bottom);
		struct wlr_box inset = {rect.x + gap_left, rect.y + gap_top, w,
					h};
		struct wlr_box old_rect = n->rectangle;
		n->rectangle = inset;
		emit_node_geometry_if_changed(server, n, old_rect, inset);
		if (n->client == NULL) {
			return;
		}
		struct shale_toplevel *toplevel = n->client;
		apply_outer_box_with_border(toplevel, inset, bw);
		return;
	}

	n->rectangle = rect;
	struct wlr_box first_rect, second_rect;
	unsigned first_edges, second_edges;
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (n->split_type == TYPE_VERTICAL) {
		int min_width = min_layout_width(server, d);
		int fence = (int)(rect.width * n->split_ratio);
		if (rect.width >= min_width * 2) {
			fence =
			    clamp_int(fence, min_width, rect.width - min_width);
		}
		first_rect =
		    (struct wlr_box){rect.x, rect.y, fence, rect.height};
		second_rect = (struct wlr_box){rect.x + fence, rect.y,
					       rect.width - fence, rect.height};
		first_edges = edges & ~LAYOUT_EDGE_RIGHT;
		second_edges = edges & ~LAYOUT_EDGE_LEFT;
	} else {
		int min_height = min_layout_height(server, d);
		int fence = (int)(rect.height * n->split_ratio);
		if (rect.height >= min_height * 2) {
			fence = clamp_int(fence, min_height,
					  rect.height - min_height);
		}
		first_rect =
		    (struct wlr_box){rect.x, rect.y, rect.width, fence};
		second_rect = (struct wlr_box){rect.x, rect.y + fence,
					       rect.width, rect.height - fence};
		first_edges = edges & ~LAYOUT_EDGE_BOTTOM;
		second_edges = edges & ~LAYOUT_EDGE_TOP;
	}
	apply_layout_edges(server, n->first_child, first_rect, first_edges);
	apply_layout_edges(server, n->second_child, second_rect, second_edges);
}

void shale_apply_layout(struct shale_server *server, struct shale_node *n,
			struct wlr_box rect) {
	apply_layout_edges(server, n, rect,
			   LAYOUT_EDGE_LEFT | LAYOUT_EDGE_RIGHT |
			       LAYOUT_EDGE_TOP | LAYOUT_EDGE_BOTTOM);
}

struct relayout_ctx {
	struct shale_server *server;
	struct shale_desktop *d;
};

static void monocle_leaf(struct shale_node *n, void *data) {
	struct relayout_ctx *ctx = data;
	struct shale_server *server = ctx->server;
	bool gapless = shale_config_get_bool_for_desktop(
	    server, ctx->d, "gapless_monocle", true);
	bool borderless = shale_config_get_bool_for_desktop(
	    server, ctx->d, "borderless_monocle", true);
	int gap = 0;
	if (!gapless) {
		gap = shale_config_get_int_for_desktop(server, ctx->d,
						       "window_gap", 0);
	}
	int bw = 0;
	if (!borderless) {
		bw = shale_config_get_int_for_desktop(server, ctx->d,
						      "border_width", 2);
	}
	struct wlr_box rect = shale_desktop_layout_rect(ctx->d);
	int w = positive_or_one(rect.width - gap * 2);
	int h = positive_or_one(rect.height - gap * 2);
	struct wlr_box inset = {rect.x + gap, rect.y + gap, w, h};
	struct wlr_box old_rect = n->rectangle;
	n->rectangle = inset;
	emit_node_geometry_if_changed(server, n, old_rect, inset);
	if (n->client == NULL) {
		return;
	}
	apply_outer_box_with_border(n->client, inset, bw);
}

static int feedback_corner_radius(struct shale_server *server,
				  struct shale_desktop *d,
				  struct shale_isize size) {
	int w = size.width, h = size.height;
	int radius =
	    shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	if (radius < 0) {
		radius = 0;
	}
	if (radius > w / 2) {
		radius = w / 2;
	}
	if (radius > h / 2) {
		radius = h / 2;
	}
	return radius;
}

static void update_queued_feedback(struct shale_server *server,
				   struct shale_desktop *d,
				   struct shale_node *n) {
	if (n == NULL || !n->accepts_next_client || n->client != NULL ||
	    server->scene == NULL) {
		destroy_queued_feedback(n);
		return;
	}
	struct wlr_box r = n->rectangle;
	int w = positive_or_one(r.width);
	int h = positive_or_one(r.height);

	float outline_color[4];
	shale_config_get_color_for_desktop(server, d, "presel_feedback_color",
					   outline_color);
	double feedback_opacity = desktop_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, feedback_opacity);
	double fill_alpha = shale_config_get_double_for_desktop(
	    server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    (float)(fill_alpha * feedback_opacity),
	};

	int bw = shale_config_get_int_for_desktop(server, d, "border_width",
						  BORDER_WIDTH);
	if (bw <= 0) {
		bw = BORDER_WIDTH;
	}
	if (bw * 2 > w) {
		bw = positive_or_one(w / 2);
	}
	if (bw * 2 > h) {
		int half_h = h / 2;
		if (half_h > 0) {
			bw = half_h;
		}
	}

	if (n->queued_fill == NULL) {
		n->queued_fill = wlr_scene_rect_create(
		    shale_fx_layer(server, SHALE_FX_UI), 0, 0, fill_color);
		n->queued_fill->accepts_input = false;
		for (int i = 0; i < 4; i++) {
			n->queued_border[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0,
			    outline_color);
			n->queued_border[i]->accepts_input = false;
			n->queued_border_corner[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0,
			    outline_color);
			n->queued_border_corner[i]->accepts_input = false;
		}
	}

	wlr_scene_rect_set_color(n->queued_fill, fill_color);
	wlr_scene_rect_set_size(n->queued_fill, w, h);
	wlr_scene_node_set_position(&n->queued_fill->node, r.x, r.y);
	wlr_scene_node_raise_to_top(&n->queued_fill->node);

	int radius =
	    feedback_corner_radius(server, d, (struct shale_isize){w, h});
	wlr_scene_rect_set_corner_radius(n->queued_fill, radius);
	int horizontal_x = r.x;
	int horizontal_w = w;
	int vertical_y = r.y + bw;
	int vertical_h = h - bw * 2;
	if (radius > 0) {
		horizontal_x = r.x + radius;
		horizontal_w = w - radius * 2;
		vertical_y = r.y + radius;
		vertical_h = h - radius * 2;
	}
	if (horizontal_w < 1) {
		horizontal_w = 1;
	}
	if (vertical_h < 1) {
		vertical_h = 1;
	}

	wlr_scene_rect_set_color(n->queued_border[0], outline_color);
	wlr_scene_rect_set_size(n->queued_border[0], horizontal_w, bw);
	wlr_scene_node_set_position(&n->queued_border[0]->node, horizontal_x,
				    r.y);
	wlr_scene_rect_set_color(n->queued_border[1], outline_color);
	wlr_scene_rect_set_size(n->queued_border[1], horizontal_w, bw);
	wlr_scene_node_set_position(&n->queued_border[1]->node, horizontal_x,
				    r.y + h - bw);
	wlr_scene_rect_set_color(n->queued_border[2], outline_color);
	wlr_scene_rect_set_size(n->queued_border[2], bw, vertical_h);
	wlr_scene_node_set_position(&n->queued_border[2]->node, r.x,
				    vertical_y);
	wlr_scene_rect_set_color(n->queued_border[3], outline_color);
	wlr_scene_rect_set_size(n->queued_border[3], bw, vertical_h);
	wlr_scene_node_set_position(&n->queued_border[3]->node, r.x + w - bw,
				    vertical_y);
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&n->queued_border[i]->node,
					   n->queued_fill->node.enabled);
		wlr_scene_node_raise_to_top(&n->queued_border[i]->node);
	}
	update_feedback_corner_nodes(n->queued_border_corner, &r, radius, bw,
				     outline_color);
}

static void raise_leaf_feedback(struct shale_node *n, void *data) {
	(void)data;
	if (n->queued_fill != NULL) {
		wlr_scene_node_raise_to_top(&n->queued_fill->node);
	}
	for (int i = 0; i < 4; i++) {
		if (n->queued_border[i] != NULL) {
			wlr_scene_node_raise_to_top(&n->queued_border[i]->node);
		}
		if (n->queued_border_corner[i] != NULL) {
			wlr_scene_node_raise_to_top(
			    &n->queued_border_corner[i]->node);
		}
	}
	if (n->presel != NULL) {
		if (n->presel->fill != NULL) {
			wlr_scene_node_raise_to_top(&n->presel->fill->node);
		}
		for (int i = 0; i < 4; i++) {
			if (n->presel->border[i] != NULL) {
				wlr_scene_node_raise_to_top(
				    &n->presel->border[i]->node);
			}
			if (n->presel->border_corner[i] != NULL) {
				wlr_scene_node_raise_to_top(
				    &n->presel->border_corner[i]->node);
			}
		}
	}
}

static void raise_all_feedback(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(d->root, raise_leaf_feedback,
						 NULL);
		}
	}
}

static void feedback_set_visible_leaf(struct shale_node *n, void *data) {
	bool visible = *(bool *)data;
	if (n->queued_fill != NULL) {
		wlr_scene_node_set_enabled(&n->queued_fill->node, visible);
	}
	for (int i = 0; i < 4; i++) {
		if (n->queued_border[i] != NULL) {
			wlr_scene_node_set_enabled(&n->queued_border[i]->node,
						   visible);
		}
		if (n->queued_border_corner[i] != NULL) {
			wlr_scene_node_set_enabled(
			    &n->queued_border_corner[i]->node, visible);
		}
	}
	if (n->presel != NULL) {
		if (n->presel->fill != NULL) {
			wlr_scene_node_set_enabled(&n->presel->fill->node,
						   visible);
		}
		for (int i = 0; i < 4; i++) {
			if (n->presel->border[i] != NULL) {
				wlr_scene_node_set_enabled(
				    &n->presel->border[i]->node, visible);
			}
			if (n->presel->border_corner[i] != NULL) {
				wlr_scene_node_set_enabled(
				    &n->presel->border_corner[i]->node,
				    visible);
			}
		}
	}
}

void shale_desktop_feedback_set_visible(struct shale_desktop *d, bool visible) {
	if (d == NULL || d->root == NULL) {
		return;
	}
	shale_tree_for_each_leaf(d->root, feedback_set_visible_leaf, &visible);
}

static void update_borders(struct shale_server *server, struct shale_desktop *d,
			   struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	if (shale_is_leaf(n)) {
		update_queued_feedback(server, d, n);
		if (n->client != NULL) {
			shale_border_update(
			    n->client,
			    shale_toplevel_is_focused(server, n->client));
		}
		if (n->presel != NULL) {
			shale_presel_update(server, n);
		}
		return;
	}
	update_borders(server, d, n->first_child);
	update_borders(server, d, n->second_child);
}

static void raise_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct shale_node *n = toplevel->node;
	enum shale_fx_layer fx_layer = SHALE_FX_TILED_NORMAL;
	if (n != NULL && n->state == NODE_FULLSCREEN) {
		fx_layer = SHALE_FX_FULLSCREEN;
	} else if (toplevel->scratchpad_entry != NULL) {
		fx_layer = SHALE_FX_SCRATCHPAD;
	} else {
		bool floating = toplevel->floating_entry != NULL ||
				(n != NULL && n->state == NODE_FLOATING);
		enum shale_layer layer = n != NULL ? n->layer : LAYER_NORMAL;
		if (floating) {
			fx_layer =
			    layer == LAYER_BELOW   ? SHALE_FX_FLOATING_BELOW
			    : layer == LAYER_ABOVE ? SHALE_FX_FLOATING_ABOVE
						   : SHALE_FX_FLOATING_NORMAL;
		} else {
			fx_layer = layer == LAYER_BELOW ? SHALE_FX_TILED_BELOW
				   : layer == LAYER_ABOVE
				       ? SHALE_FX_TILED_ABOVE
				       : SHALE_FX_TILED_NORMAL;
		}
	}
	wlr_scene_node_reparent(&toplevel->scene_tree->node,
				shale_fx_layer(server, fx_layer));
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
}

static void restack_tiled(struct shale_server *server, enum shale_layer layer) {
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		struct shale_desktop *d = m->desk;
		if (d == NULL) {
			continue;
		}
		struct shale_node *monocle_focus = NULL;
		if (d->layout == DESKTOP_MONOCLE) {
			monocle_focus = d->focus;
		}
		for (struct shale_node *n = shale_first_extrema(d->root);
		     n != NULL; n = shale_next_leaf(n, d->root)) {
			if (n == monocle_focus) {
				continue;
			}
			if (n->client != NULL &&
			    n->client->scene_tree != NULL &&
			    n->layer == layer && n->state != NODE_FLOATING &&
			    n->client->scene_tree->node.enabled) {
				raise_toplevel(n->client);
			}
		}
		if (monocle_focus != NULL && monocle_focus->client != NULL &&
		    monocle_focus->client->scene_tree != NULL &&
		    monocle_focus->layer == layer &&
		    monocle_focus->state != NODE_FLOATING &&
		    monocle_focus->client->scene_tree->node.enabled) {
			raise_toplevel(monocle_focus->client);
		}
	}
}

static bool transient_child_of(struct shale_toplevel *child,
			       struct shale_toplevel *parent) {
	if (child->xwayland_surface && parent->xwayland_surface) {
		return child->xwayland_surface->parent ==
		       parent->xwayland_surface;
	}
	if (child->xdg_toplevel && parent->xdg_toplevel) {
		return child->xdg_toplevel->parent == parent->xdg_toplevel;
	}
	return false;
}
static void raise_transient_children(struct shale_server *server,
				     struct shale_toplevel *parent,
				     unsigned depth) {
	if (depth >= 64) {
		return;
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *child = entry->toplevel;
		if (child == parent || !child->node || !parent->node ||
		    !child->scene_tree || !child->scene_tree->node.enabled ||
		    child->node->layer != parent->node->layer ||
		    !transient_child_of(child, parent)) {
			continue;
		}
		/* Keep transient palettes above their parent, including a
		 * fullscreen parent, while preserving the MRU order of
		 * unrelated window families. */
		wlr_scene_node_reparent(&child->scene_tree->node,
					parent->scene_tree->node.parent);
		wlr_scene_node_raise_to_top(&child->scene_tree->node);
		raise_transient_children(server, child, depth + 1);
	}
}

static void restack_floating(struct shale_server *server,
			     enum shale_layer layer) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->scene_tree != NULL &&
		    toplevel->node->layer == layer &&
		    toplevel->scene_tree->node.enabled) {
			raise_toplevel(toplevel);
			raise_transient_children(server, toplevel, 0);
		}
	}
}

static void raise_fullscreen_toplevels(struct shale_server *server) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL &&
		    toplevel->node->state == NODE_FULLSCREEN &&
		    toplevel->scene_tree != NULL &&
		    toplevel->scene_tree->node.enabled) {
			raise_toplevel(toplevel);
			raise_transient_children(server, toplevel, 0);
		}
	}
}

void shale_scene_restack(struct shale_server *server) {
	restack_tiled(server, LAYER_BELOW);
	restack_tiled(server, LAYER_NORMAL);
	restack_tiled(server, LAYER_ABOVE);
	restack_floating(server, LAYER_BELOW);
	restack_floating(server, LAYER_NORMAL);
	restack_floating(server, LAYER_ABOVE);
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		if (scratch->toplevel->scene_tree != NULL &&
		    scratch->toplevel->scene_tree->node.enabled) {
			raise_toplevel(scratch->toplevel);
		}
	}
	shale_scratchpad_keep_on_top(server);
	raise_fullscreen_toplevels(server);
	raise_all_feedback(server);
	shale_session_lock_restack(server);
}

void shale_tree_relayout_monitor(struct shale_server *server,
				 struct shale_monitor *m) {
	if (m == NULL || m->desk == NULL) {
		return;
	}
	struct shale_desktop *d = m->desk;
	if (d->root == NULL) {
		shale_scene_restack(server);
		return;
	}
	struct relayout_ctx ctx = {server, d};
	if (d->layout == DESKTOP_MONOCLE) {
		shale_tree_for_each_leaf(d->root, monocle_leaf, &ctx);
	} else {
		shale_apply_layout(server, d->root,
				   shale_desktop_layout_rect(d));
	}
	update_borders(server, d, d->root);
	shale_scene_restack(server);
}

void shale_tree_relayout(struct shale_server *server) {
	shale_tree_relayout_monitor(server, shale_focused_monitor(server));
}

void shale_tree_circulate(struct shale_server *server,
			  enum shale_circulate_dir dir) {
	shale_circulate_leaves(shale_focused_desktop(server), dir);
	shale_tree_relayout(server);
}

/* Find the nearest ancestor split whose boundary borders n in dir. */
struct shale_node *shale_tree_find_fence(struct shale_node *n,
					 enum shale_dir dir) {
	if (n == NULL) {
		return NULL;
	}
	for (struct shale_node *p = n->parent; p != NULL; p = p->parent) {
		if ((dir == DIR_NORTH && p->split_type == TYPE_HORIZONTAL &&
		     p->rectangle.y < n->rectangle.y) ||
		    (dir == DIR_WEST && p->split_type == TYPE_VERTICAL &&
		     p->rectangle.x < n->rectangle.x) ||
		    (dir == DIR_SOUTH && p->split_type == TYPE_HORIZONTAL &&
		     p->rectangle.y + p->rectangle.height >
			 n->rectangle.y + n->rectangle.height) ||
		    (dir == DIR_EAST && p->split_type == TYPE_VERTICAL &&
		     p->rectangle.x + p->rectangle.width >
			 n->rectangle.x + n->rectangle.width)) {
			return p;
		}
	}
	return NULL;
}

bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir,
			     struct shale_node *n, int delta) {
	struct shale_node *fence = shale_tree_find_fence(n, dir);
	if (fence == NULL) {
		return false;
	}
	int span = dir == DIR_WEST || dir == DIR_EAST ? fence->rectangle.width
						      : fence->rectangle.height;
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

void shale_tree_swap_clients(struct shale_server *server, struct shale_node *a,
			     struct shale_node *b) {
	struct shale_desktop *desktop_a = shale_node_owning_desktop(server, a);
	struct shale_desktop *desktop_b = shale_node_owning_desktop(server, b);
	struct shale_toplevel *ta = a->client;
	struct shale_toplevel *tb = b->client;
	a->client = tb;
	if (tb != NULL) {
		tb->node = a;
	}
	b->client = ta;
	if (ta != NULL) {
		ta->node = b;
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
	if (server == NULL || toplevel == NULL || toplevel->node == NULL ||
	    target == NULL || target == toplevel->node ||
	    !shale_is_leaf(target) || zone == SHALE_DROP_CENTER) {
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
	struct shale_node *moving = toplevel->node;
	if (moving->parent != NULL && moving->parent == target->parent &&
	    moving->parent->split_type == split_type) {
		bool moving_is_first = moving->parent->first_child == moving;
		bool wants_moving_first =
		    zone == SHALE_DROP_WEST || zone == SHALE_DROP_NORTH;
		if (moving_is_first == wants_moving_first) {
			return false;
		}
	}
	return node_has_split_room(server, dest, split_type, target, 2);
}

bool shale_tree_move_toplevel_to_edge(struct shale_server *server,
				      struct shale_toplevel *toplevel,
				      struct shale_node *target,
				      enum shale_tiled_drop_zone zone) {
	if (!shale_tree_can_move_toplevel_to_edge(server, toplevel, target,
						  zone)) {
		return false;
	}

	struct shale_node *moving = toplevel->node;
	struct shale_desktop *src = shale_node_owning_desktop(server, moving);
	struct shale_desktop *dest = shale_node_owning_desktop(server, target);
	if (src == NULL) {
		return false;
	}

	shale_presel_free(server, moving);
	unlink_from_tree(server, src, moving);
	moving->parent = NULL;
	moving->first_child = NULL;
	moving->second_child = NULL;

	/* Detaching can collapse the target's former parent when the two leaves
	 * were siblings, so resolve its placement only after the detach. */
	struct shale_node *old_parent = target->parent;
	bool target_was_first = shale_is_first_child(target);
	struct shale_node *split = make_node(server);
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

	bool visible = dest->monitor != NULL && dest->monitor->desk == dest;
	if (toplevel->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node,
					   visible);
	}
	if (src != dest) {
		shale_tree_relayout_monitor(server, src->monitor);
	}
	shale_tree_relayout_monitor(server, dest->monitor);
	return true;
}

bool shale_tree_drop_toplevel(struct shale_server *server,
			      struct shale_toplevel *toplevel,
			      struct shale_node *target,
			      enum shale_tiled_drop_zone zone) {
	if (toplevel == NULL || toplevel->node == NULL || target == NULL ||
	    target == toplevel->node || target->client == NULL ||
	    (target->state != NODE_TILED &&
	     target->state != NODE_PSEUDO_TILED)) {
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
static struct shale_node *tiled_leaf_toward(struct shale_desktop *d,
					    struct shale_node *exclude,
					    struct wlr_box from,
					    enum shale_dir dir,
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
		if (n == exclude || n->client == NULL ||
		    (n->flags & NODE_FLAG_HIDDEN) ||
		    (n->state != NODE_TILED && n->state != NODE_PSEUDO_TILED)) {
			continue;
		}
		struct wlr_box r = n->rectangle;
		int cx = r.x + r.width / 2, cy = r.y + r.height / 2;
		if (require_in_dir && !((dir == DIR_WEST && cx < fx) ||
					(dir == DIR_EAST && cx > fx) ||
					(dir == DIR_NORTH && cy < fy) ||
					(dir == DIR_SOUTH && cy > fy))) {
			continue;
		}
		long key[3] = {
		    horizontal ? span_gap(from.y, from.y + from.height, r.y,
					  r.y + r.height)
			       : span_gap(from.x, from.x + from.width, r.x,
					  r.x + r.width),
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

struct shale_node *shale_tree_drop_target_toward(
    struct shale_server *server, struct shale_toplevel *toplevel,
    enum shale_dir dir, struct shale_desktop **empty) {
	*empty = NULL;
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	struct shale_desktop *d =
	    n != NULL ? shale_node_owning_desktop(server, n) : NULL;
	if (d == NULL) {
		return NULL;
	}
	struct shale_node *neighbor =
	    tiled_leaf_toward(d, n, n->rectangle, dir, true);
	if (neighbor != NULL) {
		return neighbor;
	}
	struct shale_monitor *m =
	    shale_monitor_in_direction(server, d->monitor, dir);
	if (m == NULL || m->desk == NULL || m->desk == d) {
		return NULL;
	}
	if (m->desk->root == NULL) {
		*empty = m->desk;
		return NULL;
	}
	return tiled_leaf_toward(m->desk, n, n->rectangle, dir, false);
}

bool shale_tree_move_toplevel_dir(struct shale_server *server,
				  struct shale_toplevel *toplevel,
				  enum shale_dir dir) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL ||
	    (n->state != NODE_TILED && n->state != NODE_PSEUDO_TILED)) {
		return false;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	struct shale_desktop *empty = NULL;
	struct shale_node *target =
	    shale_tree_drop_target_toward(server, toplevel, dir, &empty);
	if (empty != NULL) {
		return shale_tree_move_toplevel_to_desktop(server, toplevel,
							   empty);
	}
	if (target == NULL) {
		return false;
	}
	/* The target's near edge, as a short drag would hit it. Within one
	 * desktop an order that already holds swaps like a centre drop; on
	 * another monitor the window joins that desktop instead. */
	enum shale_tiled_drop_zone zone = facing_zone(dir);
	if (shale_tree_can_move_toplevel_to_edge(server, toplevel, target,
						 zone)) {
		return shale_tree_move_toplevel_to_edge(server, toplevel,
							target, zone);
	}
	if (shale_node_owning_desktop(server, target) == d) {
		return shale_tree_drop_toplevel(server, toplevel, target,
						SHALE_DROP_CENTER);
	}
	return shale_tree_move_toplevel_to_desktop(
	    server, toplevel, shale_node_owning_desktop(server, target));
}

void shale_tree_set_fullscreen(struct shale_server *server,
			       struct shale_toplevel *toplevel, bool enable) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	if ((n->state == NODE_FULLSCREEN) == enable) {
		/* Repeated client requests must not overwrite the tiled
		 * restoration flag or convert a normal tiled window to float.
		 */
		shale_toplevel_set_fullscreen(toplevel, enable);
		return;
	}

	shale_toplevel_set_fullscreen(toplevel, enable);

	if (enable) {
		n->saved_geometry = n->rectangle;
		bool was_tiled = toplevel->floating_entry == NULL;
		struct shale_desktop *d =
		    was_tiled ? shale_node_owning_desktop(server, n)
			      : toplevel->floating_entry->desktop;
		if (d == NULL) {
			d = shale_focused_desktop(server);
		}
		if (was_tiled) {
			shale_tree_detach_toplevel(server, toplevel);
			struct shale_floating_entry *entry =
			    shale_xcalloc(1, sizeof(*entry));
			entry->toplevel = toplevel;
			entry->desktop = d;
			wl_list_insert(server->floating.entries.prev,
				       &entry->link);
			toplevel->floating_entry = entry;
		}
		n->fullscreen_from_tiled = was_tiled;
		n->state = NODE_FULLSCREEN;
		struct wlr_box box = shale_desktop_full_rect(d);
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(
		    toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
		shale_scene_restack(server);
		return;
	}

	if (n->fullscreen_from_tiled) {
		n->fullscreen_from_tiled = false;
		struct shale_desktop *restore_desktop =
		    toplevel->floating_entry ? toplevel->floating_entry->desktop
					     : shale_focused_desktop(server);
		if (toplevel->floating_entry != NULL) {
			wl_list_remove(&toplevel->floating_entry->link);
			free(toplevel->floating_entry);
			toplevel->floating_entry = NULL;
		}
		n->state = NODE_TILED;
		shale_tree_reattach_toplevel_on_desktop(server, toplevel,
							restore_desktop);
		struct shale_desktop *d = shale_node_owning_desktop(server, n);
		if (d != NULL) {
			shale_tree_relayout_monitor(server, d->monitor);
		} else {
			shale_tree_relayout(server);
		}
		shale_effects_apply_toplevel(toplevel);
		return;
	}

	n->state = NODE_FLOATING;
	struct wlr_box box = n->saved_geometry;
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel,
			    shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);
	shale_scene_restack(server);
}

void shale_tree_set_layer(struct shale_toplevel *toplevel,
			  enum shale_layer layer) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return;
	}
	toplevel->node->layer = layer;
	shale_scene_restack(toplevel->server);
}

void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit,
			 bool value) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return;
	}
	bool changed = ((toplevel->node->flags & bit) != 0) != value;
	if (value) {
		toplevel->node->flags |= bit;
	} else {
		toplevel->node->flags &= ~bit;
	}
	if (bit == NODE_FLAG_HIDDEN) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, !value);
		shale_effects_apply_toplevel(toplevel);
	}
	if (bit == NODE_FLAG_URGENT && changed) {
		shale_border_update(toplevel, shale_toplevel_is_focused(
						  toplevel->server, toplevel));
		shale_workspaces_schedule(toplevel->server);
	}
}

void shale_border_update_box(struct shale_toplevel *toplevel, struct wlr_box r,
			     bool focused, bool urgent, bool hide) {
	struct shale_server *server = toplevel->server;
	float color[4];
	const char *color_key = "normal_border_color";
	if (urgent) {
		color_key = "urgent_border_color";
	}
	if (focused) {
		color_key = "focused_border_color";
	}
	struct shale_desktop *d =
	    config_desktop_for_node(server, toplevel->node);
	shale_config_get_color_for_desktop(server, d, color_key, color);
	scene_rect_color_apply_opacity(color,
				       shale_toplevel_render_opacity(toplevel));
	int bw = shale_config_get_int_for_desktop(server, d, "border_width",
						  BORDER_WIDTH);
	if (toplevel->node) {
		bw = shale_toplevel_border_width(toplevel);
	}
	hide = hide || bw == 0;

	int content_radius = shale_toplevel_effective_corner_radius(toplevel);
	if (toplevel->node != NULL) {
		content_radius =
		    shale_node_effective_corner_radius(server, toplevel->node);
	}
	int radius = content_radius + bw;
	if (radius < 0) {
		radius = 0;
	}
	if (radius > r.width / 2) {
		radius = r.width / 2;
	}
	if (radius > r.height / 2) {
		radius = r.height / 2;
	}

	/* Lazily create effects; restack_toplevel_effects() restores their
	 * order. */
	if (toplevel->shadow == NULL) {
		float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->shadow = wlr_scene_shadow_create(
		    toplevel->scene_tree, 1, 1, 0, 1.0f, shadow_color);
		toplevel->shadow->node.data = toplevel;
		/* SceneFX excludes shadow nodes from hit-testing. */
		wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
	}
	bool shadow_enabled = shale_toplevel_effective_shadow(toplevel);
	wlr_scene_node_set_enabled(&toplevel->shadow->node, shadow_enabled);
	if (shadow_enabled) {
		float shadow_blur_sigma =
		    (float)shale_config_get_double_for_desktop(
			server, d, "shadow.blur_sigma", 20.0);
		if (shadow_blur_sigma < 0.0f) {
			shadow_blur_sigma = 0.0f;
		}
		int shadow_offset_x = shale_config_get_int_for_desktop(
		    server, d, "shadow.offset_x", 0);
		int shadow_offset_y = shale_config_get_int_for_desktop(
		    server, d, "shadow.offset_y", 0);
		float shadow_color[4];
		shale_config_get_color_for_desktop(server, d, "shadow.color",
						   shadow_color);
		scene_rect_color_apply_opacity(
		    shadow_color, shale_toplevel_render_opacity(toplevel));

		int sigma_i = (int)lroundf(shadow_blur_sigma);
		wlr_scene_shadow_set_size(toplevel->shadow,
					  r.width + sigma_i * 2,
					  r.height + sigma_i * 2);
		wlr_scene_node_set_position(&toplevel->shadow->node,
					    shadow_offset_x - sigma_i - bw,
					    shadow_offset_y - sigma_i - bw);
		wlr_scene_shadow_set_blur_sigma(toplevel->shadow,
						shadow_blur_sigma);
		wlr_scene_shadow_set_corner_radius(toplevel->shadow, radius);
		wlr_scene_shadow_set_color(toplevel->shadow, shadow_color);
		wlr_scene_shadow_set_clipped_region(
		    toplevel->shadow,
		    (struct clipped_region){
			.corners = corner_radii_all(radius),
			.area =
			    {
				.x = sigma_i - shadow_offset_x,
				.y = sigma_i - shadow_offset_y,
				.width = r.width,
				.height = r.height,
			    },
		    });
	}

	if (toplevel->border[0] == NULL) {
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = wlr_scene_rect_create(
			    toplevel->scene_tree, 0, 0, color);
			toplevel->border[i]->node.data = toplevel;
			toplevel->border[i]->accepts_input = false;
			wlr_scene_node_lower_to_bottom(
			    &toplevel->border[i]->node);
			toplevel->border_corner[i] = wlr_scene_rect_create(
			    toplevel->scene_tree, 0, 0, color);
			toplevel->border_corner[i]->node.data = toplevel;
			toplevel->border_corner[i]->accepts_input = false;
			wlr_scene_node_lower_to_bottom(
			    &toplevel->border_corner[i]->node);
		}
	}
	if (toplevel->dim_overlay == NULL) {
		float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->dim_overlay = wlr_scene_rect_create(
		    toplevel->scene_tree, 0, 0, transparent);
		toplevel->dim_overlay->node.data = toplevel;
		toplevel->dim_overlay->accepts_input = false;
	}
	{
		const char *dim_color_key = "dim_inactive.unfocused_color";
		if (urgent) {
			dim_color_key = "dim_inactive.urgent_color";
		}
		float dim_color[4];
		shale_config_get_color_for_desktop(server, d, dim_color_key,
						   dim_color);
		double dim_alpha =
		    focused ? 0.0
			    : shale_toplevel_effective_dim_inactive(toplevel);
		dim_color[3] = (float)(dim_color[3] * dim_alpha);
		wlr_scene_rect_set_color(toplevel->dim_overlay, dim_color);
		wlr_scene_rect_set_size(toplevel->dim_overlay, r.width,
					r.height);
		wlr_scene_rect_set_corner_radii(toplevel->dim_overlay,
						corner_radii_all(radius));
		wlr_scene_node_set_position(&toplevel->dim_overlay->node, -bw,
					    -bw);
		wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
	}

	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&toplevel->border[i]->node, !hide);
		wlr_scene_node_set_enabled(&toplevel->border_corner[i]->node,
					   !hide);
	}
	if (hide) {
		for (int i = 0; i < 4; i++) {
			wlr_scene_rect_set_color(toplevel->border[i], color);
			wlr_scene_rect_set_color(toplevel->border_corner[i],
						 color);
			wlr_scene_rect_set_clipped_region(
			    toplevel->border_corner[i],
			    clipped_region_get_default());
		}
		shale_corner_update(toplevel);
		schedule_toplevel_frame(toplevel);
		return;
	}

	int horizontal_x = r.x;
	int horizontal_w = r.width;
	int vertical_y = r.y + bw;
	int vertical_h = r.height - bw * 2;
	if (radius > 0) {
		horizontal_x = r.x + radius;
		horizontal_w = r.width - radius * 2;
		vertical_y = r.y + radius;
		vertical_h = r.height - radius * 2;
	}
	if (horizontal_w < 1) {
		horizontal_w = 1;
	}
	if (vertical_h < 1) {
		vertical_h = 1;
	}
	int content_x = r.x + bw;
	int content_y = r.y + bw;

	wlr_scene_rect_set_size(toplevel->border[0], horizontal_w, bw);
	wlr_scene_node_set_position(&toplevel->border[0]->node,
				    horizontal_x - content_x, r.y - content_y);

	wlr_scene_rect_set_size(toplevel->border[1], horizontal_w, bw);
	wlr_scene_node_set_position(&toplevel->border[1]->node,
				    horizontal_x - content_x,
				    r.y + r.height - bw - content_y);

	wlr_scene_rect_set_size(toplevel->border[2], bw, vertical_h);
	wlr_scene_node_set_position(&toplevel->border[2]->node, r.x - content_x,
				    vertical_y - content_y);

	wlr_scene_rect_set_size(toplevel->border[3], bw, vertical_h);
	wlr_scene_node_set_position(&toplevel->border[3]->node,
				    r.x + r.width - bw - content_x,
				    vertical_y - content_y);

	for (int i = 0; i < 4; i++) {
		wlr_scene_rect_set_color(toplevel->border[i], color);
	}
	struct fx_corner_radii radii[4] = {
	    corner_radii_new(radius, 0, 0, 0),
	    corner_radii_new(0, radius, 0, 0),
	    corner_radii_new(0, 0, radius, 0),
	    corner_radii_new(0, 0, 0, radius),
	};
	struct clipped_region clips[4] = {
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	};
	int inner_radius = positive_or_zero(radius - bw);
	if (inner_radius > 0) {
		clips[0] = (struct clipped_region){
		    .area = {bw, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(inner_radius, 0, 0, 0),
		};
		clips[1] = (struct clipped_region){
		    .area = {0, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, inner_radius, 0, 0),
		};
		clips[2] = (struct clipped_region){
		    .area = {0, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, inner_radius, 0),
		};
		clips[3] = (struct clipped_region){
		    .area = {bw, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, 0, inner_radius),
		};
	}
	int corner_x[4] = {
	    r.x - content_x,
	    r.x + r.width - radius - content_x,
	    r.x + r.width - radius - content_x,
	    r.x - content_x,
	};
	int corner_y[4] = {
	    r.y - content_y,
	    r.y - content_y,
	    r.y + r.height - radius - content_y,
	    r.y + r.height - radius - content_y,
	};
	bool show_corner = radius > 0;
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&toplevel->border_corner[i]->node,
					   show_corner);
		wlr_scene_rect_set_color(toplevel->border_corner[i], color);
		int corner_size = positive_or_one(radius);
		wlr_scene_rect_set_size(toplevel->border_corner[i], corner_size,
					corner_size);
		wlr_scene_rect_set_corner_radii(toplevel->border_corner[i],
						radii[i]);
		wlr_scene_rect_set_clipped_region(toplevel->border_corner[i],
						  clips[i]);
		wlr_scene_node_set_position(&toplevel->border_corner[i]->node,
					    corner_x[i], corner_y[i]);
	}
	shale_corner_update(toplevel);
	schedule_toplevel_frame(toplevel);
}

void shale_border_update(struct shale_toplevel *toplevel, bool focused) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct shale_desktop *d = config_desktop_for_node(server, n);
	bool hide = !shale_toplevel_server_decorations(toplevel) ||
		    (d != NULL && d->layout == DESKTOP_MONOCLE &&
		     shale_config_get_bool_for_desktop(
			 server, d, "borderless_monocle", true)) ||
		    n->state == NODE_FULLSCREEN ||
		    (n->flags & NODE_FLAG_BORDERLESS) != 0;
	shale_border_update_box(toplevel, n->rectangle, focused,
				(n->flags & NODE_FLAG_URGENT) != 0, hide);
}

bool shale_toplevel_is_focused(struct shale_server *server,
			       struct shale_toplevel *toplevel) {
	if (server == NULL || toplevel == NULL) {
		return false;
	}
	if (server->focused_toplevel != NULL) {
		return server->focused_toplevel == toplevel;
	}
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	struct wlr_surface *focused = NULL;
	if (server->seat != NULL) {
		focused = server->seat->keyboard_state.focused_surface;
	}
	if (focused == NULL) {
		return false;
	}
	return surface == wlr_surface_get_root_surface(focused);
}

static void presel_collapse_receptacle(struct shale_server *server,
				       struct shale_node *target) {
	struct shale_presel *p = target->presel;
	if (p == NULL || p->receptacle == NULL) {
		return;
	}
	struct shale_node *ghost = p->receptacle;
	p->receptacle = NULL;
	struct shale_desktop *d = shale_node_owning_desktop(server, ghost);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	unlink_from_tree(server, d, ghost);
	free(ghost);
	if (d->root != NULL) {
		shale_apply_layout(server, d->root,
				   shale_desktop_layout_rect(d));
	}
}

static void presel_split_receptacle(struct shale_server *server,
				    struct shale_node *target) {
	struct shale_presel *p = target->presel;
	struct shale_desktop *d = shale_node_owning_desktop(server, target);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	struct shale_node *ghost = make_node(server);
	struct shale_node *c = make_node(server);
	struct shale_node *par = target->parent;
	bool target_was_first = shale_is_first_child(target);

	ghost->parent = c;
	target->parent = c;
	c->parent = par;
	c->split_ratio = p->split_ratio;

	switch (p->split_dir) {
	case DIR_WEST:
		c->split_type = TYPE_VERTICAL;
		c->first_child = ghost;
		c->second_child = target;
		break;
	case DIR_EAST:
		c->split_type = TYPE_VERTICAL;
		c->first_child = target;
		c->second_child = ghost;
		break;
	case DIR_NORTH:
		c->split_type = TYPE_HORIZONTAL;
		c->first_child = ghost;
		c->second_child = target;
		break;
	case DIR_SOUTH:
	default:
		c->split_type = TYPE_HORIZONTAL;
		c->first_child = target;
		c->second_child = ghost;
		break;
	}

	if (par != NULL) {
		if (target_was_first) {
			par->first_child = c;
		} else {
			par->second_child = c;
		}
	} else {
		d->root = c;
	}

	p->receptacle = ghost;
	p->applied_dir = p->split_dir;
	p->applied_ratio = p->split_ratio;
	shale_apply_layout(server, d->root, shale_desktop_layout_rect(d));
}

void shale_presel_update(struct shale_server *server, struct shale_node *n) {
	if (n == NULL || n->presel == NULL) {
		return;
	}
	struct shale_presel *p = n->presel;
	struct shale_desktop *d = config_desktop_for_node(server, n);
	const char *mode =
	    shale_config_get_for_desktop(server, d, "presel_feedback_mode");
	bool retile = mode == NULL || strcmp(mode, "overlay") != 0;
	bool changed = false;
	struct wlr_box pr;

	if (retile) {
		if (p->receptacle == NULL) {
			presel_split_receptacle(server, n);
			changed = true;
		} else if (p->applied_dir != p->split_dir) {
			presel_collapse_receptacle(server, n);
			presel_split_receptacle(server, n);
			changed = true;
		} else if (p->applied_ratio != p->split_ratio) {
			p->receptacle->parent->split_ratio = p->split_ratio;
			p->applied_ratio = p->split_ratio;
			struct shale_desktop *owner =
			    shale_node_owning_desktop(server, n);
			if (owner == NULL) {
				owner = shale_focused_desktop(server);
			}
			if (owner->root != NULL) {
				shale_apply_layout(
				    server, owner->root,
				    shale_desktop_layout_rect(owner));
			}
			changed = true;
		}
		assert(p->receptacle != NULL);
		pr = p->receptacle->rectangle;
	} else {
		presel_collapse_receptacle(server, n);
		struct wlr_box r = n->rectangle;
		pr = r;
		switch (p->split_dir) {
		case DIR_NORTH:
			pr.height = (int)(r.height * p->split_ratio);
			break;
		case DIR_SOUTH:
			pr.height = (int)(r.height * p->split_ratio);
			pr.y = r.y + r.height - pr.height;
			break;
		case DIR_WEST:
			pr.width = (int)(r.width * p->split_ratio);
			break;
		case DIR_EAST:
		default:
			pr.width = (int)(r.width * p->split_ratio);
			pr.x = r.x + r.width - pr.width;
			break;
		}
	}

	int w = positive_or_one(pr.width);
	int h = positive_or_one(pr.height);

	float outline_color[4];
	shale_config_get_color_for_desktop(server, d, "presel_feedback_color",
					   outline_color);
	double feedback_opacity = desktop_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, feedback_opacity);
	double fill_alpha = shale_config_get_double_for_desktop(
	    server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    (float)(fill_alpha * feedback_opacity),
	};

	int bw = shale_config_get_int_for_desktop(server, d, "border_width",
						  BORDER_WIDTH);
	if (bw <= 0) {
		bw = BORDER_WIDTH;
	}
	if (bw * 2 > w) {
		bw = positive_or_one(w / 2);
	}
	if (bw * 2 > h) {
		int half_h = h / 2;
		if (half_h > 0) {
			bw = half_h;
		}
	}

	if (p->fill == NULL) {
		p->fill = wlr_scene_rect_create(
		    shale_fx_layer(server, SHALE_FX_UI), 0, 0, fill_color);
		p->fill->accepts_input = false;
		for (int i = 0; i < 4; i++) {
			p->border[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0,
			    outline_color);
			p->border[i]->accepts_input = false;
			p->border_corner[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0,
			    outline_color);
			p->border_corner[i]->accepts_input = false;
		}
	}

	wlr_scene_rect_set_color(p->fill, fill_color);
	wlr_scene_rect_set_size(p->fill, w, h);
	wlr_scene_node_set_position(&p->fill->node, pr.x, pr.y);
	wlr_scene_node_raise_to_top(&p->fill->node);

	int radius =
	    feedback_corner_radius(server, d, (struct shale_isize){w, h});
	wlr_scene_rect_set_corner_radius(p->fill, radius);
	int horizontal_x = pr.x;
	int horizontal_w = w;
	int vertical_y = pr.y + bw;
	int vertical_h = h - bw * 2;
	if (radius > 0) {
		horizontal_x = pr.x + radius;
		horizontal_w = w - radius * 2;
		vertical_y = pr.y + radius;
		vertical_h = h - radius * 2;
	}
	if (horizontal_w < 1) {
		horizontal_w = 1;
	}
	if (vertical_h < 1) {
		vertical_h = 1;
	}

	wlr_scene_rect_set_color(p->border[0], outline_color);
	wlr_scene_rect_set_size(p->border[0], horizontal_w, bw);
	wlr_scene_node_set_position(&p->border[0]->node, horizontal_x, pr.y);

	wlr_scene_rect_set_color(p->border[1], outline_color);
	wlr_scene_rect_set_size(p->border[1], horizontal_w, bw);
	wlr_scene_node_set_position(&p->border[1]->node, horizontal_x,
				    pr.y + h - bw);

	wlr_scene_rect_set_color(p->border[2], outline_color);
	wlr_scene_rect_set_size(p->border[2], bw, vertical_h);
	wlr_scene_node_set_position(&p->border[2]->node, pr.x, vertical_y);

	wlr_scene_rect_set_color(p->border[3], outline_color);
	wlr_scene_rect_set_size(p->border[3], bw, vertical_h);
	wlr_scene_node_set_position(&p->border[3]->node, pr.x + w - bw,
				    vertical_y);

	for (int i = 0; i < 4; i++) {
		wlr_scene_node_raise_to_top(&p->border[i]->node);
	}
	update_feedback_corner_nodes(p->border_corner, &pr, radius, bw,
				     outline_color);

	if (changed) {
		struct shale_desktop *owner =
		    shale_node_owning_desktop(server, n);
		if (owner != NULL) {
			shale_tree_relayout_monitor(server, owner->monitor);
		} else {
			shale_tree_relayout(server);
		}
	}
}

void shale_presel_free(struct shale_server *server, struct shale_node *n) {
	if (n == NULL || n->presel == NULL) {
		return;
	}
	presel_collapse_receptacle(server, n);
	if (n->presel->fill != NULL) {
		wlr_scene_node_destroy(&n->presel->fill->node);
	}
	for (int i = 0; i < 4; i++) {
		if (n->presel->border[i] != NULL) {
			wlr_scene_node_destroy(&n->presel->border[i]->node);
		}
		if (n->presel->border_corner[i] != NULL) {
			wlr_scene_node_destroy(
			    &n->presel->border_corner[i]->node);
		}
	}
	free(n->presel);
	n->presel = NULL;
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d != NULL) {
		shale_tree_relayout_monitor(server, d->monitor);
	} else {
		shale_tree_relayout(server);
	}
}
