// SPDX-License-Identifier: BSD-2-Clause
/* Which windows and monitors a program records. A screenshot is one picture, so a recording starts
 * when the same program asks for a second one of the same thing. wlroots has no signal for a
 * request, so shale looks before each frame that could answer one. */
#include <stdlib.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>

#include "shale.h"

#define SECOND_PICTURE_MS 100	 /* a recorder on a still monitor has asked again by then */
#define NO_MORE_PICTURES_MS 1000 /* wlr-screencopy does not say when a recording ends */

/* A session of ext-image-copy-capture. */
struct shale_recording {
	struct wl_list link; /* server->recordings */
	struct shale_server *server;
	struct shale_toplevel *toplevel; /* NULL: the monitor */
	struct wlr_output *output; /* the monitor, or the one that wlroots makes for a window */
	struct wlr_ext_image_copy_capture_session_v1 *session;
	bool has_first, took_first, records;
	struct wl_event_source *timer;
	struct wl_listener first_gone, precommit, destroy;
};

/* A client of wlr-screencopy and a monitor. */
struct shale_copier {
	struct wl_list link; /* server->copiers */
	struct shale_server *server;
	const struct wl_client *client;
	struct wlr_output *output;
	struct wl_resource *picture; /* the last one that it asked for, NULL: it is gone */
	bool took_first, records;
	struct wl_event_source *timer;
	struct wl_listener picture_gone, client_gone;
};

static struct wl_event_source *add_timer(struct shale_server *server, wl_event_loop_timer_func_t f,
					 void *data) {
	return wl_event_loop_add_timer(wl_display_get_event_loop(server->wl_display), f, data);
}

/* --- ext-image-copy-capture */
static void look_at_session(struct shale_recording *r) {
	struct wlr_ext_image_copy_capture_frame_v1 *frame = r->session->frame;
	if (r->records || frame == NULL || !frame->capturing) {
		return;
	}
	if (r->took_first) {
		r->records = true;
		shale_events_changed(r->server, 0);
	} else if (!r->has_first) {
		r->has_first = true;
		wl_signal_add(&frame->events.destroy, &r->first_gone);
	}
}

static int second_picture(void *data) {
	look_at_session(data);
	return 0;
}

static void first_gone(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_recording *r = wl_container_of(listener, r, first_gone);
	wl_list_remove(&r->first_gone.link);
	wl_list_init(&r->first_gone.link);
	r->took_first = true;
	wl_event_source_timer_update(r->timer, SECOND_PICTURE_MS);
}

static void session_precommit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_recording *r = wl_container_of(listener, r, precommit);
	look_at_session(r);
}

static void session_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_recording *r = wl_container_of(listener, r, destroy);
	if (r->records) {
		shale_events_changed(r->server, 0);
	}
	wl_event_source_remove(r->timer);
	wl_list_remove(&r->first_gone.link);
	wl_list_remove(&r->precommit.link);
	wl_list_remove(&r->destroy.link);
	wl_list_remove(&r->link);
	free(r);
}

void shale_recording_watch(struct shale_server *server,
			   struct wlr_ext_image_copy_capture_session_v1 *session,
			   struct wlr_output *output, struct shale_toplevel *toplevel) {
	struct shale_recording *r = shale_xcalloc(1, sizeof(*r));
	r->server = server;
	r->toplevel = toplevel;
	r->output = output;
	r->session = session;
	r->timer = add_timer(server, second_picture, r);
	if (r->timer == NULL) {
		free(r);
		return;
	}
	r->first_gone.notify = first_gone;
	wl_list_init(&r->first_gone.link);
	r->precommit.notify = session_precommit;
	wl_signal_add(&output->events.precommit, &r->precommit);
	r->destroy.notify = session_destroyed;
	wl_signal_add(&session->events.destroy, &r->destroy);
	wl_list_insert(&server->recordings, &r->link);
}

/* --- wlr-screencopy */
static void free_copier(struct shale_copier *c) {
	if (c->records) {
		shale_events_changed(c->server, 0);
	}
	wl_event_source_remove(c->timer);
	wl_list_remove(&c->picture_gone.link);
	wl_list_remove(&c->client_gone.link);
	wl_list_remove(&c->link);
	free(c);
}

/* The next frame with a change answers it. */
static bool copier_waits(const struct shale_copier *c) {
	const struct wlr_screencopy_frame_v1 *frame;
	wl_list_for_each(frame, &c->server->screencopy_manager->frames, link) {
		if (frame->resource == c->picture && frame->buffer != NULL) {
			return true;
		}
	}
	return false;
}

static void look_at_copies(struct shale_server *server, struct wlr_output *output);

static int no_more_pictures(void *data) {
	struct shale_copier *c = data;
	look_at_copies(c->server, c->output); /* a still monitor has no frame that would do it */
	if (!copier_waits(c)) {
		free_copier(c);
	}
	return 0;
}

static void picture_gone(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_copier *c = wl_container_of(listener, c, picture_gone);
	wl_list_remove(&c->picture_gone.link);
	wl_list_init(&c->picture_gone.link);
	c->picture = NULL;
	wl_event_source_timer_update(c->timer, NO_MORE_PICTURES_MS);
}

static void client_gone(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_copier *c = wl_container_of(listener, c, client_gone);
	free_copier(c);
}

static struct shale_copier *find_copier(struct shale_server *server, struct wl_client *client,
					struct wlr_output *output) {
	struct shale_copier *c;
	wl_list_for_each(c, &server->copiers, link) {
		if (c->client == client && c->output == output) {
			return c;
		}
	}
	c = shale_xcalloc(1, sizeof(*c));
	c->server = server;
	c->client = client;
	c->output = output;
	c->timer = add_timer(server, no_more_pictures, c);
	if (c->timer == NULL) {
		free(c);
		return NULL;
	}
	c->picture_gone.notify = picture_gone;
	wl_list_init(&c->picture_gone.link);
	c->client_gone.notify = client_gone;
	wl_client_add_destroy_listener(client, &c->client_gone);
	wl_list_insert(&server->copiers, &c->link);
	return c;
}

/* A picture counts as the second one when the first one is done: a program can ask for two parts of
 * a monitor at once. */
static void look_at_copies(struct shale_server *server, struct wlr_output *output) {
	struct wlr_screencopy_frame_v1 *frame;
	wl_list_for_each(frame, &server->screencopy_manager->frames, link) {
		if (frame->output != output || frame->buffer == NULL) {
			continue;
		}
		struct shale_copier *c =
		    find_copier(server, wl_resource_get_client(frame->resource), output);
		if (c == NULL || c->picture == frame->resource || copier_waits(c)) {
			continue;
		}
		if (c->took_first && !c->records) {
			c->records = true;
			shale_events_changed(server, 0);
		}
		c->took_first = true;
		wl_list_remove(&c->picture_gone.link);
		c->picture = frame->resource;
		wl_resource_add_destroy_listener(c->picture, &c->picture_gone);
	}
}

void shale_recording_precommit(struct shale_output *output) {
	if (output->server->screencopy_manager != NULL) {
		look_at_copies(output->server, output->wlr_output);
	}
}

void shale_recording_output_finish(struct shale_output *output) {
	struct shale_copier *c, *next;
	wl_list_for_each_safe(c, next, &output->server->copiers, link) {
		if (c->output == output->wlr_output) {
			free_copier(c);
		}
	}
}

/* --- the windows */
/* A mirror shows the windows of another monitor. */
static bool shows_on(struct shale_toplevel *toplevel, const struct wlr_output *recorded) {
	struct shale_server *server = toplevel->server;
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == recorded) {
			const struct shale_output *source =
			    output->mirror_source != NULL ? output->mirror_source : output;
			struct wlr_box box = shale_monitor_box(server, source->monitor);
			return wlr_box_intersection(&box, &box, &toplevel->box);
		}
	}
	return false;
}

bool shale_toplevel_is_recorded(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	bool shows = !server->session_locked && toplevel->privacy == SHALE_PRIVATE_NO &&
		     shale_toplevel_is_visible(toplevel);
	const struct shale_recording *r;
	wl_list_for_each(r, &server->recordings, link) {
		if (r->records && (r->toplevel != NULL ? r->toplevel == toplevel
						       : shows && shows_on(toplevel, r->output))) {
			return true;
		}
	}
	const struct shale_copier *c;
	wl_list_for_each(c, &server->copiers, link) {
		if (c->records && shows && shows_on(toplevel, c->output)) {
			return true;
		}
	}
	return false;
}
