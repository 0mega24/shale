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
	destroy_queued_feedback(ghost);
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

	int w = positive_or_one(pr.width);
	int h = positive_or_one(pr.height);

	float outline_color[4];
	shale_config_get_color_for_desktop(server, d, "presel_feedback_color", outline_color);
	double feedback_opacity = desktop_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, feedback_opacity);
	double fill_alpha =
	    shale_config_get_double_for_desktop(server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    (float)(fill_alpha * feedback_opacity),
	};

	int bw = shale_config_get_int_for_desktop(server, d, "border_width", BORDER_WIDTH);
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
		p->fill =
		    wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), 0, 0, fill_color);
		p->fill->accepts_input = false;
		for (int i = 0; i < 4; i++) {
			p->border[i] = wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), 0,
							     0, outline_color);
			p->border[i]->accepts_input = false;
			p->border_corner[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0, outline_color);
			p->border_corner[i]->accepts_input = false;
		}
	}

	wlr_scene_rect_set_color(p->fill, fill_color);
	wlr_scene_rect_set_size(p->fill, w, h);
	wlr_scene_node_set_position(&p->fill->node, pr.x, pr.y);
	wlr_scene_node_raise_to_top(&p->fill->node);

	int radius = feedback_corner_radius(server, d, (struct shale_isize){w, h});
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
	wlr_scene_node_set_position(&p->border[1]->node, horizontal_x, pr.y + h - bw);

	wlr_scene_rect_set_color(p->border[2], outline_color);
	wlr_scene_rect_set_size(p->border[2], bw, vertical_h);
	wlr_scene_node_set_position(&p->border[2]->node, pr.x, vertical_y);

	wlr_scene_rect_set_color(p->border[3], outline_color);
	wlr_scene_rect_set_size(p->border[3], bw, vertical_h);
	wlr_scene_node_set_position(&p->border[3]->node, pr.x + w - bw, vertical_y);

	for (int i = 0; i < 4; i++) {
		wlr_scene_node_raise_to_top(&p->border[i]->node);
	}
	update_feedback_corner_nodes(p->border_corner, &pr, radius, bw, outline_color);

	struct shale_desktop *owner = shale_node_owning_desktop(server, n);
	if (owner != NULL && (owner->monitor == NULL || owner->monitor->desk != owner)) {
		wlr_scene_node_set_enabled(&p->fill->node, false);
		shale_border_rects_apply(p->border, p->border_corner, SHALE_RECTS_HIDE);
	}
	if (changed) {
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
	shale_border_rects_apply(n->presel->border, n->presel->border_corner, SHALE_RECTS_DESTROY);
	free(n->presel);
	n->presel = NULL;
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d != NULL) {
		shale_tree_relayout_monitor(server, d->monitor);
	} else {
		shale_tree_relayout(server);
	}
}
