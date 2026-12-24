// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include "shale.h"

struct ime_popup {
	struct shale_input_method *owner;
	struct wlr_input_popup_surface_v2 *popup;
	struct wlr_scene_tree *tree;
	struct wl_listener commit, destroy;
	struct wl_list link;
	struct wlr_box last_rectangle;
	bool has_rectangle;
	struct shale_private_mark private_mark;
};
struct shale_input_method {
	struct shale_server *server;
	struct wlr_input_method_manager_v2 *manager;
	struct wlr_input_method_v2 *method;
	struct wlr_text_input_v3 *active;
	struct wl_listener new_method, text_changed, commit, destroy, popup, grab;
	struct wl_list popups;
};
struct surface_origin {
	struct wlr_surface *surface;
	int x, y;
	bool found;
};
/* Signature fixed by wlr_scene_buffer_iterator_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void find_origin(struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	struct surface_origin *origin = data;
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(buffer);
	if (surface && surface->surface == origin->surface) {
		/* The cursor rectangle counts from the corner of the surface, cropped or not. */
		struct shale_dpoint cropped = {0, 0};
		shale_scene_buffer_unclip_point(buffer, &cropped);
		origin->x = x - (int)cropped.x;
		origin->y = y - (int)cropped.y;
		origin->found = true;
	}
}
bool shale_input_method_update_popups(struct shale_server *s) {
	struct shale_input_method *ime = s->input_method;
	if (!ime || wl_list_empty(&ime->popups)) {
		return false;
	}
	bool changed = false;
	struct wlr_text_input_v3 *text = shale_text_input_active(s);
	struct surface_origin origin = {.surface = text ? text->focused_surface : NULL};
	if (origin.surface && s->scene) {
		wlr_scene_node_for_each_buffer(&s->scene->tree.node, find_origin, &origin);
	}
	enum shale_privacy privacy = shale_private_surface(s, origin.surface);
	struct ime_popup *entry;
	wl_list_for_each(entry, &ime->popups, link) {
		shale_private_mark(&entry->private_mark, &entry->tree->node, privacy);
		bool visible = text && origin.found && !shale_input_is_modal(s) &&
			       entry->popup->surface->mapped;
		changed |= entry->tree->node.enabled != visible;
		wlr_scene_node_set_enabled(&entry->tree->node, visible);
		if (!visible) {
			continue;
		}
		struct wlr_box cursor = text->current.cursor_rectangle;
		int x = origin.x + cursor.x, y = origin.y + cursor.y + cursor.height;
		struct wlr_output *output = wlr_output_layout_output_at(
		    s->output_layout, origin.x + cursor.x, origin.y + cursor.y);
		struct wlr_box box;
		if (output) {
			wlr_output_layout_get_box(s->output_layout, output, &box);
			int width = entry->popup->surface->current.width;
			int height = entry->popup->surface->current.height;
			if (y + height > box.y + box.height) {
				y = origin.y + cursor.y - height;
			}
			if (x + width > box.x + box.width) {
				x = box.x + box.width - width;
			}
			if (x < box.x) {
				x = box.x;
			}
			if (y < box.y) {
				y = box.y;
			}
		}
		changed |= entry->tree->node.x != x || entry->tree->node.y != y;
		wlr_scene_node_set_position(&entry->tree->node, x, y);
		/* Rectangle is in popup-surface coordinates, not layout
		 * coordinates. */
		cursor.x += origin.x - x;
		cursor.y += origin.y - y;
		if (!entry->has_rectangle ||
		    memcmp(&entry->last_rectangle, &cursor, sizeof(cursor)) != 0) {
			wlr_input_popup_surface_v2_send_text_input_rectangle(entry->popup, &cursor);
			entry->last_rectangle = cursor;
			entry->has_rectangle = true;
			changed = true;
		}
	}
	return changed;
}
static void synchronize(struct shale_input_method *ime) {
	if (!ime->method) {
		return;
	}
	struct wlr_text_input_v3 *text = shale_text_input_active(ime->server);
	if (text != ime->active) {
		if (ime->active) {
			wlr_input_method_v2_send_deactivate(ime->method);
			wlr_input_method_v2_send_done(ime->method);
		}
		ime->active = text;
		if (text) {
			wlr_input_method_v2_send_activate(ime->method);
		}
	}
	if (text) {
		if (text->active_features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) {
			wlr_input_method_v2_send_surrounding_text(
			    ime->method, text->current.surrounding.text,
			    text->current.surrounding.cursor, text->current.surrounding.anchor);
		}
		wlr_input_method_v2_send_text_change_cause(ime->method,
							   text->current.text_change_cause);
		if (text->active_features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE) {
			wlr_input_method_v2_send_content_type(ime->method,
							      text->current.content_type.hint,
							      text->current.content_type.purpose);
		}
		wlr_input_method_v2_send_done(ime->method);
	}
	shale_input_method_update_popups(ime->server);
}
static void text_changed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_input_method *ime = wl_container_of(listener, ime, text_changed);
	synchronize(ime);
}
static void committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_input_method *ime = wl_container_of(listener, ime, commit);
	struct wlr_text_input_v3 *text = shale_text_input_active(ime->server);
	if (!text || text != ime->active || !ime->method->active) {
		return;
	}
	struct wlr_input_method_v2_state *state = &ime->method->current;
	wlr_text_input_v3_send_preedit_string(
	    text, state->preedit.text, state->preedit.cursor_begin, state->preedit.cursor_end);
	if (state->commit_text) {
		wlr_text_input_v3_send_commit_string(text, state->commit_text);
	}
	if (state->delete.before_length || state->delete.after_length) {
		wlr_text_input_v3_send_delete_surrounding_text(text, state->delete.before_length,
							       state->delete.after_length);
	}
	wlr_text_input_v3_send_done(text);
}
static void popup_destroy(struct ime_popup *entry) {
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	wlr_scene_node_destroy(&entry->tree->node);
	free(entry);
}
static void popup_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct ime_popup *entry = wl_container_of(listener, entry, destroy);
	popup_destroy(entry);
}
static void popup_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct ime_popup *entry = wl_container_of(listener, entry, commit);
	shale_input_method_update_popups(entry->owner->server);
}
static void popup_created(struct wl_listener *listener, void *data) {
	struct shale_input_method *ime = wl_container_of(listener, ime, popup);
	struct wlr_input_popup_surface_v2 *popup = data;
	struct ime_popup *entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = ime;
	entry->popup = popup;
	entry->tree = wlr_scene_subsurface_tree_create(shale_fx_layer(ime->server, SHALE_FX_UI),
						       popup->surface);
	if (!entry->tree) {
		free(entry);
		wl_resource_post_no_memory(popup->resource);
		return;
	}
	entry->destroy.notify = popup_destroyed;
	entry->commit.notify = popup_committed;
	wl_signal_add(&popup->events.destroy, &entry->destroy);
	wl_signal_add(&popup->surface->events.commit, &entry->commit);
	wl_list_insert(&ime->popups, &entry->link);
	shale_input_method_update_popups(ime->server);
}
static void grabbed(struct wl_listener *listener, void *data) {
	struct shale_input_method *ime = wl_container_of(listener, ime, grab);
	struct wlr_input_method_keyboard_grab_v2 *grab = data;
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(ime->server->seat);
	if (keyboard) {
		wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	}
}
static void method_destroy(struct shale_input_method *ime) {
	wl_list_remove(&ime->commit.link);
	wl_list_remove(&ime->destroy.link);
	wl_list_remove(&ime->popup.link);
	wl_list_remove(&ime->grab.link);
	ime->method = NULL;
	ime->active = NULL;
}
static void destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_input_method *ime = wl_container_of(listener, ime, destroy);
	method_destroy(ime);
}
static void new_method(struct wl_listener *listener, void *data) {
	struct shale_input_method *ime = wl_container_of(listener, ime, new_method);
	struct wlr_input_method_v2 *method = data;
	if (ime->method || method->seat != ime->server->seat) {
		wlr_input_method_v2_send_unavailable(method);
		return;
	}
	ime->method = method;
	ime->commit.notify = committed;
	ime->destroy.notify = destroyed;
	ime->popup.notify = popup_created;
	ime->grab.notify = grabbed;
	wl_signal_add(&method->events.commit, &ime->commit);
	wl_signal_add(&method->events.destroy, &ime->destroy);
	wl_signal_add(&method->events.new_popup_surface, &ime->popup);
	wl_signal_add(&method->events.grab_keyboard, &ime->grab);
	synchronize(ime);
}
static struct wlr_input_method_keyboard_grab_v2 *keyboard_grab(struct shale_server *s,
							       struct wlr_keyboard *keyboard) {
	struct shale_input_method *ime = s->input_method;
	if (!ime || !ime->method || !ime->active || shale_input_is_modal(s) ||
	    !shale_text_input_active(s) || s->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		return NULL;
	}
	/* Keys injected by this IME must reach the application, not loop back.
	 */
	struct wlr_virtual_keyboard_v1 *virtual =
	    wlr_input_device_get_virtual_keyboard(&keyboard->base);
	if (virtual && wl_resource_get_client(virtual->resource) ==
			   wl_resource_get_client(ime->method->resource)) {
		return NULL;
	}
	return ime->method->keyboard_grab;
}
bool shale_input_method_key(struct shale_server *s, struct shale_keyboard *keyboard,
			    struct wlr_keyboard_key_event *event) {
	struct wlr_input_method_keyboard_grab_v2 *grab = keyboard_grab(s, keyboard->wlr_keyboard);
	unsigned key = event->keycode % 256;
	if (event->state == WL_KEYBOARD_KEY_STATE_RELEASED) {
		struct wlr_input_method_keyboard_grab_v2 *previous = keyboard->ime_key_grabs[key];
		keyboard->ime_key_grabs[key] = NULL;
		if (!previous) {
			return false;
		}
		/* A release for an old grab must never reach the application or
		 * a replacement IME after focus, lock or client destruction. */
		if (previous != grab) {
			return true;
		}
	} else {
		if (!grab) {
			return false;
		}
		keyboard->ime_key_grabs[key] = grab;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard->wlr_keyboard);
	wlr_input_method_keyboard_grab_v2_send_key(grab, event->time_msec, event->keycode,
						   event->state);
	return true;
}
bool shale_input_method_modifiers(struct shale_server *s, struct wlr_keyboard *keyboard) {
	struct wlr_input_method_keyboard_grab_v2 *grab = keyboard_grab(s, keyboard);
	if (!grab) {
		return false;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	wlr_input_method_keyboard_grab_v2_send_modifiers(grab, &keyboard->modifiers);
	return true;
}
bool shale_input_method_init(struct shale_server *s) {
	struct shale_input_method *ime = shale_xcalloc(1, sizeof(*ime));
	ime->server = s;
	wl_list_init(&ime->popups);
	ime->manager = wlr_input_method_manager_v2_create(s->wl_display);
	if (!ime->manager) {
		free(ime);
		return false;
	}
	s->input_method = ime;
	ime->new_method.notify = new_method;
	ime->text_changed.notify = text_changed;
	wl_signal_add(&ime->manager->events.new_input_method, &ime->new_method);
	wl_signal_add(shale_text_input_signal(s), &ime->text_changed);
	return true;
}
void shale_input_method_finish(struct shale_server *s) {
	struct shale_input_method *ime = s->input_method;
	if (!ime) {
		return;
	}
	if (ime->method) {
		method_destroy(ime);
	}
	struct ime_popup *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &ime->popups, link) {
		popup_destroy(entry);
	}
	wl_list_remove(&ime->new_method.link);
	wl_list_remove(&ime->text_changed.link);
	free(ime);
	s->input_method = NULL;
}
