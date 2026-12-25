// SPDX-License-Identifier: BSD-2-Clause
/* Output mirroring. A mirror leaves the logical layout (no monitor, subspaces
 * or layer surfaces) but stays powered, and each of its frames copies the
 * source output's latest committed buffer, letterboxed to the mirror's mode.
 * An output positioned overlapping a larger one becomes a region mirror: it
 * shows just the part of the source under its rectangle, black elsewhere.
 * While the session is locked a mirror shows black until its source has
 * presented a lock-covered frame, so cloning never leaks the desktop. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/box.h>
#include <wlr/util/transform.h>

#include "shale.h"

static bool has_mirrors(struct shale_server *server, struct shale_output *source) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->mirror_source == source) {
			return true;
		}
	}
	return false;
}

static void release_frame(struct shale_output *source) {
	if (source->mirror_frame != NULL) {
		wlr_buffer_unlock(source->mirror_frame);
		source->mirror_frame = NULL;
	}
}

/* A source composes its frames: in direct scanout the frame is the buffer of a client, without the
 * place and crop. */
static void set_source(struct shale_output *output, struct shale_output *source) {
	struct shale_output *old = output->mirror_source;
	output->mirror_source = source;
	shale_events_changed(output->server, SHALE_EVENTS_MONITORS);
	if (source != NULL) {
		wlr_output_lock_attach_render(source->wlr_output, true);
	}
	if (old != NULL) {
		wlr_output_lock_attach_render(old->wlr_output, false);
		if (!has_mirrors(output->server, old)) {
			release_frame(old);
		}
	}
}

static void schedule_mirror(struct shale_output *output) {
	output->mirror_stale = true;
	wlr_output_schedule_frame(output->wlr_output);
}

static void schedule_mirrors(struct shale_server *server, struct shale_output *source) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->mirror_source == source) {
			schedule_mirror(output);
		}
	}
}

static void source_commit(struct wl_listener *listener, void *data) {
	struct shale_output *source = wl_container_of(listener, source, mirror_commit);
	const struct wlr_output_event_commit *event = data;
	if (source->mirror_source != NULL &&
	    (event->state->committed & (WLR_OUTPUT_STATE_ENABLED | WLR_OUTPUT_STATE_MODE |
					WLR_OUTPUT_STATE_SCALE | WLR_OUTPUT_STATE_TRANSFORM))) {
		schedule_mirror(source);
	}
	if (!has_mirrors(source->server, source)) {
		release_frame(source);
		return;
	}
	if ((event->state->committed & WLR_OUTPUT_STATE_BUFFER) && event->state->buffer != NULL) {
		release_frame(source);
		source->mirror_frame = wlr_buffer_lock(event->state->buffer);
		source->mirror_frame_seq = source->wlr_output->commit_seq;
	}
	schedule_mirrors(source->server, source);
}

void shale_mirror_output_init(struct shale_output *output) {
	output->mirror_commit.notify = source_commit;
	wl_signal_add(&output->wlr_output->events.commit, &output->mirror_commit);
}

static void clear_source(struct shale_output *output) {
	set_source(output, NULL);
	output->mirror_region = false;
	output->mirror_showing = false;
}

/* The caller looks at what overlaps. */
static void leave_source(struct shale_server *server, struct shale_output *output) {
	clear_source(output);
	/* Also one that sleeps: it is a monitor when it wakes. */
	wlr_output_create_global(output->wlr_output, server->wl_display);
	bool was_unbound = output->monitor == 0;
	shale_output_apply_configuration(server, output, true, false, 0, 0);
	if (was_unbound && output->monitor != 0) {
		shale_lua_output_bound(output);
	}
	wlr_output_schedule_frame(output->wlr_output);
	shale_output_management_update(server);
}

void shale_mirror_end(struct shale_output *output) {
	struct shale_output *other;
	wl_list_for_each(other, &output->server->outputs, link) {
		if (other != output && other->mirror_source == output) {
			leave_source(output->server, other);
		}
	}
	clear_source(output);
}

void shale_mirror_output_finish(struct shale_output *output) {
	shale_mirror_end(output);
	wl_list_remove(&output->mirror_commit.link);
	release_frame(output);
}

bool shale_output_mirror(struct shale_server *server, struct shale_output *output,
			 struct shale_output *source, char *err, size_t errlen) {
	if (output == NULL || source == NULL) {
		snprintf(err, errlen, "no such monitor");
		return false;
	}
	/* Mirroring a mirror clones its source rather than chaining copies. */
	if (source->mirror_source != NULL) {
		source = source->mirror_source;
	}
	if (source == output) {
		snprintf(err, errlen, "a monitor cannot mirror itself");
		return false;
	}
	if (!output->wlr_output->enabled || !source->wlr_output->enabled || source->monitor == 0) {
		snprintf(err, errlen, "both monitors must be on");
		return false;
	}
	if (has_mirrors(server, output)) {
		snprintf(err, errlen, "another monitor mirrors %s, so it cannot mirror one itself",
			 output->wlr_output->name);
		return false;
	}
	if (output->mirror_source == source) {
		return true;
	}
	set_source(output, source);
	output->mirror_region = false;
	/* Layout removal alone leaves a live scene output behind. Surfaces
	 * can pick it for frame pacing even though mirror frames never send
	 * scene frame callbacks, starving their next commits. */
	if (output->scene_output != NULL) {
		wlr_scene_output_destroy(output->scene_output);
		output->scene_output = NULL;
	}
	/* The hardware stays on to show the copies. */
	shale_output_leave_layout(server, output);
	shale_layer_close_output(server, output->wlr_output);
	/* Clients see one logical monitor. A wl_output outside the layout
	 * would also trip wlroots' xdg-output, which requires layout
	 * membership for every advertised output. */
	wlr_output_destroy_global(output->wlr_output);
	output->mirror_frames = 0;
	wlr_output_schedule_frame(source->wlr_output);
	schedule_mirror(output);
	shale_output_management_update(server);
	return true;
}

void shale_output_unmirror(struct shale_server *server, struct shale_output *output) {
	if (output->mirror_source == NULL) {
		return;
	}
	leave_source(server, output);
	shale_mirror_update_overlap(server);
}

/* Maps the overlap of a region mirror and its source to a box in the source
 * texture and a box in the mirror's buffer. Both buffers are stored before
 * their output transform, so the boxes are worked out upright and then
 * carried back through each transform. */
static bool region_boxes(struct shale_output *output, struct wlr_texture *texture,
			 struct wlr_buffer *buffer, struct wlr_fbox *src, struct wlr_box *dst) {
	struct shale_output *source = output->mirror_source;
	struct wlr_box from, to = {.x = output->place_x, .y = output->place_y};
	struct wlr_box overlap;
	wlr_output_layout_get_box(output->server->output_layout, source->wlr_output, &from);
	wlr_output_effective_resolution(output->wlr_output, &to.width, &to.height);
	if (wlr_box_empty(&from) || wlr_box_empty(&to) ||
	    !wlr_box_intersection(&overlap, &from, &to)) {
		return false;
	}
	enum wl_output_transform st = source->wlr_output->transform;
	enum wl_output_transform mt = output->wlr_output->transform;
	int sw = (int)texture->width, sh = (int)texture->height;
	int mw = buffer->width, mh = buffer->height;
	if (st & WL_OUTPUT_TRANSFORM_90) {
		sw = (int)texture->height;
		sh = (int)texture->width;
	}
	if (mt & WL_OUTPUT_TRANSFORM_90) {
		mw = buffer->height;
		mh = buffer->width;
	}
	double sx = (double)sw / from.width, sy = (double)sh / from.height;
	double mx = (double)mw / to.width, my = (double)mh / to.height;
	struct wlr_fbox upright_src = {
	    .x = (overlap.x - from.x) * sx,
	    .y = (overlap.y - from.y) * sy,
	    .width = overlap.width * sx,
	    .height = overlap.height * sy,
	};
	int x0 = (int)lround((overlap.x - to.x) * mx);
	int y0 = (int)lround((overlap.y - to.y) * my);
	struct wlr_box upright_dst = {
	    .x = x0,
	    .y = y0,
	    .width = (int)lround((overlap.x - to.x + overlap.width) * mx) - x0,
	    .height = (int)lround((overlap.y - to.y + overlap.height) * my) - y0,
	};
	*src = shale_box_in_buffer(&upright_src, st, sw, sh);
	wlr_box_transform(dst, &upright_dst, wlr_output_transform_invert(mt), mw, mh);
	return true;
}

/* False: the mirror is black. A frame of the source from before the lock would show windows. */
static bool can_show_source(const struct shale_output *output) {
	const struct shale_output *source = output->mirror_source;
	if (!source->wlr_output->enabled || source->mirror_frame == NULL ||
	    output->power_off_pending) {
		return false;
	}
	return !output->server->session_locked ||
	       (source->lock_presented &&
		(int32_t)(source->mirror_frame_seq - source->lock_commit_seq) >= 0);
}

/* The picture as large as it fits, in the middle. */
static struct wlr_box fit_box(const struct wlr_texture *texture, const struct wlr_buffer *buffer,
			      enum wl_output_transform transform) {
	int tw = (int)texture->width, th = (int)texture->height;
	if (transform & WL_OUTPUT_TRANSFORM_90) {
		int swap = tw;
		tw = th;
		th = swap;
	}
	double scale = (double)buffer->width / tw;
	if ((double)buffer->height / th < scale) {
		scale = (double)buffer->height / th;
	}
	int w = (int)(tw * scale), h = (int)(th * scale);
	return (struct wlr_box){(buffer->width - w) / 2, (buffer->height - h) / 2, w, h};
}

/* Returns what it drew, which the pass needs until it is submitted, or NULL. */
static struct wlr_texture *draw_source(struct shale_output *output, struct wlr_render_pass *pass,
				       struct wlr_buffer *buffer) {
	struct wlr_output *wo = output->wlr_output;
	struct shale_output *source = output->mirror_source;
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, source->mirror_frame);
	if (texture == NULL) {
		return NULL;
	}
	/* Undo the source's transform, then apply the mirror's own. */
	enum wl_output_transform transform = wlr_output_transform_compose(
	    wlr_output_transform_invert(source->wlr_output->transform), wo->transform);
	struct wlr_fbox src_box = {0};
	struct wlr_box dst_box;
	if (!output->mirror_region) {
		dst_box = fit_box(texture, buffer, transform);
	} else if (!region_boxes(output, texture, buffer, &src_box, &dst_box)) {
		wlr_texture_destroy(texture);
		return NULL;
	}
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
					      .texture = texture,
					      .src_box = src_box,
					      .dst_box = dst_box,
					      .transform = transform,
					      .filter_mode = WLR_SCALE_FILTER_BILINEAR,
					  });
	return texture;
}

void shale_mirror_render(struct shale_output *output) {
	struct shale_server *server = output->server;
	struct shale_output *source = output->mirror_source;
	struct wlr_output *wo = output->wlr_output;
	bool lock_attempt =
	    server->session_locked && !output->lock_presented && !output->lock_frame_pending;
	/* Each commit brings the next frame event: without this a mirror draws at full rate for
	 * ever. A recording that missed a frame asks for one (needs_frame). */
	if (!output->mirror_stale && !wo->needs_frame &&
	    !(server->session_locked && !output->lock_presented) &&
	    !(output->power_off_pending && !output->power_black_committed)) {
		return;
	}
	bool show = can_show_source(output);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	struct wlr_buffer *buffer = NULL;
	shale_hdr_switch(output, &state);
	bool ok = wlr_output_configure_primary_swapchain(wo, &state, &wo->swapchain) &&
		  (buffer = wlr_swapchain_acquire(wo->swapchain)) != NULL;
	struct wlr_render_pass *pass =
	    ok ? wlr_renderer_begin_buffer_pass(wo->renderer, buffer, NULL) : NULL;
	ok = pass != NULL;
	bool source_shown = false;
	if (pass != NULL) {
		wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
						   .box = {0, 0, buffer->width, buffer->height},
						   .color = {0, 0, 0, 1},
					       });
		struct wlr_texture *texture = show ? draw_source(output, pass, buffer) : NULL;
		source_shown = texture != NULL;
		ok = wlr_render_pass_submit(pass);
		wlr_texture_destroy(texture);
	}
	if (buffer != NULL) {
		if (ok) {
			wlr_output_state_set_buffer(&state, buffer);
		}
		wlr_buffer_unlock(buffer);
	}
	if (ok && lock_attempt) {
		output->lock_frame_pending = true;
		output->lock_commit_seq = wo->commit_seq + 1;
	}
	ok = ok && shale_vrr_commit(output, &state);
	wlr_output_state_finish(&state);
	if (!ok) {
		if (lock_attempt) {
			output->lock_frame_pending = false;
		}
		shale_output_retry_frame(output);
		return;
	}
	shale_output_commit_succeeded(output);
	output->mirror_stale = false;
	output->mirror_frames++;
	output->mirror_showing = source_shown;
	if (output->power_off_pending && !output->power_animation.active) {
		output->power_black_committed = true;
	}
	/* Keep refreshing until a lock-covered source frame is on screen. */
	if (server->session_locked && !show && source->wlr_output->enabled) {
		schedule_mirror(output);
	}
}

static const char *mirror_setting(struct shale_server *server, struct shale_output *output) {
	char key[320], identity[SHALE_MONITOR_IDENTITY_SIZE];
	snprintf(key, sizeof(key), "mirror.%s", output->wlr_output->name);
	const char *value = shale_config_get(server, key);
	if (value != NULL && value[0] != '\0') {
		return value;
	}
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	snprintf(key, sizeof(key), "mirror.%s", identity);
	value = shale_config_get(server, key);
	return value != NULL && value[0] != '\0' ? value : NULL;
}

static struct shale_output *find_source(struct shale_server *server, struct shale_output *mirror,
					const char *name) {
	if (strcmp(name, "primary") == 0) {
		return shale_monitor_output(server, shale_primary_monitor(server));
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output == mirror) {
			continue;
		}
		char identity[SHALE_MONITOR_IDENTITY_SIZE];
		shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
		if (strcmp(name, output->wlr_output->name) == 0 || strcmp(name, identity) == 0 ||
		    (output->monitor != 0 &&
		     shale_monitor_matches_name(server, output->monitor, name))) {
			return output;
		}
	}
	return NULL;
}

void shale_mirror_update_all(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (!output->wlr_output->enabled) {
			continue;
		}
		const char *want = mirror_setting(server, output);
		if (want == NULL) {
			if (output->mirror_from_config) {
				output->mirror_from_config = false;
				shale_output_unmirror(server, output);
			}
			continue;
		}
		struct shale_output *source = find_source(server, output, want);
		if (source == NULL || source == output || source == output->mirror_source ||
		    !source->wlr_output->enabled ||
		    (source->mirror_source != NULL &&
		     !source->mirror_source->wlr_output->enabled)) {
			continue; /* the next update has them both on */
		}
		char err[128];
		if (shale_output_mirror(server, output, source, err, sizeof(err))) {
			output->mirror_from_config = true;
		} else {
			shale_config_report_error(server, "mirror.%s: %s", output->wlr_output->name,
						  err);
		}
	}
}

static void overlap_box(struct shale_output *output, struct wlr_box *box) {
	if (output->mirror_region) {
		box->x = output->place_x;
		box->y = output->place_y;
		wlr_output_effective_resolution(output->wlr_output, &box->width, &box->height);
		return;
	}
	wlr_output_layout_get_box(output->server->output_layout, output->wlr_output, box);
}

/* Largest first, so a smaller output placed on a larger one mirrors it; equal sizes favour the
 * primary, then the earlier-connected output. Returns how many there are. */
static int sort_by_size(struct shale_server *server, struct shale_output **order) {
	int count = 0;
	shale_id primary = shale_primary_monitor(server);
	struct shale_output *output;
	/* Oldest first: the list keeps new outputs at its head. */
	wl_list_for_each_reverse(output, &server->outputs, link) {
		struct wlr_box box;
		overlap_box(output, &box);
		/* Explicit mirrors keep their source wherever they sit. */
		if (!output->wlr_output->enabled || wlr_box_empty(&box) ||
		    (output->mirror_source != NULL && !output->mirror_region)) {
			continue;
		}
		int area = box.width * box.height, i = count++;
		bool is_primary = primary != 0 && output->monitor == primary;
		for (; i > 0; i--) {
			struct wlr_box prev;
			overlap_box(order[i - 1], &prev);
			int prev_area = prev.width * prev.height;
			if (prev_area > area || (prev_area == area && !is_primary)) {
				break;
			}
			order[i] = order[i - 1];
		}
		order[i] = output;
	}
	return count;
}

/* They are not larger, so the loop comes to them later and finds what they lie over then. */
static void release_parts(struct shale_output *output) {
	struct shale_output *other;
	wl_list_for_each(other, &output->server->outputs, link) {
		if (other->mirror_source == output && other->mirror_region) {
			leave_source(output->server, other);
		}
	}
}

/* When its source wakes, this is looked at again. */
static bool waits_for_source(struct shale_output *output, const struct wlr_box *box) {
	struct wlr_box source, overlap;
	if (!output->mirror_region || output->mirror_source->wlr_output->enabled) {
		return false;
	}
	overlap_box(output->mirror_source, &source);
	return wlr_box_intersection(&overlap, box, &source);
}

void shale_mirror_update_overlap(struct shale_server *server) {
	if (server->mirror_overlap_reconciling) {
		return;
	}
	server->mirror_overlap_reconciling = true;
	int length = wl_list_length(&server->outputs);
	struct shale_output **order =
	    (struct shale_output **)shale_xcalloc(length > 0 ? length : 1, sizeof(*order));
	struct shale_output **hosts =
	    (struct shale_output **)shale_xcalloc(length > 0 ? length : 1, sizeof(*hosts));
	int count = sort_by_size(server, order), host_count = 0;
	for (int i = 0; i < count; i++) {
		struct shale_output *output = order[i];
		struct wlr_box box, host_box, overlap;
		overlap_box(output, &box);
		struct shale_output *host = NULL;
		for (int j = 0; j < host_count && host == NULL; j++) {
			overlap_box(hosts[j], &host_box);
			if (wlr_box_intersection(&overlap, &box, &host_box)) {
				host = hosts[j];
			}
		}
		if (host != NULL ? output->mirror_region && output->mirror_source == host
				 : waits_for_source(output, &box)) {
			continue;
		}
		if (host != NULL) {
			release_parts(output);
		}
		char err[128];
		if (host != NULL && shale_output_mirror(server, output, host, err, sizeof(err))) {
			output->mirror_region = true;
			schedule_mirror(output);
			shale_output_management_update(server);
			continue;
		}
		if (host != NULL) {
			shale_log_error("%s overlaps %s: %s", output->wlr_output->name,
					host->wlr_output->name, err);
			wlr_output_layout_add_auto(server->output_layout, output->wlr_output);
		}
		if (output->mirror_region) {
			shale_output_unmirror(server, output);
		}
		hosts[host_count++] = output;
	}
	free((void *)hosts);
	free((void *)order);
	server->mirror_overlap_reconciling = false;
}
