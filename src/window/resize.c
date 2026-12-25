// SPDX-License-Identifier: BSD-2-Clause
/* A change of size on the monitor. The windows of one layout change start in the same frame, when
 * each client has drawn its new size, and after LIMIT_MS without the late ones. Until then the
 * picture stands: its box does not move, and a client that has answered has its commit held. A
 * window that shrinks needs no answer if it is animated, nor when a window opens beside it, which
 * comes at once: its old picture fills what its new content leaves free in the box, or its new
 * content covers the box. An answer to an older request is held too, and the window waits on.
 *
 * A held commit is a program that stands still, so each end of the wait lets go of it. */
#include <stdlib.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

#define LIMIT_MS 150
#define MOST_HELD 8 /* each has a buffer, and all are applied at once */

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

static bool asks_more(const struct wlr_xdg_toplevel *xdg, int32_t width, int32_t height) {
	return xdg->scheduled.width > width || xdg->scheduled.height > height;
}

/* Asked two times in a row, a program first draws the size that it was asked for before. When that
 * is less than the box, the picture stands until the last answer. */
static bool find_outdated(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	const struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (xdg == NULL) {
		return false;
	}
	if (!toplevel->resize.answered && find_held(toplevel->server, toplevel, surface) != NULL) {
		return true;
	}
	if (xdg->base->pending.configure_serial != xdg->base->current.configure_serial &&
	    asks_more(xdg, xdg->pending.width, xdg->pending.height)) {
		return true;
	}
	const struct wlr_xdg_surface_configure *sent;
	wl_list_for_each(sent, &xdg->base->configure_list, link) {
		if (asks_more(xdg, sent->toplevel_configure->width,
			      sent->toplevel_configure->height)) {
			return true;
		}
	}
	return false;
}

/* From the picture that it has to the size that it was asked for. A client can have drawn less
 * than it was asked for, as a terminal: only another size than the last one is a change. */
static struct size_change find_change(struct shale_toplevel *toplevel) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	const struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (surface != NULL && find_outdated(toplevel, surface)) {
		return (struct size_change){.grows = true};
	}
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

int shale_resize_update_filled(struct shale_toplevel *toplevel) {
	const int was = toplevel->filled;
	if (!toplevel->resize.waits) {
		toplevel->filled = shale_toplevel_is_fullscreen(toplevel)  ? 2
				   : shale_toplevel_is_maximized(toplevel) ? 1
									   : 0;
	}
	return was;
}

/* Beside its old picture a film would show twice. Letters would jump to another size, so a window
 * is one picture only if its client says so, or if it was the whole monitor. */
static bool is_one_picture(struct shale_toplevel *toplevel, int filled) {
	return filled > toplevel->filled ||
	       (shale_toplevel_scale_animating(toplevel) && toplevel->anim.covers) ||
	       shale_protocols_shows_picture(toplevel);
}

/* From the picture on the monitor to the box. The client has its new size from the start, and what
 * the box still has more than that shows the old picture, or the new one covers it. All start at
 * one time: a commit in between takes some ms, and tiles that move together would come apart. */
static void start(struct shale_toplevel *toplevel, uint32_t now) {
	const struct shale_anim_kind_spec spec = find_animation(toplevel);
	struct wlr_box from = shale_toplevel_effect_box(toplevel);
	toplevel->resize.waits = toplevel->resize.answers = toplevel->resize.full = false;
	const int filled = shale_resize_update_filled(toplevel);
	const bool shrinks = from.width > toplevel->box.width || from.height > toplevel->box.height;
	const bool covers = shrinks && is_one_picture(toplevel, filled);
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	const struct wlr_box last = surface == NULL
					? (struct wlr_box){0}
					: shale_toplevel_content_geometry(toplevel, surface);
	if (spec.duration_ms > 0 && covers) {
		shale_toplevel_leave_cover(toplevel);
	} else {
		shale_toplevel_drop_cover(toplevel);
		if (spec.duration_ms > 0 && shrinks) {
			shale_toplevel_leave_picture(toplevel);
		}
	}
	const bool covered = toplevel->anim.covers;
	toplevel->anim.covers = false; /* the way of before would end the cover of the next one */
	let_go(toplevel->server, toplevel);
	toplevel->anim.covers = covered;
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
	toplevel->anim.covers = covers;
	toplevel->anim.last = (struct shale_isize){last.width, last.height};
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
	shale_pointer_schedule_lookup(server);
}

/* The end of the turn: all boxes of the change are known, and the clients have been asked. */
static void settle(void *data) {
	struct shale_server *server = data;
	struct shale_resizes *resizes = &server->resizes;
	resizes->idle = NULL;
	let_go(server, NULL);
	bool grows = !resizes->opens, new_answers = false, answers = false, waits = false;
	resizes->opens = false;
	struct shale_toplevel *top, *tmp;
	wl_list_for_each_safe(top, tmp, &server->capture_toplevels, capture_link) {
		if (top->resize.waits && top->resize.full) {
			start(top, shale_now_msec());
		}
	}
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

void shale_resize_cancel(struct shale_toplevel *toplevel) {
	if (!toplevel->resize.waits) {
		return;
	}
	do { /* the size that its client chose comes with a held commit, and waits again */
		toplevel->resize.waits = toplevel->resize.answers = toplevel->resize.full = false;
		let_go(toplevel->server, toplevel);
	} while (toplevel->resize.waits);
	shale_resize_update_filled(toplevel);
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
	bool is_outdated = false;
	if (root && toplevel->xdg_toplevel != NULL) {
		uint32_t serial = toplevel->xdg_toplevel->base->pending.configure_serial;
		is_outdated = answers && resize->waits && (int32_t)(serial - resize->serial) < 0;
		answers = (int32_t)(serial - resize->serial) >= 0;
	}
	if (!answers && !is_outdated) {
		return;
	}
	if (is_outdated) { /* many draw the next size only after the frame of this one */
		struct wl_resource *callback, *tmp;
		wl_resource_for_each_safe(callback, tmp, &next->frame_callback_list) {
			wl_callback_send_done(callback, shale_now_msec());
			wl_resource_destroy(callback);
		}
	}
	if (resize->waits && find_held(server, toplevel, surface) == NULL) {
		struct held_commit *held = shale_xcalloc(1, sizeof(*held));
		*held = (struct held_commit){.surface = surface,
					     .seq = wlr_surface_lock_pending(surface),
					     .toplevel = toplevel,
					     .destroy.notify = held_surface_destroy};
		wl_list_insert(&server->resizes.held, &held->link);
		wl_signal_add(&surface->events.destroy, &held->destroy);
	}
	if (resize->waits && wl_list_length(&surface->cached) >= MOST_HELD) {
		resize->full = true;
		schedule_settle(server);
	}
	if (root && !is_outdated) {
		resize->late = false;
		resize->answered = true;
		if (resize->waits) {
			schedule_settle(server);
		}
	}
}

void shale_resizes_end(struct shale_server *server) {
	start_waiting(server, false);
	let_go(server, NULL);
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
