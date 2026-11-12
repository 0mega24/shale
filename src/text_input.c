#include <stdlib.h>
#include <wlr/types/wlr_text_input_v3.h>
#include "shale.h"

struct text_input_entry {
	struct shale_text_inputs *owner;
	struct wlr_text_input_v3 *input;
	bool enabled_for_focus;
	struct wl_list link;
	struct wl_listener enable, disable, commit, destroy;
};
struct shale_text_inputs {
	struct shale_server *server;
	struct wlr_text_input_manager_v3 *manager;
	struct wl_list entries;
	struct wl_listener new_input, focus;
	struct wl_signal changed;
};
static void changed(struct text_input_entry *entry) {
	/* Prefer the most recently committed enabled text input on a client
	 * with multiple text-input objects for its focused surface. */
	entry->enabled_for_focus =
	    entry->input->current_enabled && entry->input->seat &&
	    entry->input->focused_surface &&
	    entry->input->focused_surface ==
		entry->input->seat->keyboard_state.focused_surface;
	wl_list_remove(&entry->link);
	wl_list_insert(&entry->owner->entries, &entry->link);
	wl_signal_emit_mutable(&entry->owner->changed, NULL);
}
static void enabled(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input_entry *entry =
	    wl_container_of(listener, entry, enable);
	changed(entry);
}
static void disabled(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input_entry *entry =
	    wl_container_of(listener, entry, disable);
	changed(entry);
}
static void committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input_entry *entry =
	    wl_container_of(listener, entry, commit);
	changed(entry);
}
static void entry_destroy(struct text_input_entry *entry) {
	struct shale_text_inputs *owner = entry->owner;
	wl_list_remove(&entry->link);
	wl_list_remove(&entry->enable.link);
	wl_list_remove(&entry->disable.link);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	free(entry);
	wl_signal_emit_mutable(&owner->changed, NULL);
}
static void destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input_entry *entry =
	    wl_container_of(listener, entry, destroy);
	entry_destroy(entry);
}
static void synchronize(struct shale_text_inputs *owner) {
	struct shale_server *s = owner->server;
	struct text_input_entry *entry;
	wl_list_for_each(entry, &owner->entries, link) {
		struct wlr_text_input_v3 *input = entry->input;
		struct wlr_surface *focus =
		    !s->session_locked && input->seat
			? input->seat->keyboard_state.focused_surface
			: NULL;
		struct wlr_surface *target =
		    focus && wl_resource_get_client(input->resource) ==
				 wl_resource_get_client(focus->resource)
			? focus
			: NULL;
		if (input->focused_surface == target) {
			continue;
		}
		entry->enabled_for_focus = false;
		if (input->focused_surface) {
			wlr_text_input_v3_send_leave(input);
		}
		if (target) {
			wlr_text_input_v3_send_enter(input, target);
		}
	}
	wl_signal_emit_mutable(&owner->changed, NULL);
}
void shale_text_input_refresh(struct shale_server *s) {
	if (s->text_inputs) {
		synchronize(s->text_inputs);
	}
}
static void focus_changed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_text_inputs *owner =
	    wl_container_of(listener, owner, focus);
	synchronize(owner);
}
static void new_input(struct wl_listener *listener, void *data) {
	struct shale_text_inputs *owner =
	    wl_container_of(listener, owner, new_input);
	struct text_input_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = owner;
	entry->input = data;
	wl_list_insert(&owner->entries, &entry->link);
	entry->enable.notify = enabled;
	entry->disable.notify = disabled;
	entry->commit.notify = committed;
	entry->destroy.notify = destroyed;
	wl_signal_add(&entry->input->events.enable, &entry->enable);
	wl_signal_add(&entry->input->events.disable, &entry->disable);
	wl_signal_add(&entry->input->events.commit, &entry->commit);
	wl_signal_add(&entry->input->events.destroy, &entry->destroy);
	synchronize(owner);
}
struct wlr_text_input_v3 *shale_text_input_active(struct shale_server *s) {
	if (!s->text_inputs || s->session_locked) {
		return NULL;
	}
	struct text_input_entry *entry;
	wl_list_for_each(entry, &s->text_inputs->entries, link) {
		struct wlr_text_input_v3 *input = entry->input;
		if (input->seat == s->seat && entry->enabled_for_focus &&
		    input->current_enabled && input->focused_surface &&
		    input->focused_surface ==
			s->seat->keyboard_state.focused_surface) {
			return input;
		}
	}
	return NULL;
}
struct wl_signal *shale_text_input_signal(struct shale_server *s) {
	return &s->text_inputs->changed;
}
bool shale_text_input_init(struct shale_server *s) {
	struct shale_text_inputs *owner = shale_xcalloc(1, sizeof(*owner));
	owner->server = s;
	wl_list_init(&owner->entries);
	wl_signal_init(&owner->changed);
	owner->manager = wlr_text_input_manager_v3_create(s->wl_display);
	if (!owner->manager) {
		free(owner);
		return false;
	}
	s->text_inputs = owner;
	owner->new_input.notify = new_input;
	owner->focus.notify = focus_changed;
	wl_signal_add(&owner->manager->events.new_text_input,
		      &owner->new_input);
	wl_signal_add(&s->seat->keyboard_state.events.focus_change,
		      &owner->focus);
	return true;
}
void shale_text_input_finish(struct shale_server *s) {
	struct shale_text_inputs *owner = s->text_inputs;
	if (!owner) {
		return;
	}
	struct text_input_entry *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &owner->entries, link) {
		entry_destroy(entry);
	}
	wl_list_remove(&owner->new_input.link);
	wl_list_remove(&owner->focus.link);
	free(owner);
	s->text_inputs = NULL;
}
