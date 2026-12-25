// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_popup {
	struct shale_server *server;
	struct wl_list link;
	struct wl_listener reposition;
	struct wlr_box last_constraint, covered;
	bool have_constraint;
	struct wlr_xdg_popup *xdg_popup;

	/* Toplevel popups live in SHALE_FX_POPUP so sibling windows cannot
	 * cover them; tree follows the parent's content tree. */
	struct wlr_scene_tree *tree;

	struct wlr_box cut; /* what of it can show while its window moves, or empty */
	bool on_the_way;    /* until its client has answered the last place of that */
	struct wlr_scene_tree *relative;
	struct wl_listener relative_destroy;
	struct wl_listener commit;
	struct wl_listener destroy;
};

/* Where the content of the window starts, whatever its size in the tile. */
static void content_origin(const struct shale_toplevel *toplevel, int *x, int *y) {
	wlr_scene_node_coords(&toplevel->scene_tree->node, x, y);
	*x += toplevel->content_pad_x;
	*y += toplevel->content_pad_y;
}

static bool popup_constraint(struct shale_server *s, struct wlr_xdg_popup *popup,
			     struct wlr_box *box) {
	struct wlr_surface *root = popup->parent;
	struct wlr_xdg_surface *xdg = NULL;
	while (root && (xdg = wlr_xdg_surface_try_from_wlr_surface(root)) &&
	       xdg->role == WLR_XDG_SURFACE_ROLE_POPUP) {
		if (!xdg->popup) {
			return false;
		}
		root = xdg->popup->parent;
	}
	if (!root) {
		return false;
	}
	xdg = wlr_xdg_surface_try_from_wlr_surface(root);
	struct wlr_scene_tree *tree = xdg ? xdg->data : root->data;
	if (!tree) {
		return false;
	}
	int x, y;
	wlr_scene_node_coords(&tree->node, &x, &y);
	struct wlr_box limits = {0};
	if (xdg) {
		struct shale_toplevel *toplevel = tree->node.data;
		shale_toplevel_find_limits(toplevel, &limits);
		content_origin(toplevel, &x, &y);
		x -= toplevel->slide.x; /* its client does not place it again for each step */
		y -= toplevel->slide.y;
		x -= xdg->geometry.x;
		y -= xdg->geometry.y;
	}
	double middle_x = x + root->current.width / 2.0, middle_y = y + root->current.height / 2.0;
	if (!wlr_box_empty(&limits)) { /* the rest of the window can lie over the next monitor */
		middle_x = limits.x + limits.width / 2.0;
		middle_y = limits.y + limits.height / 2.0;
	}
	struct wlr_output *output =
	    wlr_output_layout_output_at(s->output_layout, middle_x, middle_y);
	if (!output) {
		const struct shale_output *focused =
		    shale_monitor_output(s, shale_focused_monitor(s));
		if (focused) {
			output = focused->wlr_output;
		}
	}
	if (!output) {
		return false;
	}
	wlr_output_layout_get_box(s->output_layout, output, box);
	box->x -= x;
	box->y -= y;
	return true;
}
void shale_popup_unconstrain(struct shale_server *s, struct wlr_xdg_popup *popup) {
	if (!popup->base->initialized) {
		return;
	}
	struct wlr_box box;
	if (!popup_constraint(s, popup, &box)) {
		return;
	}
	/* From the place that its client asked for: wlroots begins where the last call ended. */
	wlr_xdg_positioner_rules_get_geometry(&popup->scheduled.rules, &popup->scheduled.geometry);
	wlr_xdg_popup_unconstrain_from_box(popup, &box);
	struct shale_popup *entry;
	wl_list_for_each(entry, &s->popups, link) {
		if (entry->xdg_popup == popup) {
			entry->last_constraint = box;
			entry->have_constraint = true;
			break;
		}
	}
}

/* Only what is in the box shows, and with an empty one all of it. */
static void cut_tree(struct wlr_scene_tree *tree, struct wlr_box box) {
	struct wlr_scene_node *node;
	wl_list_for_each(node, &tree->children, link) {
		struct wlr_scene_buffer *buffer = NULL;
		if (node->type == WLR_SCENE_NODE_BUFFER) {
			buffer = wlr_scene_buffer_from_node(node);
			shale_scene_buffer_restore_clip(buffer);
		}
		struct wlr_box part = {box.x - node->x, box.y - node->y, box.width, box.height};
		if (node->type == WLR_SCENE_NODE_TREE) {
			cut_tree(wlr_scene_tree_from_node(node), part);
		} else if (buffer != NULL && !wlr_box_empty(&box)) {
			struct wlr_box all = {0, 0, buffer->dst_width, buffer->dst_height};
			shale_scene_buffer_set_corner_clip(buffer, &all, &part,
							   corner_radii_all(0));
		}
	}
}

static void set_cut(struct shale_popup *popup, struct wlr_box cut) {
	/* A cut that is set again is damage: a held swipe would draw without end. */
	if (memcmp(&cut, &popup->cut, sizeof(cut)) != 0) {
		cut_tree(popup->tree, cut);
		popup->cut = cut;
	}
}

/* At rest a menu can lie over the next monitor. It does not cross that one while its window moves
 * there with a row or a swipe, nor until its client has answered where it comes to rest. */
static void cut_moving(struct shale_popup *popup, const struct shale_toplevel *toplevel) {
	struct shale_server *server = popup->server;
	shale_id d = shale_toplevel_subspace(toplevel);
	const struct wlr_xdg_surface *base = popup->xdg_popup->base;
	struct wlr_box cut = {0};
	bool moves = toplevel->slide.active ||
		     (shale_subspace_pans(server, d) && shale_toplevel_is_tiled(toplevel) &&
		      shale_toplevel_scale_animating(toplevel));
	popup->on_the_way = moves || (popup->on_the_way &&
				      base->current.configure_serial != base->scheduled_serial);
	if (popup->on_the_way) {
		cut = shale_monitor_box(server, toplevel->slide.active
						    ? toplevel->slide.monitor
						    : shale_toplevel_monitor(server, toplevel));
		cut.x -= popup->tree->node.x;
		cut.y -= popup->tree->node.y;
	}
	set_cut(popup, cut);
}

static bool update_popup_tree(struct shale_popup *popup) {
	if (popup->tree == NULL) {
		return false;
	}
	struct wlr_scene_node was = popup->tree->node;
	struct shale_toplevel *toplevel = popup->tree->node.data;
	int x = 0, y = 0;
	bool visible =
	    popup->relative != NULL && wlr_scene_node_coords(&popup->relative->node, &x, &y);
	/* The menu of a column out of view would slide over the next monitor. */
	wlr_scene_node_set_enabled(&popup->tree->node,
				   visible && (toplevel == NULL || !toplevel->scrolled_out));
	if (visible) {
		if (toplevel != NULL) {
			content_origin(toplevel, &x, &y);
		}
		wlr_scene_node_set_position(&popup->tree->node, x, y);
		if (toplevel != NULL) {
			cut_moving(popup, toplevel);
		}
	}
	const struct wlr_scene_node *now = &popup->tree->node;
	return now->enabled != was.enabled || now->x != was.x || now->y != was.y;
}
bool shale_popups_update(struct shale_server *s) {
	bool changed = false;
	struct shale_popup *popup;
	wl_list_for_each(popup, &s->popups, link) {
		struct wlr_box box;
		/* Before version 3 a popup gets one size only. */
		if (wl_resource_get_version(popup->xdg_popup->resource) >= 3 &&
		    popup->xdg_popup->base->initialized &&
		    popup_constraint(s, popup->xdg_popup, &box) &&
		    (!popup->have_constraint ||
		     memcmp(&box, &popup->last_constraint, sizeof(box)) != 0)) {
			shale_popup_unconstrain(s, popup->xdg_popup);
			changed = true;
		}
		changed |= update_popup_tree(popup);
	}
	return changed;
}
static void popup_repositioned(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, reposition);
	shale_popup_unconstrain(popup->server, popup->xdg_popup);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, commit);

	if (popup->tree != NULL) {
		set_cut(popup, (struct wlr_box){0}); /* new content is not cut yet */
	}
	update_popup_tree(popup);
	const struct wlr_xdg_surface *xdg = popup->xdg_popup->base;
	const struct wlr_box *place = &popup->xdg_popup->current.geometry;
	shale_pointer_cover_changed(
	    popup->server, xdg->surface,
	    (struct wlr_box){.x = place->x - xdg->geometry.x, .y = place->y - xdg->geometry.y},
	    &popup->covered);
	if (popup->xdg_popup->base->initial_commit) {
		shale_popup_unconstrain(popup->server, popup->xdg_popup);
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void popup_relative_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, relative_destroy);
	wl_list_remove(&popup->relative_destroy.link);
	wl_list_init(&popup->relative_destroy.link);
	popup->relative = NULL;
	if (popup->tree == NULL) {
		popup->xdg_popup->base->data =
		    NULL; /* a nested popup goes with the parent's tree */
	}
	update_popup_tree(popup);
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, destroy);

	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	wl_list_remove(&popup->reposition.link);
	wl_list_remove(&popup->relative_destroy.link);
	wl_list_remove(&popup->link);
	/* The xdg_surface outlives the popup, and can get a new one. */
	struct wlr_scene_tree *tree =
	    popup->tree != NULL ? popup->tree : popup->xdg_popup->base->data;
	if (tree != NULL) {
		wlr_scene_node_destroy(&tree->node);
	}
	popup->xdg_popup->base->data = NULL;
	shale_pointer_schedule_lookup(popup->server);

	free(popup);
}

void shale_popup_handle_new(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_popup);
	struct wlr_xdg_popup *xdg_popup = data;

	struct shale_popup *popup = shale_xcalloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;
	popup->server = server;
	wl_list_insert(&server->popups, &popup->link);
	popup->reposition.notify = popup_repositioned;
	wl_signal_add(&xdg_popup->events.reposition, &popup->reposition);
	wl_list_init(&popup->relative_destroy.link);

	/* A layer-shell popup has no parent until get_popup assigns one. */
	struct wlr_xdg_surface *parent =
	    xdg_popup->parent != NULL ? wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent)
				      : NULL;
	struct wlr_scene_tree *parent_tree = NULL;
	if (parent != NULL) {
		parent_tree = parent->data;
	}
	if (parent_tree != NULL) {
		popup->relative = parent_tree;
		popup->relative_destroy.notify = popup_relative_destroy;
		wl_signal_add(&parent_tree->node.events.destroy, &popup->relative_destroy);
	}
	/* Nested popups already sit inside their parent's popup tree. A tree
	 * tagged with a toplevel keeps pointer lookup resolving to it. */
	if (parent_tree != NULL && parent->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL) {
		popup->tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_POPUP));
		if (popup->tree != NULL) {
			popup->tree->node.data = parent_tree->node.data;
			parent_tree = popup->tree;
			update_popup_tree(popup);
		}
	}
	if (parent_tree == NULL && xdg_popup->parent != NULL) {
		struct wlr_layer_surface_v1 *layer_surface =
		    wlr_layer_surface_v1_try_from_wlr_surface(xdg_popup->parent);
		if (layer_surface != NULL) {
			parent_tree = layer_surface->surface->data;
		}
	}
	if (parent_tree != NULL && xdg_popup->base->data == NULL) {
		xdg_popup->base->data = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);
	}

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);

	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}
