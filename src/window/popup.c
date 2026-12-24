// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_popup {
	struct shale_server *server;
	struct wl_list link;
	struct wl_listener reposition;
	struct wlr_box last_constraint;
	bool have_constraint;
	struct wlr_xdg_popup *xdg_popup;

	/* Toplevel popups live in SHALE_FX_POPUP so sibling windows cannot
	 * cover them; tree follows the parent's content tree. */
	struct wlr_scene_tree *tree;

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
	if (xdg) {
		struct shale_toplevel *toplevel = tree->node.data;
		content_origin(toplevel, &x, &y);
		x -= toplevel->slide.x; /* its client does not place it again for each step */
		x -= xdg->geometry.x;
		y -= xdg->geometry.y;
	}
	struct wlr_output *output = wlr_output_layout_output_at(
	    s->output_layout, x + root->current.width / 2.0, y + root->current.height / 2.0);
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
static bool popup_sync_tree(struct shale_popup *popup) {
	if (popup->tree == NULL) {
		return false;
	}
	struct wlr_scene_node was = popup->tree->node;
	int x = 0, y = 0;
	bool visible =
	    popup->relative != NULL && wlr_scene_node_coords(&popup->relative->node, &x, &y);
	wlr_scene_node_set_enabled(&popup->tree->node, visible);
	if (visible) {
		struct shale_toplevel *toplevel = popup->tree->node.data;
		if (toplevel != NULL) {
			content_origin(toplevel, &x, &y);
		}
		wlr_scene_node_set_position(&popup->tree->node, x, y);
	}
	const struct wlr_scene_node *now = &popup->tree->node;
	return now->enabled != was.enabled || now->x != was.x || now->y != was.y;
}
bool shale_popups_sync(struct shale_server *s) {
	bool changed = false;
	struct shale_popup *popup;
	wl_list_for_each(popup, &s->popups, link) {
		changed |= popup_sync_tree(popup);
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

	popup_sync_tree(popup);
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
	popup_sync_tree(popup);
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
			popup_sync_tree(popup);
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
