// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
#include "shale.h"

static void presel_collapse_receptacle(struct shale_server *server, struct shale_node *target) {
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
	shale_unlink_from_tree(server, d, ghost);
	shale_feedback_apply(&ghost->queued, SHALE_RECTS_DESTROY);
	free(ghost);
	if (d->root != NULL) {
		shale_apply_layout(server, d->root, shale_desktop_layout_rect(d));
	}
}

static void presel_split_receptacle(struct shale_server *server, struct shale_node *target) {
	struct shale_presel *p = target->presel;
	struct shale_desktop *d = shale_node_owning_desktop(server, target);
	if (d == NULL) {
		d = shale_focused_desktop(server);
	}
	struct shale_node *ghost = shale_make_node(server);
	struct shale_node *c = shale_make_node(server);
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
	const char *mode = shale_config_get_for_desktop(server, d, "presel_feedback_mode");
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
			struct shale_desktop *owner = shale_node_owning_desktop(server, n);
			if (owner == NULL) {
				owner = shale_focused_desktop(server);
			}
			if (owner->root != NULL) {
				shale_apply_layout(server, owner->root,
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

	shale_feedback_draw(server, d, &p->feedback, pr);
	if (changed) {
		shale_tree_relayout_node(server, n);
	}
}

void shale_presel_free(struct shale_server *server, struct shale_node *n) {
	if (n == NULL || n->presel == NULL) {
		return;
	}
	presel_collapse_receptacle(server, n);
	shale_feedback_apply(&n->presel->feedback, SHALE_RECTS_DESTROY);
	free(n->presel);
	n->presel = NULL;
	shale_tree_relayout_node(server, n);
}
