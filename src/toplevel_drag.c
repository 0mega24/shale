// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/types/wlr_data_device.h>
#include "shale.h"
#include "xdg-toplevel-drag-v1-server-protocol.h"

/* Pinned wlroots 0.20 has no public wl_data_source resource accessor.
 * Its client source starts with the public base and implementation, followed
 * by the resource and finalized flag (types/wlr_data_device.h). Keep this
 * compatibility bridge isolated and exercise it against real wire objects. */
struct client_source_020 {
	struct wlr_data_source base;
	struct wlr_data_source_impl impl;
	struct wl_resource *resource;
	bool finalized;
};
struct toplevel_drag {
	struct shale_toplevel_drags *owner;
	struct wl_resource *resource, *source_resource;
	struct wlr_data_source *source;
	struct wlr_xdg_toplevel *toplevel;
	struct wlr_drag *drag;
	struct wl_listener source_destroy, map, unmap, toplevel_destroy, drop, drag_destroy;
	struct wl_list link;
	int32_t x_offset, y_offset;
	bool ongoing, dropped, moving, ended;
	struct wlr_box original_box;
	enum shale_node_state original_state;
	uint32_t original_desktop;
};
struct shale_toplevel_drags {
	struct shale_server *server;
	struct wl_global *global;
	struct wl_list drags, resources;
};
static struct shale_toplevel *managed(struct toplevel_drag *entry) {
	struct wlr_scene_tree *tree = entry->toplevel ? entry->toplevel->base->data : NULL;
	return tree ? tree->node.data : NULL;
}
static struct shale_desktop *original_desktop(struct toplevel_drag *entry) {
	for (struct shale_monitor *m = entry->owner->server->mon_head; m; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d; d = d->next) {
			if (d->id == entry->original_desktop) {
				return d;
			}
		}
	}
	return NULL;
}
static void stop_move(struct toplevel_drag *entry, bool cancelled) {
	struct shale_server *s = entry->owner->server;
	struct shale_toplevel *top = managed(entry);
	if (s->dnd_toplevel_tree && top && s->dnd_toplevel_tree == top->scene_tree) {
		s->dnd_toplevel_tree = NULL;
	}
	if (!entry->moving || !top || !top->node) {
		return;
	}
	entry->moving = false;
	if (cancelled) {
		struct shale_desktop *desktop = original_desktop(entry);
		if ((entry->original_state == NODE_TILED ||
		     entry->original_state == NODE_PSEUDO_TILED) &&
		    desktop) {
			if (top->floating_entry) {
				wl_list_remove(&top->floating_entry->link);
				free(top->floating_entry);
				top->floating_entry = NULL;
			}
			top->node->state = entry->original_state;
			shale_tree_reattach_toplevel_on_desktop(s, top, desktop);
			shale_tree_relayout_monitor(s, desktop->monitor);
		} else {
			if (desktop && top->floating_entry) {
				top->floating_entry->desktop = desktop;
				shale_tree_drop_places(s, NULL);
				shale_toplevel_set_visible(
				    top, desktop->monitor != NULL &&
					     desktop->monitor->desk == desktop &&
					     !(top->node->flags & NODE_FLAG_HIDDEN));
			}
			shale_toplevel_apply_outer_box_immediate(top, entry->original_box);
			if (entry->original_state == NODE_FULLSCREEN) {
				shale_tree_set_fullscreen(s, top, true);
			}
		}
		shale_refocus(s); /* the window with the focus can be hidden now */
	} else {
		shale_floating_update_desktop(top);
	}
	shale_scene_restack(s);
}
void shale_toplevel_drag_update(struct shale_server *s) {
	if (!s->toplevel_drags) {
		return;
	}
	struct toplevel_drag *entry;
	wl_list_for_each(entry, &s->toplevel_drags->drags, link) {
		if (!entry->ongoing || !entry->toplevel ||
		    !entry->toplevel->base->surface->mapped) {
			continue;
		}
		struct shale_toplevel *top = managed(entry);
		if (!top || !top->node) {
			continue;
		}
		if (!entry->moving) {
			entry->original_state = top->node->state;
			entry->original_box = top->node->rectangle;
			struct shale_desktop *d = top->floating_entry
						      ? top->floating_entry->desktop
						      : shale_node_owning_desktop(s, top->node);
			entry->original_desktop = d ? d->id : 0;
			if (top->node->state == NODE_FULLSCREEN) {
				shale_tree_set_fullscreen(s, top, false);
			}
			if (!shale_tree_float_toplevel(s, top)) {
				continue;
			}
			entry->moving = true;
		}
		double x, y;
		shale_dnd_position_for_seat(s, entry->drag->seat, &x, &y);
		struct wlr_box box = top->node->rectangle;
		box.x = (int)(x - entry->x_offset);
		box.y = (int)(y - entry->y_offset);
		shale_toplevel_apply_outer_box_immediate(top, box);
		shale_floating_update_desktop(top);
		s->dnd_toplevel_tree = top->scene_tree;
	}
}
static void detach(struct toplevel_drag *entry) {
	if (!entry->toplevel) {
		return;
	}
	struct shale_toplevel *top = managed(entry);
	if (top && entry->owner->server->dnd_toplevel_tree == top->scene_tree) {
		entry->owner->server->dnd_toplevel_tree = NULL;
	}
	wl_list_remove(&entry->map.link);
	wl_list_remove(&entry->unmap.link);
	wl_list_remove(&entry->toplevel_destroy.link);
	entry->toplevel = NULL;
	entry->moving = false;
}
static void unmapped(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, unmap);
	detach(entry);
}
static void toplevel_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, toplevel_destroy);
	detach(entry);
}
static void mapped(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, map);
	shale_toplevel_drag_update(entry->owner->server);
}
static void end_with_drop(struct toplevel_drag *entry) {
	entry->dropped = true;
	entry->ended = true;
	entry->ongoing = false;
	stop_move(entry, false);
}
static void dropped(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, drop);
	end_with_drop(entry);
}
/* The release that ends a drag. wlroots cancels one that no window accepts and never tells the
 * source of the drop, so the client would take the window back. Here the window stays: the source
 * gets the drop first, and the cancel after it. */
void shale_toplevel_drag_drop(struct shale_server *s, struct wlr_drag *drag) {
	if (!s->toplevel_drags || !drag->source ||
	    (drag->focus_client && drag->source->accepted && drag->source->current_dnd_action)) {
		return;
	}
	struct toplevel_drag *entry;
	wl_list_for_each(entry, &s->toplevel_drags->drags, link) {
		if (entry->drag == drag && entry->ongoing && entry->toplevel) {
			wlr_data_source_dnd_drop(drag->source);
			end_with_drop(entry);
			return;
		}
	}
}
static void drag_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, drag_destroy);
	stop_move(entry, !entry->dropped);
	entry->ongoing = false;
	entry->ended = true;
	entry->drag = NULL;
	wl_list_remove(&entry->drop.link);
	wl_list_remove(&entry->drag_destroy.link);
}
static void free_entry(struct toplevel_drag *entry) {
	if (entry->drag) {
		stop_move(entry, !entry->dropped);
		wl_list_remove(&entry->drop.link);
		wl_list_remove(&entry->drag_destroy.link);
	}
	detach(entry);
	if (entry->source) {
		wl_list_remove(&entry->source_destroy.link);
	}
	if (entry->resource) {
		wl_resource_set_user_data(entry->resource, NULL);
	}
	wl_list_remove(&entry->link);
	free(entry);
}
static void source_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct toplevel_drag *entry = wl_container_of(listener, entry, source_destroy);
	free_entry(entry);
}
void shale_toplevel_drag_started(struct shale_server *s, struct wlr_drag *drag) {
	struct shale_toplevel_drags *owner = s->toplevel_drags;
	if (!owner) {
		return;
	}
	struct toplevel_drag *entry;
	wl_list_for_each(entry, &owner->drags, link) {
		if (entry->source != drag->source) {
			continue;
		}
		entry->drag = drag;
		entry->ongoing = true;
		entry->ended = false;
		entry->dropped = false;
		entry->drop.notify = dropped;
		entry->drag_destroy.notify = drag_destroyed;
		wl_signal_add(&drag->events.drop, &entry->drop);
		wl_signal_add(&drag->events.destroy, &entry->drag_destroy);
		shale_toplevel_drag_update(owner->server);
		break;
	}
}
struct wlr_scene_tree *shale_toplevel_drag_tree(struct shale_server *s, struct wlr_seat *seat) {
	if (!s->toplevel_drags) {
		return NULL;
	}
	struct toplevel_drag *entry;
	wl_list_for_each(entry, &s->toplevel_drags->drags, link) {
		struct shale_toplevel *top = managed(entry);
		if (entry->moving && entry->ongoing && entry->drag && entry->drag->seat == seat &&
		    top) {
			return top->scene_tree;
		}
	}
	return NULL;
}
bool shale_toplevel_drag_selection_allowed(struct shale_server *s, struct wlr_data_source *source) {
	if (!s->toplevel_drags || !source) {
		return true;
	}
	struct toplevel_drag *entry;
	wl_list_for_each(entry, &s->toplevel_drags->drags, link) {
		if (entry->source != source) {
			continue;
		}
		wl_resource_post_error(entry->source_resource, WL_DATA_SOURCE_ERROR_INVALID_SOURCE,
				       "toplevel-drag sources cannot be used as selections");
		return false;
	}
	return true;
}
static void resource_destroyed(struct wl_resource *resource) {
	struct toplevel_drag *entry = wl_resource_get_user_data(resource);
	if (!entry) {
		return;
	}
	detach(entry);
	entry->resource = NULL;
	/* Keep source ownership until source destruction, preventing reuse. */
}
static void destroy_drag(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct toplevel_drag *entry = wl_resource_get_user_data(resource);
	if (entry && !entry->ended) {
		wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_V1_ERROR_ONGOING_DRAG,
				       "drag is ongoing");
		return;
	}
	wl_resource_destroy(resource);
}
/* Signature fixed by xdg_toplevel_drag_v1. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void attach(struct wl_client *client, struct wl_resource *resource,
		   struct wl_resource *toplevel_resource, int32_t x, int32_t y) {
	(void)client;
	struct toplevel_drag *entry = wl_resource_get_user_data(resource);
	if (!entry) {
		return;
	}
	if (entry->toplevel) {
		wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_V1_ERROR_TOPLEVEL_ATTACHED,
				       "toplevel already attached");
		return;
	}
	entry->toplevel = wlr_xdg_toplevel_from_resource(toplevel_resource);
	if (!entry->toplevel) {
		return;
	}
	entry->x_offset = x;
	entry->y_offset = y;
	entry->map.notify = mapped;
	entry->unmap.notify = unmapped;
	entry->toplevel_destroy.notify = toplevel_destroyed;
	wl_signal_add(&entry->toplevel->base->surface->events.map, &entry->map);
	wl_signal_add(&entry->toplevel->base->surface->events.unmap, &entry->unmap);
	wl_signal_add(&entry->toplevel->events.destroy, &entry->toplevel_destroy);
	shale_toplevel_drag_update(entry->owner->server);
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */
static const struct xdg_toplevel_drag_v1_interface drag_impl = {.destroy = destroy_drag,
								.attach = attach};
static void destroy_manager(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}
static void get_drag(struct wl_client *client, struct wl_resource *resource, uint32_t id,
		     struct wl_resource *source_resource) {
	struct shale_toplevel_drags *owner = wl_resource_get_user_data(resource);
	if (!owner) {
		return;
	}
	struct client_source_020 *source = wl_resource_get_user_data(source_resource);
	struct toplevel_drag *entry;
	bool duplicate = false;
	wl_list_for_each(entry, &owner->drags, link) {
		if (entry->source == (struct wlr_data_source *)source) {
			duplicate = true;
		}
	}
	if (!source || source->resource != source_resource || source->finalized || duplicate) {
		wl_resource_post_error(resource, XDG_TOPLEVEL_DRAG_MANAGER_V1_ERROR_INVALID_SOURCE,
				       "invalid or reused data source");
		return;
	}
	entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = owner;
	entry->source = &source->base;
	entry->source_resource = source_resource;
	entry->resource = wl_resource_create(client, &xdg_toplevel_drag_v1_interface, 1, id);
	if (!entry->resource) {
		free(entry);
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(entry->resource, &drag_impl, entry, resource_destroyed);
	entry->source_destroy.notify = source_destroyed;
	wl_signal_add(&entry->source->events.destroy, &entry->source_destroy);
	wl_list_insert(&owner->drags, &entry->link);
}
static const struct xdg_toplevel_drag_manager_v1_interface manager_impl = {
    .destroy = destroy_manager, .get_xdg_toplevel_drag = get_drag};
static void manager_destroyed(struct wl_resource *resource) {
	wl_list_remove(wl_resource_get_link(resource));
}
static void bind_manager(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct shale_toplevel_drags *owner = data;
	struct wl_resource *resource = wl_resource_create(
	    client, &xdg_toplevel_drag_manager_v1_interface, (int)version, (int)id);
	if (!resource) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &manager_impl, owner, manager_destroyed);
	wl_list_insert(&owner->resources, wl_resource_get_link(resource));
}
bool shale_toplevel_drag_init(struct shale_server *s) {
	struct shale_toplevel_drags *owner = shale_xcalloc(1, sizeof(*owner));
	owner->server = s;
	wl_list_init(&owner->drags);
	wl_list_init(&owner->resources);
	owner->global = wl_global_create(s->wl_display, &xdg_toplevel_drag_manager_v1_interface, 1,
					 owner, bind_manager);
	if (!owner->global) {
		free(owner);
		return false;
	}
	s->toplevel_drags = owner;

	return true;
}
void shale_toplevel_drag_finish(struct shale_server *s) {
	struct shale_toplevel_drags *owner = s->toplevel_drags;
	if (!owner) {
		return;
	}
	struct toplevel_drag *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &owner->drags, link) {
		free_entry(entry);
	}
	struct wl_resource *resource, *rtmp;
	wl_resource_for_each_safe(resource, rtmp, &owner->resources) {
		wl_resource_set_user_data(resource, NULL);
		wl_list_remove(wl_resource_get_link(resource));
		wl_list_init(wl_resource_get_link(resource));
	}
	wl_global_destroy(owner->global);
	free(owner);
	s->toplevel_drags = NULL;
}
