// SPDX-License-Identifier: BSD-2-Clause
/* gestures.follow: a swipe to the side pulls the next workspace in. The windows of both slide by
 * the same way, on top of each other movement that they have. For all but the picture the workspace
 * changes at the end, as with a command: the stream, the focus and the bars. */
#include <math.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

/* The first one after or before the shown ones. After the last one comes one that is not open yet,
 * and then none: the fingers do not go around, as they go one way. */
static struct shale_subspace *find_target(struct shale_server *server, bool forward) {
	struct shale_subspace *d = server->mon->subspace;
	do {
		d = shale_subspace_neighbour(server, d, forward);
	} while (d != NULL && shale_subspace_shown(d));
	return d;
}

/* shale shows all parts of a workspace at once, so also those on other monitors come in. */
static bool comes_in(const struct shale_server *server, const struct shale_subspace *d,
		     const struct shale_subspace *target) {
	return target != NULL && shale_monitor_live(d->monitor) && !shale_subspace_shown(d) &&
	       shale_subspace_workspace(server, d) == shale_subspace_workspace(server, target);
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static bool leaves(struct shale_server *server, const struct shale_subspace *d,
		   const struct shale_subspace *target) {
	bool replaced = d->monitor->id == server->workspace_swipe.monitor;
	for (struct shale_subspace *o = d->monitor->subspace_head; o != NULL; o = o->next) {
		replaced |= comes_in(server, o, target);
	}
	return replaced && shale_subspace_shown(d);
}

static bool is_drawn(struct shale_toplevel *top) {
	return top->node != NULL && shale_node_drawn(shale_toplevel_subspace(top), top->node);
}

static void slide_window(struct shale_toplevel *top, const struct shale_subspace *target,
			 double progress) {
	struct shale_server *server = top->server;
	const struct shale_subspace *d = top->node != NULL ? shale_toplevel_subspace(top) : NULL;
	bool stays = d == NULL || d->monitor == NULL ||
		     (top->flags & (NODE_FLAG_STICKY | NODE_FLAG_HIDDEN)) != 0;
	bool comes = !stays && comes_in(server, d, target);
	if (comes != top->slide.comes_in) {
		shale_toplevel_set_enabled(top, comes || is_drawn(top));
	}
	top->slide.comes_in = comes;
	top->slide.active = comes || (!stays && leaves(server, d, target));
	double way = 0;
	if (top->slide.active) {
		way = (comes ? 1 - progress : -progress) * d->monitor->rectangle.width;
	}
	shale_toplevel_set_slide(top, (int)lround(server->workspace_swipe.forward ? way : -way));
}

static void slide(struct shale_server *server, double progress) {
	const struct shale_subspace *target =
	    shale_subspace_find_by_id(server, server->workspace_swipe.target);
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL) {
			slide_window(top, target, progress);
		}
	}
	shale_events_mark(server, 0); /* the popups follow at the end of the turn */
}

static void end(struct shale_server *server, bool goes) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	swipe->active = false;
	if (goes) {
		shale_subspace_focus(server, shale_subspace_find_by_id(server, swipe->target));
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL && top->slide.active) {
			shale_toplevel_set_enabled(top, is_drawn(top));
		}
	}
	if (swipe->cuts) {
		server->scene->WLR_PRIVATE.calculate_visibility = swipe->hides_covered;
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_output_redraw(output); /* each node is calculated again */
		}
	}
	shale_scene_restack(server);
	shale_pointer_rebase(server);
}

void shale_workspace_swipe_stop(struct shale_server *server) {
	if (server->workspace_swipe.active) {
		end(server, false);
	}
}

void shale_workspace_swipe_finish(struct shale_server *server) {
	if (server->workspace_swipe.active && server->workspace_swipe.fingers.settle.active) {
		end(server, server->workspace_swipe.fingers.goes);
	}
}

void shale_workspace_swipe_start(struct shale_server *server, bool forward) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (swipe->active) { /* the one before is almost at its end */
		end(server, swipe->fingers.goes);
	}
	struct shale_monitor *m = server->mon;
	if (!shale_monitor_live(m)) {
		return;
	}
	struct shale_subspace *target = find_target(server, forward);
	*swipe = (struct shale_workspace_swipe){
	    .active = true,
	    .forward = forward,
	    .cuts = wl_list_length(&server->outputs) > 1,
	    .hides_covered = server->scene->WLR_PRIVATE.calculate_visibility,
	    .monitor = m->id,
	    .target = target != NULL ? target->id : 0,
	    .fingers = {.distance = m->rectangle.width, .open = target != NULL},
	};
	/* A window that slides over the edge would hide what is below it on the next monitor too,
	 * where shale_workspace_swipe_cut takes it away. */
	if (swipe->cuts) {
		server->scene->WLR_PRIVATE.calculate_visibility = false;
	}
	slide(server, 0);
	shale_scene_restack(server);
}

void shale_workspace_swipe_move(struct shale_server *server, double dx, uint32_t time) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (swipe->active && !swipe->fingers.settle.active) {
		shale_swipe_move(&swipe->fingers, swipe->forward ? -dx : dx, time);
		shale_animation_kick(server);
	}
}

void shale_workspace_swipe_release(struct shale_server *server, uint32_t time) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (!swipe->active || swipe->fingers.settle.active) {
		return;
	}
	const char *profile = shale_config_get(server, "animation.profile");
	const struct shale_anim_kind_spec *show =
	    shale_anim_profile_resolve_kind(server, profile, SHALE_ANIM_KIND_SHOW);
	shale_swipe_release(&swipe->fingers, time, shale_now_msec());
	if (show->duration_ms == 0) {
		shale_workspace_swipe_finish(server);
	}
	shale_animation_kick(server);
}

bool shale_workspace_swipe_tick(struct shale_server *server, uint32_t now) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (!swipe->active) {
		return false;
	}
	bool settles = shale_swipe_settles(&swipe->fingers, now);
	if (swipe->fingers.settle.active && !settles) {
		end(server, swipe->fingers.goes);
	} else {
		slide(server, shale_swipe_progress(&swipe->fingers, now));
	}
	return settles;
}

static void cut(struct wlr_scene_node *node, const struct wlr_box *box) {
	if (node->type != WLR_SCENE_NODE_TREE) {
		pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
		pixman_region32_intersect_rect(visible, visible, box->x, box->y,
					       (unsigned)box->width, (unsigned)box->height);
		return;
	}
	struct wlr_scene_node *child;
	wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
		cut(child, box);
	}
}

void shale_workspace_swipe_cut(struct shale_server *server) {
	if (!server->workspace_swipe.active || !server->workspace_swipe.cuts) {
		return;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->slide.active && top->scene_tree != NULL && top->node != NULL) {
			cut(&top->scene_tree->node,
			    &shale_toplevel_subspace(top)->monitor->rectangle);
		}
	}
}
