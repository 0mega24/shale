#include <stdlib.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "shale.h"

#define BORDER_WIDTH 2

static const float border_color_focused[4] = {0.361f, 0.769f, 0.769f, 1.0f};
static const float border_color_normal[4]  = {0.184f, 0.259f, 0.337f, 1.0f};

bool shale_is_leaf(struct shale_node *n) {
	return n != NULL && n->first_child == NULL && n->second_child == NULL;
}

bool shale_is_first_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->first_child == n;
}

bool shale_is_second_child(struct shale_node *n) {
	return n != NULL && n->parent != NULL && n->parent->second_child == n;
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

struct shale_node *shale_next_leaf(struct shale_node *n, struct shale_node *r) {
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

struct shale_node *shale_prev_leaf(struct shale_node *n, struct shale_node *r) {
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
	    (deg == 270 && n->split_type == TYPE_VERTICAL) ||
	    deg == 180) {
		struct shale_node *tmp = n->first_child;
		n->first_child = n->second_child;
		n->second_child = tmp;
		n->split_ratio = 1.0 - n->split_ratio;
	}

	if (deg != 180) {
		n->split_type = n->split_type == TYPE_HORIZONTAL ? TYPE_VERTICAL : TYPE_HORIZONTAL;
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

	struct shale_node **leaves = calloc(count, sizeof(*leaves));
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

	free(leaves);
}

static struct shale_node *make_node(void) {
	struct shale_node *n = calloc(1, sizeof(*n));
	n->split_ratio = 0.5;
	n->split_type = TYPE_VERTICAL;
	return n;
}

void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_desktop *d = &server->desktop;
	struct shale_node *n = make_node();
	n->client = toplevel;
	toplevel->node = n;

	struct shale_node *f = d->focus;
	if (f == NULL) {
		f = d->root;
	}

	if (f == NULL) {
		d->root = n;
	} else {
		struct shale_node *c = make_node();
		struct shale_node *p = f->parent;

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
			free(f->presel);
			f->presel = NULL;
		} else {
			c->split_type = f->rectangle.width >= f->rectangle.height ?
				TYPE_VERTICAL : TYPE_HORIZONTAL;
			c->first_child = f;
			c->second_child = n;
		}

		if (p != NULL) {
			if (shale_is_first_child(f)) {
				p->first_child = c;
			} else {
				p->second_child = c;
			}
		} else {
			d->root = c;
		}
	}

	d->focus = n;
	shale_tree_relayout(server);
}

void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_desktop *d = &server->desktop;
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}

	struct shale_node *p = n->parent;

	if (p == NULL) {
		d->root = NULL;
		d->focus = NULL;
	} else {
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

		if (p->presel != NULL) {
			free(p->presel);
		}
		free(p);

		if (d->focus == n) {
			d->focus = shale_history_last_node(n);
			if (d->focus == NULL) {
				d->focus = shale_first_extrema(b);
			}
		}
	}

	shale_history_remove(n);

	if (n->presel != NULL) {
		free(n->presel);
	}
	free(n);
	toplevel->node = NULL;

	shale_tree_relayout(server);
}

void shale_apply_layout(struct shale_node *n, struct wlr_box rect) {
	if (n == NULL) {
		return;
	}

	n->rectangle = rect;

	if (shale_is_leaf(n)) {
		if (n->client == NULL) {
			return;
		}
		struct shale_toplevel *toplevel = n->client;
		int width = rect.width > BORDER_WIDTH * 2 ? rect.width - BORDER_WIDTH * 2 : 1;
		int height = rect.height > BORDER_WIDTH * 2 ? rect.height - BORDER_WIDTH * 2 : 1;
		wlr_scene_node_set_position(&toplevel->scene_tree->node,
			rect.x + BORDER_WIDTH, rect.y + BORDER_WIDTH);
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, width, height);
		return;
	}

	struct wlr_box first_rect, second_rect;
	if (n->split_type == TYPE_VERTICAL) {
		int fence = rect.width * n->split_ratio;
		first_rect  = (struct wlr_box){rect.x, rect.y, fence, rect.height};
		second_rect = (struct wlr_box){rect.x + fence, rect.y, rect.width - fence, rect.height};
	} else {
		int fence = rect.height * n->split_ratio;
		first_rect  = (struct wlr_box){rect.x, rect.y, rect.width, fence};
		second_rect = (struct wlr_box){rect.x, rect.y + fence, rect.width, rect.height - fence};
	}
	shale_apply_layout(n->first_child, first_rect);
	shale_apply_layout(n->second_child, second_rect);
}

static void update_borders(struct shale_desktop *d, struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	if (shale_is_leaf(n)) {
		if (n->client != NULL) {
			shale_border_update(n->client, n == d->focus);
		}
		return;
	}
	update_borders(d, n->first_child);
	update_borders(d, n->second_child);
}

void shale_tree_relayout(struct shale_server *server) {
	if (server->desktop.root == NULL) {
		return;
	}
	shale_apply_layout(server->desktop.root, server->layout_box);
	update_borders(&server->desktop, server->desktop.root);
}

void shale_tree_rotate(struct shale_server *server, int deg) {
	struct shale_node *target = server->desktop.focus != NULL ?
		server->desktop.focus->parent : NULL;
	if (target == NULL) {
		target = server->desktop.root;
	}
	shale_rotate_tree(target, deg);
	shale_tree_relayout(server);
}

void shale_tree_flip(struct shale_server *server, enum shale_flip flp) {
	struct shale_node *target = server->desktop.focus != NULL ?
		server->desktop.focus->parent : NULL;
	if (target == NULL) {
		target = server->desktop.root;
	}
	shale_flip_tree(target, flp);
	shale_tree_relayout(server);
}

void shale_tree_equalize(struct shale_server *server) {
	shale_equalize_tree(server->desktop.root);
	shale_tree_relayout(server);
}

void shale_tree_balance(struct shale_server *server) {
	shale_balance_tree(server->desktop.root);
	shale_tree_relayout(server);
}

void shale_tree_circulate(struct shale_server *server, enum shale_circulate_dir dir) {
	shale_circulate_leaves(&server->desktop, dir);
	shale_tree_relayout(server);
}

void shale_tree_focus_cycle(struct shale_server *server, bool forward) {
	struct shale_desktop *d = &server->desktop;
	if (d->focus == NULL) {
		return;
	}
	struct shale_node *n = forward ?
		shale_next_leaf(d->focus, d->root) : shale_prev_leaf(d->focus, d->root);
	if (n == NULL) {
		n = forward ? shale_first_extrema(d->root) : shale_second_extrema(d->root);
	}
	if (n != NULL && n->client != NULL) {
		shale_focus_toplevel(n->client, n->client->xdg_toplevel->base->surface);
	}
}

void shale_border_update(struct shale_toplevel *toplevel, bool focused) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	const float *color = focused ? border_color_focused : border_color_normal;
	struct wlr_box r = n->rectangle;

	if (toplevel->border[0] == NULL) {
		struct wlr_scene_tree *parent = toplevel->scene_tree->node.parent;
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = wlr_scene_rect_create(parent, 0, 0, color);
			wlr_scene_node_lower_to_bottom(&toplevel->border[i]->node);
		}
	}

	/* north, south: full width strips; west, east: fill the remaining height */
	wlr_scene_rect_set_size(toplevel->border[0], r.width, BORDER_WIDTH);
	wlr_scene_node_set_position(&toplevel->border[0]->node, r.x, r.y);

	wlr_scene_rect_set_size(toplevel->border[1], r.width, BORDER_WIDTH);
	wlr_scene_node_set_position(&toplevel->border[1]->node, r.x, r.y + r.height - BORDER_WIDTH);

	wlr_scene_rect_set_size(toplevel->border[2], BORDER_WIDTH, r.height - BORDER_WIDTH * 2);
	wlr_scene_node_set_position(&toplevel->border[2]->node, r.x, r.y + BORDER_WIDTH);

	wlr_scene_rect_set_size(toplevel->border[3], BORDER_WIDTH, r.height - BORDER_WIDTH * 2);
	wlr_scene_node_set_position(&toplevel->border[3]->node, r.x + r.width - BORDER_WIDTH, r.y + BORDER_WIDTH);

	for (int i = 0; i < 4; i++) {
		wlr_scene_rect_set_color(toplevel->border[i], color);
	}
}
