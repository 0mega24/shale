// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <stdlib.h>
#include <time.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include "shale.h"
#include "fifo-v1-server-protocol.h"
#include "commit-timing-v1-server-protocol.h"

struct pacing_commit {
	struct wl_list link;
	uint32_t seq;
	bool locked, set_barrier, wait_barrier, timestamp;
	uint64_t seconds;
	uint32_t nsec;
};
struct pacing_surface {
	struct shale_pacing *owner;
	struct wlr_surface *surface;
	struct wl_resource *fifo, *timer;
	bool pending_set, pending_wait, pending_timestamp, barrier;
	uint64_t seconds;
	uint32_t nsec;
	struct wl_list commits, link;
	struct wl_listener client_commit, applied, destroy;
};
struct shale_pacing {
	struct shale_server *server;
	struct wl_global *fifo, *timing;
	struct wl_list surfaces, resources;
	struct wl_event_source *wake;
};
static void schedule(struct shale_pacing *owner) { wl_event_source_timer_update(owner->wake, 1); }
static bool synchronized_subsurface(struct wlr_surface *surface) {
	struct wlr_subsurface *sub;
	while ((sub = wlr_subsurface_try_from_wlr_surface(surface))) {
		if (sub->synchronized) {
			return true;
		}
		if (!sub->parent) {
			break;
		}
		surface = sub->parent;
	}
	return false;
}
/* The Overview shows a hidden window too, at a pace of its own. */
static bool can_ignore_barrier(struct pacing_surface *entry) {
	if (!entry->surface->mapped || synchronized_subsurface(entry->surface)) {
		return true;
	}
	struct wlr_surface_output *output;
	wl_list_for_each(output, &entry->surface->current_outputs, link) {
		if (output->output->enabled) {
			return false;
		}
	}
	return !shale_overview_shows(entry->owner->server, entry->surface);
}
static int remaining_ms(struct pacing_commit *commit, struct timespec now) {
	if (!commit->timestamp || commit->seconds < (uint64_t)now.tv_sec ||
	    (commit->seconds == (uint64_t)now.tv_sec && commit->nsec <= (uint32_t)now.tv_nsec)) {
		return 0;
	}
	uint64_t seconds = commit->seconds - (uint64_t)now.tv_sec;
	if (seconds > (uint64_t)INT_MAX / 1000) {
		return INT_MAX;
	}
	int64_t ns = (int64_t)seconds * 1000000000 + commit->nsec - now.tv_nsec;
	int64_t ms = (ns + 999999) / 1000000;
	return ms > INT_MAX ? INT_MAX : (int)ms;
}
static int wake(void *data) {
	struct shale_pacing *owner = data;
	int next = 0;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	struct pacing_surface *entry;
	wl_list_for_each(entry, &owner->surfaces, link) {
		if (can_ignore_barrier(entry)) {
			entry->barrier = false;
		}
		while (!wl_list_empty(&entry->commits)) {
			struct pacing_commit *commit =
			    wl_container_of(entry->commits.next, commit, link);
			/* An unlocked head still awaits another readiness
			 * constraint. Its applied event will wake us,
			 * preserving commit order. */
			if (!commit->locked) {
				break;
			}
			int delay = remaining_ms(commit, now);
			if (delay) {
				if (!next || delay < next) {
					next = delay;
				}
				break;
			}
			if (commit->wait_barrier && entry->barrier) {
				break;
			}
			commit->locked = false;
			uint32_t seq = commit->seq;
			/* May synchronously apply and free several queued
			 * commits. */
			wlr_surface_unlock_cached(entry->surface, seq);
		}
	}
	wl_event_source_timer_update(owner->wake, next);
	return 0;
}
static void client_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct pacing_surface *entry = wl_container_of(listener, entry, client_commit);
	/* Ordinary commits carry no pacing state to retain, including after
	 * a client destroys its FIFO/timing protocol object. */
	if (!entry->pending_set && !entry->pending_wait && !entry->pending_timestamp) {
		return;
	}
	struct pacing_commit *commit = shale_xcalloc(1, sizeof(*commit));
	commit->seq = entry->surface->pending.seq;
	commit->set_barrier = entry->pending_set;
	commit->wait_barrier = entry->pending_wait && !synchronized_subsurface(entry->surface);
	commit->timestamp = entry->pending_timestamp;
	commit->seconds = entry->seconds;
	commit->nsec = entry->nsec;
	entry->pending_set = entry->pending_wait = entry->pending_timestamp = false;
	wl_list_insert(entry->commits.prev, &commit->link);
	if (commit->wait_barrier || commit->timestamp) {
		commit->locked = true;
		wlr_surface_lock_pending(entry->surface);
		schedule(entry->owner);
	}
}
static void applied(struct wl_listener *listener, void *data) {
	(void)data;
	struct pacing_surface *entry = wl_container_of(listener, entry, applied);
	struct pacing_commit *commit, *tmp;
	bool changed = false;
	wl_list_for_each_safe(commit, tmp, &entry->commits, link) {
		if (commit->seq != entry->surface->current.seq) {
			continue;
		}
		if (commit->set_barrier) {
			entry->barrier = !can_ignore_barrier(entry);
			shale_output_schedule_all_frames(entry->owner->server);
		}
		wl_list_remove(&commit->link);
		free(commit);
		changed = true;
		break;
	}
	if (changed && !wl_list_empty(&entry->commits)) {
		schedule(entry->owner);
	}
}
void shale_pacing_latched(struct shale_server *s, struct wlr_output *output) {
	if (!s->pacing) {
		return;
	}
	struct pacing_surface *entry;
	wl_list_for_each(entry, &s->pacing->surfaces, link) {
		if (!entry->barrier) {
			continue;
		}
		struct wlr_surface_output *surface_output;
		wl_list_for_each(surface_output, &entry->surface->current_outputs, link) {
			if (surface_output->output == output) {
				/* A hidden surface never leaves its monitor (wlroots), but the
				 * Overview has a pace of its own for it. */
				if (surface_output->WLR_PRIVATE.suspended &&
				    shale_overview_shows(s, entry->surface)) {
					break;
				}
				entry->barrier = false;
				if (!wl_list_empty(&entry->commits)) {
					schedule(s->pacing);
				}
				break;
			}
		}
	}
}
/* A commit of the surface waits until the one before was shown. */
bool shale_pacing_waits(struct shale_server *s, struct wlr_surface *surface) {
	struct pacing_surface *entry;
	if (!s->pacing) {
		return false;
	}
	wl_list_for_each(entry, &s->pacing->surfaces, link) {
		if (entry->surface == surface) {
			return entry->barrier && !wl_list_empty(&entry->commits);
		}
	}
	return false;
}
void shale_pacing_wake(struct shale_server *s) {
	if (s->pacing) {
		schedule(s->pacing);
	}
}
void shale_pacing_shown(struct shale_server *s, struct wlr_surface *surface) {
	struct pacing_surface *entry;
	if (!s->pacing) {
		return;
	}
	wl_list_for_each(entry, &s->pacing->surfaces, link) {
		if (entry->surface == surface && entry->barrier) {
			entry->barrier = false;
			schedule(s->pacing);
		}
	}
}
static void surface_destroy(struct pacing_surface *entry) {
	if (entry->fifo) {
		wl_resource_set_user_data(entry->fifo, NULL);
	}
	if (entry->timer) {
		wl_resource_set_user_data(entry->timer, NULL);
	}
	wl_list_remove(&entry->client_commit.link);
	wl_list_remove(&entry->applied.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	struct pacing_commit *commit, *tmp;
	wl_list_for_each_safe(commit, tmp, &entry->commits, link) {
		wl_list_remove(&commit->link);
		free(commit);
	}
	free(entry);
}
static void surface_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct pacing_surface *entry = wl_container_of(listener, entry, destroy);
	surface_destroy(entry);
}
static struct pacing_surface *get_surface(struct shale_pacing *owner, struct wlr_surface *surface) {
	struct pacing_surface *entry;
	wl_list_for_each(entry, &owner->surfaces, link) {
		if (entry->surface == surface) {
			return entry;
		}
	}
	entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = owner;
	entry->surface = surface;
	wl_list_init(&entry->commits);
	entry->client_commit.notify = client_committed;
	entry->applied.notify = applied;
	entry->destroy.notify = surface_destroyed;
	wl_signal_add(&surface->events.client_commit, &entry->client_commit);
	wl_signal_add(&surface->events.commit, &entry->applied);
	wl_signal_add(&surface->events.destroy, &entry->destroy);
	wl_list_insert(&owner->surfaces, &entry->link);
	return entry;
}
static void destroy_resource(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}
static void fifo_destroyed(struct wl_resource *resource) {
	struct pacing_surface *entry = wl_resource_get_user_data(resource);
	if (entry) {
		entry->fifo = NULL;
	}
}
static void timer_destroyed(struct wl_resource *resource) {
	struct pacing_surface *entry = wl_resource_get_user_data(resource);
	if (entry) {
		entry->timer = NULL;
	}
}
static void set_barrier(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct pacing_surface *entry = wl_resource_get_user_data(resource);
	if (!entry) {
		wl_resource_post_error(resource, WP_FIFO_V1_ERROR_SURFACE_DESTROYED,
				       "surface destroyed");
		return;
	}
	entry->pending_set = true;
}
static void wait_barrier(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct pacing_surface *entry = wl_resource_get_user_data(resource);
	if (!entry) {
		wl_resource_post_error(resource, WP_FIFO_V1_ERROR_SURFACE_DESTROYED,
				       "surface destroyed");
		return;
	}
	entry->pending_wait = true;
}
/* Signature fixed by wp_commit_timer_v1. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void set_timestamp(struct wl_client *client, struct wl_resource *resource, uint32_t hi,
			  uint32_t lo, uint32_t nsec) {
	(void)client;
	struct pacing_surface *entry = wl_resource_get_user_data(resource);
	if (!entry) {
		wl_resource_post_error(resource, WP_COMMIT_TIMER_V1_ERROR_SURFACE_DESTROYED,
				       "surface destroyed");
		return;
	}
	if (nsec >= 1000000000) {
		wl_resource_post_error(resource, WP_COMMIT_TIMER_V1_ERROR_INVALID_TIMESTAMP,
				       "invalid nanoseconds");
		return;
	}
	if (entry->pending_timestamp) {
		wl_resource_post_error(resource, WP_COMMIT_TIMER_V1_ERROR_TIMESTAMP_EXISTS,
				       "timestamp already pending");
		return;
	}
	entry->pending_timestamp = true;
	entry->seconds = ((uint64_t)hi << 32) | lo;
	entry->nsec = nsec;
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */
static const struct wp_fifo_v1_interface fifo_impl = {
    .set_barrier = set_barrier, .wait_barrier = wait_barrier, .destroy = destroy_resource};
static const struct wp_commit_timer_v1_interface timer_impl = {.set_timestamp = set_timestamp,
							       .destroy = destroy_resource};
static void get_fifo(struct wl_client *client, struct wl_resource *resource, uint32_t id,
		     struct wl_resource *surface_resource) {
	struct shale_pacing *owner = wl_resource_get_user_data(resource);
	if (!owner) {
		return;
	}
	struct pacing_surface *entry =
	    get_surface(owner, wlr_surface_from_resource(surface_resource));
	if (entry->fifo) {
		wl_resource_post_error(resource, WP_FIFO_MANAGER_V1_ERROR_ALREADY_EXISTS,
				       "fifo already exists");
		return;
	}
	entry->fifo = wl_resource_create(client, &wp_fifo_v1_interface, 1, id);
	if (!entry->fifo) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(entry->fifo, &fifo_impl, entry, fifo_destroyed);
}
static void get_timer(struct wl_client *client, struct wl_resource *resource, uint32_t id,
		      struct wl_resource *surface_resource) {
	struct shale_pacing *owner = wl_resource_get_user_data(resource);
	if (!owner) {
		return;
	}
	struct pacing_surface *entry =
	    get_surface(owner, wlr_surface_from_resource(surface_resource));
	if (entry->timer) {
		wl_resource_post_error(resource,
				       WP_COMMIT_TIMING_MANAGER_V1_ERROR_COMMIT_TIMER_EXISTS,
				       "timer already exists");
		return;
	}
	entry->timer = wl_resource_create(client, &wp_commit_timer_v1_interface, 1, id);
	if (!entry->timer) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(entry->timer, &timer_impl, entry, timer_destroyed);
}
static const struct wp_fifo_manager_v1_interface fifo_manager_impl = {.destroy = destroy_resource,
								      .get_fifo = get_fifo};
static const struct wp_commit_timing_manager_v1_interface timing_manager_impl = {
    .destroy = destroy_resource, .get_timer = get_timer};
static void manager_destroyed(struct wl_resource *resource) {
	wl_list_remove(wl_resource_get_link(resource));
}
static void bind_manager(struct wl_client *client, struct shale_pacing *owner,
			 struct wl_resource *resource, const void *impl) {
	if (!resource) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, impl, owner, manager_destroyed);
	wl_list_insert(&owner->resources, wl_resource_get_link(resource));
}
static void bind_fifo(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	bind_manager(
	    client, data,
	    wl_resource_create(client, &wp_fifo_manager_v1_interface, (int)version, (int)id),
	    &fifo_manager_impl);
}
static void bind_timing(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	bind_manager(client, data,
		     wl_resource_create(client, &wp_commit_timing_manager_v1_interface,
					(int)version, (int)id),
		     &timing_manager_impl);
}
bool shale_pacing_init(struct shale_server *s) {
	struct shale_pacing *owner = shale_xcalloc(1, sizeof(*owner));
	owner->server = s;
	wl_list_init(&owner->surfaces);
	wl_list_init(&owner->resources);
	owner->wake =
	    wl_event_loop_add_timer(wl_display_get_event_loop(s->wl_display), wake, owner);
	if (!owner->wake) {
		free(owner);
		return false;
	}
	s->pacing = owner;
	owner->fifo =
	    wl_global_create(s->wl_display, &wp_fifo_manager_v1_interface, 1, owner, bind_fifo);
	owner->timing = wl_global_create(s->wl_display, &wp_commit_timing_manager_v1_interface, 1,
					 owner, bind_timing);
	if (!owner->fifo || !owner->timing) {
		shale_pacing_finish(s);
		return false;
	}
	return true;
}
void shale_pacing_finish(struct shale_server *s) {
	struct shale_pacing *owner = s->pacing;
	if (!owner) {
		return;
	}
	wl_event_source_remove(owner->wake);
	struct pacing_surface *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &owner->surfaces, link) {
		surface_destroy(entry);
	}
	struct wl_resource *resource, *rtmp;
	/* Make surviving resources inert before freeing their owner. */
	wl_resource_for_each_safe(resource, rtmp, &owner->resources) {
		wl_resource_set_user_data(resource, NULL);
		wl_list_remove(wl_resource_get_link(resource));
		wl_list_init(wl_resource_get_link(resource));
	}
	if (owner->fifo) {
		wl_global_destroy(owner->fifo);
	}
	if (owner->timing) {
		wl_global_destroy(owner->timing);
	}
	free(owner);
	s->pacing = NULL;
}
