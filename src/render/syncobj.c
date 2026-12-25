// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/backend.h>
#include <wlr/render/drm_syncobj.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include "render/fx/scene.h"
#include "shale.h"

struct syncobj_surface {
	struct shale_syncobj *owner;
	struct wlr_surface *surface;
	struct wl_listener commit, destroy;
	struct wl_list link;
};
struct syncobj_buffer {
	struct shale_syncobj *owner;
	struct wlr_scene_buffer *buffer;
	struct wl_listener sample;
	struct wlr_addon addon;
	struct wl_list link;
};
struct syncobj_wait {
	struct wlr_buffer *buffer;
	struct wlr_drm_syncobj_timeline *timeline;
	struct wlr_drm_syncobj_timeline_waiter waiter;
	struct wl_list link;
	bool initialized;
};
struct shale_syncobj {
	struct shale_server *server;
	struct wlr_linux_drm_syncobj_manager_v1 *manager;
	struct wl_list surfaces, buffers, waits;
	struct wl_listener new_surface;
};
void shale_scene_buffer_copy_buffer(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source,
				    const pixman_region32_t *damage) {
	/* Snapshot nodes are independent consumers of the same producer buffer.
	 * Preserve its acquire dependency as well as its contents. */
	struct wlr_scene_buffer_set_buffer_options options = {
	    .damage = damage,
	    .wait_timeline = source->WLR_PRIVATE.wait_timeline,
	    .wait_point = source->WLR_PRIVATE.wait_point};
	wlr_scene_buffer_set_buffer_with_options(copy, source->buffer, &options);
	fx_buffer_set_opaque(copy, fx_buffer_opaque(copy));
}
static void wait_destroy(struct syncobj_wait *wait) {
	if (wait->initialized) {
		wlr_drm_syncobj_timeline_waiter_finish(&wait->waiter);
	}
	wl_list_remove(&wait->link);
	wlr_buffer_unlock(wait->buffer);
	wlr_drm_syncobj_timeline_unref(wait->timeline);
	free(wait);
}
static void ready(struct wlr_drm_syncobj_timeline_waiter *waiter) {
	struct syncobj_wait *wait = wl_container_of(waiter, wait, waiter);
	wait_destroy(wait);
}
static void sampled(struct wl_listener *listener, void *data) {
	struct syncobj_buffer *entry = wl_container_of(listener, entry, sample);
	struct wlr_scene_output_sample_event *event = data;
	if (!event->release_timeline || !entry->buffer->buffer) {
		return;
	}
	/* Keep the producer buffer locked until this consumer's GPU read has
	 * completed. This also covers copied snapshots and secondary outputs,
	 * whose samples aren't covered by wlroots' primary-surface pacing. */
	struct syncobj_wait *wait = shale_xcalloc(1, sizeof(*wait));
	wait->buffer = wlr_buffer_lock(entry->buffer->buffer);
	wait->timeline = wlr_drm_syncobj_timeline_ref(event->release_timeline);
	wl_list_insert(&entry->owner->waits, &wait->link);
	wait->initialized = wlr_drm_syncobj_timeline_waiter_init(
	    &wait->waiter, wait->timeline, event->release_point, 0,
	    wl_display_get_event_loop(entry->owner->server->wl_display), ready);
	if (!wait->initialized) {
		/* Retain the buffer until shutdown on waiter allocation
		 * failure. Releasing early would allow the producer to
		 * overwrite a GPU read. */
		shale_log_error("cannot watch explicit GPU release; retaining buffer");
	}
}
static void buffer_destroy(struct syncobj_buffer *entry) {
	wl_list_remove(&entry->sample.link);
	wlr_addon_finish(&entry->addon);
	wl_list_remove(&entry->link);
	free(entry);
}
static void buffer_destroyed(struct wlr_addon *addon) {
	struct syncobj_buffer *entry = wl_container_of(addon, entry, addon);
	buffer_destroy(entry);
}
static const struct wlr_addon_interface sync_buffer_impl = {.name = "shale-sync-buffer",
							    .destroy = buffer_destroyed};
/* Signature fixed by wlr_scene_buffer_iterator_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void track_buffer(struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	(void)x;
	(void)y;
	struct shale_syncobj *owner = data;
	if (wlr_addon_find(&buffer->node.addons, owner, &sync_buffer_impl)) {
		return;
	}
	struct syncobj_buffer *entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = owner;
	entry->buffer = buffer;
	entry->sample.notify = sampled;
	wlr_addon_init(&entry->addon, &buffer->node.addons, owner, &sync_buffer_impl);
	wl_signal_add(&buffer->events.output_sample, &entry->sample);
	wl_list_insert(&owner->buffers, &entry->link);
}
void shale_syncobj_track_scene(struct shale_server *s) {
	if (s->syncobj && s->syncobj->manager && s->scene) {
		wlr_scene_node_for_each_buffer(&s->scene->tree.node, track_buffer, s->syncobj);
	}
}
static void surface_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct syncobj_surface *entry = wl_container_of(listener, entry, commit);
	struct wlr_surface *surface = entry->surface;
	struct wlr_linux_drm_syncobj_surface_v1_state *state =
	    wlr_linux_drm_syncobj_v1_get_surface_state(surface);
	if (state && surface->buffer && (surface->current.committed & WLR_SURFACE_STATE_BUFFER) &&
	    !wlr_linux_drm_syncobj_v1_state_signal_release_with_buffer(state,
								       &surface->buffer->base)) {
		shale_log_error("cannot retain explicit buffer release state");
		abort();
	}
}
static void surface_destroy(struct syncobj_surface *entry) {
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	free(entry);
}
static void surface_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct syncobj_surface *entry = wl_container_of(listener, entry, destroy);
	surface_destroy(entry);
}
static void new_surface(struct wl_listener *listener, void *data) {
	struct shale_syncobj *owner = wl_container_of(listener, owner, new_surface);
	struct syncobj_surface *entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = owner;
	entry->surface = data;
	entry->commit.notify = surface_committed;
	entry->destroy.notify = surface_destroyed;
	wl_signal_add(&entry->surface->events.commit, &entry->commit);
	wl_signal_add(&entry->surface->events.destroy, &entry->destroy);
	wl_list_insert(&owner->surfaces, &entry->link);
}
bool shale_syncobj_output_allowed(struct shale_server *s, struct wlr_output *output) {
	return !s->syncobj ||
	       (output->backend->features.timeline && wlr_backend_get_drm_fd(output->backend) >= 0);
}
bool shale_syncobj_init(struct shale_server *s) {
	/* The scene needs backend-created output timelines as well as renderer
	 * timelines. Nested/headless outputs without a DRM FD don't provide it.
	 */
	if (!s->backend || !s->renderer || !s->backend->features.timeline ||
	    !s->renderer->features.timeline || wlr_backend_get_drm_fd(s->backend) < 0) {
		return true;
	}
	int fd = wlr_renderer_get_drm_fd(s->renderer);
	if (fd < 0) {
		return true;
	}
	struct shale_syncobj *owner = shale_xcalloc(1, sizeof(*owner));
	owner->server = s;
	wl_list_init(&owner->surfaces);
	wl_list_init(&owner->buffers);
	wl_list_init(&owner->waits);
	owner->manager = wlr_linux_drm_syncobj_manager_v1_create(s->wl_display, 1, fd);
	if (!owner->manager) {
		free(owner);
		return false;
	}
	s->syncobj = owner;
	owner->new_surface.notify = new_surface;
	wl_signal_add(&s->compositor->events.new_surface, &owner->new_surface);
	return true;
}
void shale_syncobj_finish(struct shale_server *s) {
	struct shale_syncobj *owner = s->syncobj;
	if (!owner) {
		return;
	}
	struct syncobj_surface *surface, *stmp;
	wl_list_for_each_safe(surface, stmp, &owner->surfaces, link) {
		surface_destroy(surface);
	}
	struct syncobj_buffer *buffer, *btmp;
	wl_list_for_each_safe(buffer, btmp, &owner->buffers, link) {
		buffer_destroy(buffer);
	}
	struct syncobj_wait *wait, *wtmp;
	wl_list_for_each_safe(wait, wtmp, &owner->waits, link) {
		wait_destroy(wait);
	}
	wl_list_remove(&owner->new_surface.link);
	free(owner);
	s->syncobj = NULL;
}
