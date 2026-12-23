// SPDX-License-Identifier: BSD-2-Clause
/* gestures.follow: a swipe to the side pulls the next workspace in. Its windows and those that leave
 * slide by the same way, on top of each other movement that they have. For all but the picture the
 * workspace changes at the end: what the stream says, the focus and the bars. */
#include <math.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

/* The first one after or before it that is not on the screen. After the last one comes a workspace
 * that is not open yet. */
static struct shale_desktop *find_target(struct shale_server *server, struct shale_desktop *d,
					 bool forward) {
	do {
		d = shale_desktop_neighbour(server, d, forward);
	} while (d != NULL && shale_desktop_shown(d));
	return d;
}

static bool comes_in(const struct shale_server *server, const struct shale_desktop *d) {
	const struct shale_desktop *target = server->workspace_swipe.target;
	return target != NULL && shale_monitor_live(d->monitor) && !shale_desktop_shown(d) &&
	       shale_desktop_workspace(server, d) == shale_desktop_workspace(server, target);
}

/* On each screen where a desktop comes in, and on the one with the focus also where none does. */
static bool leaves(struct shale_server *server, const struct shale_desktop *d) {
	bool replaced = d->monitor == server->mon;
	struct shale_desktop *other;
	wl_list_for_each(other, &server->sections, line) {
		replaced |= other->monitor == d->monitor && comes_in(server, other);
	}
	return replaced && shale_desktop_shown(d);
}

static void place_windows(struct shale_server *server) {
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL) {
			shale_toplevel_set_position(top, top->place.x, top->place.y);
		}
	}
}

static void slide(struct shale_server *server, double progress) {
	int side = server->workspace_swipe.forward ? 1 : -1;
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (d->swiped) {
			double way = shale_desktop_shown(d) ? -progress : 1 - progress;
			d->slide = (int)lround(side * way * d->monitor->rectangle.width);
		}
	}
	place_windows(server);
}

static void end(struct shale_server *server, bool goes) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	swipe->lands = true;
	if (goes) {
		shale_desktop_focus(server, swipe->target);
	}
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (d->swiped && !shale_desktop_shown(d)) {
			shale_desktop_set_visible(server, d, false);
		}
	}
	wl_list_for_each(d, &server->sections, line) {
		d->swiped = false;
		d->slide = 0;
	}
	place_windows(server);
	if (swipe->next_screens) {
		server->scene->WLR_PRIVATE.calculate_visibility = true;
	}
	*swipe = (struct shale_workspace_swipe){0};
	shale_scene_restack(server);
	shale_pointer_rebase(server);
}

void shale_workspace_swipe_stop(struct shale_server *server) {
	if (server->workspace_swipe.active && !server->workspace_swipe.lands) {
		end(server, false);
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
	swipe->active = true;
	swipe->forward = forward;
	swipe->target = find_target(server, m->desk, forward);
	swipe->fingers = (struct shale_swipe){.distance = m->rectangle.width,
					      .open = swipe->target != NULL};
	/* Without this a window that slides hides what is below it on the next screen too, where
	 * shale_workspace_swipe_clip cuts it off. */
	swipe->next_screens = wl_list_length(&server->outputs) > 1 &&
			      server->scene->WLR_PRIVATE.calculate_visibility;
	if (swipe->next_screens) {
		server->scene->WLR_PRIVATE.calculate_visibility = false;
	}
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		d->swiped = comes_in(server, d) || leaves(server, d);
	}
	slide(server, 0);
	wl_list_for_each(d, &server->sections, line) {
		if (d->swiped && !shale_desktop_shown(d)) {
			shale_placement_lay_out(server, d);
			shale_desktop_set_visible(server, d, true);
		}
	}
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
	if (swipe->active && !swipe->fingers.settle.active) {
		shale_swipe_release(&swipe->fingers, time, shale_now_msec());
		shale_animation_kick(server);
	}
}

bool shale_workspace_swipe_tick(struct shale_server *server, uint32_t now) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (!swipe->active) {
		return false;
	}
	slide(server, shale_swipe_progress(&swipe->fingers, now));
	bool settles = shale_swipe_settles(&swipe->fingers, now);
	if (swipe->fingers.settle.active && !settles) {
		end(server, swipe->fingers.goes);
	}
	return settles;
}

static void clip(struct wlr_scene_node *node, const struct wlr_box *box) {
	if (node->type != WLR_SCENE_NODE_TREE) {
		pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
		pixman_region32_intersect_rect(visible, visible, box->x, box->y,
					       (unsigned)box->width, (unsigned)box->height);
		return;
	}
	struct wlr_scene_node *child;
	wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
		clip(child, box);
	}
}

/* All screens show one scene. SceneFX calculates again what of a window is visible each time that
 * something near it changes, so this comes before each frame. */
void shale_workspace_swipe_clip(struct shale_output *output) {
	struct shale_server *server = output->server;
	if (!server->workspace_swipe.next_screens) {
		return;
	}
	for (int i = 0; i < SHALE_FX_LAYER_COUNT; i++) {
		struct wlr_scene_node *node;
		wl_list_for_each(node, &server->fx_layers[i]->children, link) {
			struct shale_toplevel *top = node->data; /* also of its popups */
			const struct shale_desktop *d =
			    top != NULL ? shale_toplevel_desktop(top) : NULL;
			if (d != NULL && d->slide != 0 && d->monitor->output != output) {
				clip(node, &d->monitor->rectangle);
			}
		}
	}
}
