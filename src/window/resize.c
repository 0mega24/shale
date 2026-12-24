// SPDX-License-Identifier: BSD-2-Clause
/* A change of size on the monitor. The windows of one layout change start in the same frame, when
 * each client has drawn its new size, and after LIMIT_MS without the late ones. Until then the
 * picture stands: its box does not move, and a client that has answered has its commit held. A
 * window that shrinks needs no answer if it is animated: it keeps its old picture, cut by the box,
 * to the end. Nor does it when a window opens beside it, which comes at once.
 *
 * A held commit is a program that stands still, so each end of the wait lets go of it. */
#include <stdlib.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

#define LIMIT_MS 150

struct held_commit {
	struct wl_list link; /* shale_resizes.held */
	struct wlr_surface *surface;
	uint32_t seq;
	struct shale_toplevel *toplevel; /* NULL: it is gone, and the next turn lets go */
	struct wl_listener destroy;
};

static void held_commit_free(struct held_commit *held) {
	wl_list_remove(&held->link);
	wl_list_remove(&held->destroy.link);
	free(held);
}

static void held_surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct held_commit *held = wl_container_of(listener, held, destroy);
	held_commit_free(held);
}

static struct held_commit *find_held(struct shale_server *server,
				     const struct shale_toplevel *toplevel,
				     const struct wlr_surface *surface) {
	struct held_commit *held;
	wl_list_for_each(held, &server->resizes.held, link) {
		/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc): a freed one is not in the list */
		if (held->toplevel == toplevel && (surface == NULL || held->surface == surface)) {
			return held;
		}
	}
	return NULL;
}

/* An unlock commits at once, and that can bring anything: so the list starts again each time. */
static void let_go(struct shale_server *server, const struct shale_toplevel *toplevel) {
	struct held_commit *held;
	while ((held = find_held(server, toplevel, NULL)) != NULL) {
		struct wlr_surface *surface = held->surface;
		uint32_t seq = held->seq;
		held_commit_free(held);
		wlr_surface_unlock_cached(surface, seq);
	}
}

static struct wlr_box asked_content(struct shale_toplevel *toplevel) {
	return box_inset(toplevel->given, shale_toplevel_border_width(toplevel));
}

struct size_change {
	bool grows, shrinks;
};

/* From the picture that it has to the size that it was asked for. A client can have drawn less
 * than it was asked for, as a terminal: only another size than the last one is a change. */
static struct size_change find_change(struct shale_toplevel *toplevel) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	const struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (surface == NULL || !shale_toplevel_awaits_size(toplevel, surface) ||
	    (xdg != NULL && xdg->scheduled.width == xdg->current.width &&
	     xdg->scheduled.height == xdg->current.height)) {
		return (struct size_change){0};
	}
	const struct wlr_box now = shale_toplevel_content_geometry(toplevel, surface);
	const struct wlr_box asked = asked_content(toplevel);
	return (struct size_change){asked.width > now.width || asked.height > now.height,
				    asked.width < now.width || asked.height < now.height};
}

static struct shale_anim_kind_spec find_animation(struct shale_toplevel *toplevel) {
	struct shale_anim_kind_spec spec =
	    shale_animation_resolve(SHALE_ANIM_KIND_GEOMETRY, toplevel);
	if (!(spec.tracks & SHALE_ANIM_TRACK_SCALE)) {
		spec.duration_ms = 0;
	}
	return spec;
}

/* The old picture goes the way of the window below its neighbours, and fades. */
static void leave_picture(struct shale_toplevel *toplevel, struct wlr_box from,
			  const struct shale_anim_kind_spec *spec) {
	const int border = shale_toplevel_border_width(toplevel);
	const struct wlr_box now = box_inset(from, border);
	const struct wlr_box end = {toplevel->box.x + border, toplevel->box.y + border, now.width,
				    now.height};
	struct wlr_scene_tree *picture = shale_scene_start_close_snapshot(
	    toplevel->server, toplevel->scene_tree->node.parent, &toplevel->scene_tree->node, now,
	    end, SHALE_ANIM_TRACK_SCALE | SHALE_ANIM_TRACK_OPACITY,
	    shale_toplevel_render_opacity(toplevel), 0, spec->duration_ms, spec->curve);
	if (picture != NULL) {
		wlr_scene_node_lower_to_bottom(&picture->node);
	}
}

/* From the picture on the monitor to the box. Old content larger than the new box stays to the
 * end. One that grows along one axis and shrinks along the other has new content from the start,
 * and its old picture goes along below that, where the box is still larger. All start at one time:
 * a commit in between takes some ms, and tiles that move together would come apart. */
static void start(struct shale_toplevel *toplevel, uint32_t now) {
	const struct size_change change = find_change(toplevel);
	const struct shale_anim_kind_spec spec = find_animation(toplevel);
	struct wlr_box from = shale_toplevel_effect_box(toplevel);
	toplevel->resize.waits = toplevel->resize.answers = false;
	if (change.grows && change.shrinks) {
		leave_picture(toplevel, from, &spec);
	}
	toplevel->resize.keeps = spec.duration_ms > 0 && change.shrinks && !change.grows;
	if (!toplevel->resize.keeps) {
		let_go(toplevel->server, toplevel);
	}
	if (toplevel->resize.waits || shale_toplevel_subspace(toplevel) == 0) {
		return; /* the new content brought another change */
	}
	const struct wlr_box to = toplevel->box;
	if (spec.duration_ms == 0) {
		shale_toplevel_end_scale(toplevel);
		shale_toplevel_apply_animated_box(toplevel, to);
		return;
	}
	/* A column that leaves the view does so at the end of its way. */
	void (*on_complete)(struct shale_toplevel *, void *) = toplevel->anim.on_complete;
	toplevel->anim.on_complete = NULL;
	shale_toplevel_start_geometry_animation(toplevel, from, to, spec.duration_ms, spec.curve);
	toplevel->anim.start_ms = now;
	toplevel->anim.on_complete = on_complete;
}

static void start_waiting(struct shale_server *server, bool only_new) {
	uint32_t now = shale_now_msec();
	struct shale_toplevel *top, *tmp;
	wl_list_for_each_safe(top, tmp, &server->capture_toplevels, capture_link) {
		if (top->resize.waits && (top->resize.is_new || !only_new)) {
			top->resize.is_new = false;
			start(top, now);
		}
	}
	shale_pointer_rebase(server);
}

/* The end of the turn: all boxes of the change are known, and the clients have been asked. */
static void settle(void *data) {
	struct shale_server *server = data;
	struct shale_resizes *resizes = &server->resizes;
	resizes->idle = NULL;
	let_go(server, NULL);
	bool grows = !resizes->opens, new_answers = false, answers = false, waits = false;
	resizes->opens = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		grows |= top->resize.waits && !top->resize.late && find_change(top).grows;
	}
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		struct shale_resize *resize = &top->resize;
		if (!resize->waits) {
			continue;
		}
		const struct size_change change = find_change(top);
		waits = true;
		resize->answers = !resize->late && !resize->answered &&
				  (change.grows || (change.shrinks && grows &&
						    find_animation(top).duration_ms == 0));
		answers |= resize->answers;
		new_answers |= resize->answers && resize->is_new;
	}
	if (!answers) {
		wl_event_source_timer_update(resizes->limit, 0);
		resizes->runs = false;
		if (waits) {
			start_waiting(server, false);
		}
		return;
	}
	if (!new_answers) {
		start_waiting(server, true); /* a move waits for nobody */
	}
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		top->resize.is_new = false;
	}
	if (!resizes->runs) { /* what comes to a change that waits gets the rest of its time */
		resizes->runs = true;
		wl_event_source_timer_update(resizes->limit, LIMIT_MS);
	}
}

static void schedule_settle(struct shale_server *server) {
	if (server->resizes.idle == NULL) {
		server->resizes.idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(server->wl_display), settle, server);
	}
}

void shale_resizes_settle(struct shale_server *server) {
	if (server->resizes.idle != NULL) {
		wl_event_source_remove(server->resizes.idle);
		settle(server);
	}
}

/* One that is late once is not waited for again until it has answered. */
static int limit_reached(void *data) {
	struct shale_server *server = data;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		top->resize.late |= top->resize.waits && top->resize.answers;
	}
	server->resizes.runs = false;
	start_waiting(server, false);
	return 0;
}

bool shale_resize_wait(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	if (!toplevel->scene_tree->node.enabled || server->session_locked ||
	    server->overview.active || shale_toplevel_hiding(toplevel) ||
	    server->cursor_mode == SHALE_CURSOR_RESIZE_TILED) {
		shale_resize_cancel(toplevel);
		return false;
	}
	if (!shale_toplevel_scale_animating(toplevel)) { /* the picture stands */
		struct shale_animation_state *anim = &toplevel->anim;
		if (!anim->active) {
			*anim = (struct shale_animation_state){.active = true};
		}
		anim->tracks |= SHALE_ANIM_TRACK_SCALE;
		anim->box_from = anim->box_to = toplevel->box;
	}
	toplevel->resize.waits = toplevel->resize.is_new = true;
	toplevel->resize.answered = false;
	schedule_settle(server);
	return true;
}

void shale_resize_asked(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		toplevel->resize.serial = toplevel->xdg_toplevel->base->scheduled_serial;
	}
}

void shale_resize_release(struct shale_toplevel *toplevel) {
	if (!toplevel->resize.waits) {
		toplevel->resize.keeps = false;
		let_go(toplevel->server, toplevel);
	}
}

void shale_resize_cancel(struct shale_toplevel *toplevel) {
	if (!toplevel->resize.waits && !toplevel->resize.keeps) {
		return;
	}
	toplevel->resize.waits = toplevel->resize.answers = false;
	shale_resize_release(toplevel);
	schedule_settle(toplevel->server); /* the others can start */
}

/* In the middle of an unmap a commit would map the window again. */
void shale_resize_forget(struct shale_toplevel *toplevel) {
	struct held_commit *held;
	wl_list_for_each(held, &toplevel->server->resizes.held, link) {
		if (held->toplevel == toplevel) {
			held->toplevel = NULL;
		}
	}
	toplevel->resize = (struct shale_resize){0};
	schedule_settle(toplevel->server);
}

void shale_resize_handle_commit(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	struct shale_server *server = toplevel->server;
	struct shale_resize *resize = &toplevel->resize;
	const struct wlr_surface_state *next = &surface->pending;
	bool root = surface == shale_toplevel_surface(toplevel);
	if (root && (next->committed & WLR_SURFACE_STATE_BUFFER) && next->buffer == NULL) {
		shale_resize_cancel(toplevel); /* it unmaps */
		return;
	}
	const struct wlr_subsurface *sub = wlr_subsurface_try_from_wlr_surface(surface);
	if (sub != NULL && sub->synchronized) {
		return; /* it comes with its parent */
	}
	bool answers =
	    next->width != surface->current.width || next->height != surface->current.height;
	if (root && toplevel->xdg_toplevel != NULL) {
		uint32_t serial = toplevel->xdg_toplevel->base->pending.configure_serial;
		answers = (int32_t)(serial - resize->serial) >= 0;
	}
	if (!answers) {
		return;
	}
	if ((resize->waits || resize->keeps) && find_held(server, toplevel, surface) == NULL) {
		struct held_commit *held = shale_xcalloc(1, sizeof(*held));
		*held = (struct held_commit){.surface = surface,
					     .seq = wlr_surface_lock_pending(surface),
					     .toplevel = toplevel,
					     .destroy.notify = held_surface_destroy};
		wl_list_insert(&server->resizes.held, &held->link);
		wl_signal_add(&surface->events.destroy, &held->destroy);
	}
	if (root) {
		resize->late = false;
		resize->answered = true;
		if (resize->waits) {
			schedule_settle(server);
		}
	}
}

void shale_resizes_end(struct shale_server *server) {
	start_waiting(server, false);
	struct shale_toplevel *top, *tmp;
	wl_list_for_each_safe(top, tmp, &server->capture_toplevels, capture_link) {
		shale_resize_release(top);
	}
}

void shale_resizes_init(struct shale_server *server) {
	wl_list_init(&server->resizes.held);
	server->resizes.limit = wl_event_loop_add_timer(
	    wl_display_get_event_loop(server->wl_display), limit_reached, server);
}

void shale_resizes_finish(struct shale_server *server) {
	wl_event_source_remove(server->resizes.limit);
	if (server->resizes.idle != NULL) {
		wl_event_source_remove(server->resizes.idle);
	}
}
