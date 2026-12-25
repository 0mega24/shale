// SPDX-License-Identifier: BSD-2-Clause
/* Desktop protocol policy. Wire objects belong to wlroots; policy to Shale. */
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_content_type_v1.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_keyboard_shortcuts_inhibit_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_power_management_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_tearing_control_v1.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_foreign_v2.h>
#include <wlr/types/wlr_xdg_system_bell_v1.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>
#include "shale.h"

struct idle_inhibitor {
	struct shale_server *server;
	struct wlr_idle_inhibitor_v1 *inhibitor;
	struct wl_list link;
	struct wl_listener destroy, map, unmap;
};

struct shale_protocols {
	struct shale_server *server;
	struct wlr_idle_inhibit_manager_v1 *idle_manager;
	struct wlr_output_power_manager_v1 *power_manager;
	struct wl_listener power_mode;
	struct wlr_xdg_system_bell_v1 *bell;
	struct wl_listener ring;
	struct wlr_relative_pointer_manager_v1 *relative_manager;
	struct wl_list inhibitors;
	bool idle_inhibited, held_by_command;
	struct wl_listener new_inhibitor;
	struct wl_listener primary_selection;
	struct wlr_xdg_wm_dialog_v1 *dialog_manager;
	struct wl_listener new_dialog;
	struct wlr_xdg_toplevel_icon_manager_v1 *icon_manager;
	struct wl_listener set_icon;
	struct wlr_content_type_manager_v1 *content_type_manager;
	struct wlr_virtual_pointer_manager_v1 *virtual_pointer_manager;
	struct wl_listener new_virtual_pointer;
	struct wlr_virtual_keyboard_manager_v1 *virtual_keyboard_manager;
	struct wl_listener new_virtual_keyboard;
	struct wlr_keyboard_shortcuts_inhibit_manager_v1 *shortcuts_manager;
	struct wl_listener new_shortcuts_inhibitor, keyboard_focus;
	struct wlr_surface *shortcuts_suspended_surface;
};

/* Logical visibility, including parent-enabled state, rather than mere
 * surface mapping: hidden workspace video must not keep the session awake. */
static bool toplevel_visible(struct shale_toplevel *toplevel) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL || !surface->mapped || toplevel->scene_tree == NULL) {
		return false;
	}
	struct shale_server *server = toplevel->server;
	const struct shale_output *output =
	    shale_monitor_output(server, shale_toplevel_monitor(server, toplevel));
	if (shale_toplevel_subspace(toplevel) != 0 &&
	    (!shale_toplevel_workspace_shown(toplevel) || output == NULL ||
	     !output->wlr_output->enabled)) {
		return false;
	}
	struct wlr_scene_node *node = &toplevel->scene_tree->node;
	while (node != NULL) {
		if (!node->enabled) {
			return false;
		}
		node = node->parent ? &node->parent->node : NULL;
	}
	return true;
}

static bool rule_keeps_awake(struct shale_toplevel *toplevel, const char *when) {
	return strcmp(when, "visible") == 0 ||
	       (strcmp(when, "focus") == 0 &&
		shale_toplevel_is_focused(toplevel->server, toplevel)) ||
	       (strcmp(when, "fullscreen") == 0 && shale_toplevel_is_fullscreen(toplevel));
}

bool shale_protocols_shows_picture(struct shale_toplevel *toplevel) {
	const struct shale_protocols *p = toplevel->server->protocols;
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	return p != NULL && surface != NULL &&
	       wlr_surface_get_content_type_v1(p->content_type_manager, surface) !=
		   WP_CONTENT_TYPE_V1_TYPE_NONE;
}

/* The rule says so, or one of its surfaces asks for it. With the rule off it never does. */
bool shale_protocols_keeps_awake(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct shale_protocols *p = server->protocols;
	if (p == NULL || server->session_locked ||
	    (wl_list_empty(&p->inhibitors) && !shale_rule_has_option(server, "idle_inhibit")) ||
	    !toplevel_visible(toplevel)) {
		return false;
	}
	char when[16];
	if (shale_rule_match_option(server, toplevel, "idle_inhibit", when, sizeof(when))) {
		if (strcmp(when, "off") == 0) {
			return false;
		}
		if (rule_keeps_awake(toplevel, when)) {
			return true;
		}
	}
	const struct idle_inhibitor *entry;
	wl_list_for_each(entry, &p->inhibitors, link) {
		struct wlr_surface *surface = entry->inhibitor->surface;
		if (surface->mapped &&
		    wlr_surface_get_root_surface(surface) == shale_toplevel_surface(toplevel)) {
			return true;
		}
	}
	return false;
}

/* While its mapped monitor is live. */
static bool layer_keeps_awake(struct wlr_surface *surface) {
	const struct wlr_layer_surface_v1 *layer =
	    wlr_layer_surface_v1_try_from_wlr_surface(wlr_surface_get_root_surface(surface));
	return layer != NULL && surface->mapped && layer->output != NULL && layer->output->enabled;
}

bool shale_protocols_update_idle(struct shale_server *server) {
	struct shale_protocols *p = server->protocols;
	if (p == NULL) {
		return false;
	}
	bool inhibited = p->held_by_command && !server->session_locked, was = p->idle_inhibited;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		inhibited = inhibited || shale_protocols_keeps_awake(toplevel);
	}
	const struct idle_inhibitor *entry;
	wl_list_for_each(entry, &p->inhibitors, link) {
		inhibited = inhibited || (!server->session_locked &&
					  layer_keeps_awake(entry->inhibitor->surface));
	}
	if (p->idle_inhibited != inhibited) {
		shale_log_debug("idle inhibition: %s", inhibited ? "active" : "inactive");
		p->idle_inhibited = inhibited;
		shale_events_changed(server, SHALE_EVENTS_SESSION);
		wlr_idle_notifier_v1_set_inhibited(server->idle_notifier, inhibited);
		/* Inhibition cancels dim/idle stages. Releasing starts a fresh
		 * timeout instead of immediately executing overdue stages. */
		shale_idle_notify_activity(server);
	}
	return inhibited != was;
}

void shale_protocols_hold_awake(struct shale_server *server, bool hold) {
	if (server->protocols != NULL && server->protocols->held_by_command != hold) {
		server->protocols->held_by_command = hold;
		shale_events_changed(server, SHALE_EVENTS_SESSION);
		shale_protocols_update_idle(server);
	}
}

bool shale_protocols_held_by_command(struct shale_server *server) {
	return server->protocols != NULL && server->protocols->held_by_command;
}

bool shale_protocols_idle_inhibited(struct shale_server *server) {
	return server->protocols != NULL && server->protocols->idle_inhibited;
}

static void inhibitor_mapped(struct wl_listener *listener, void *data) {
	(void)data;
	struct idle_inhibitor *entry = wl_container_of(listener, entry, map);
	shale_events_changed(entry->server, SHALE_EVENTS_FOCUS);
}

static void inhibitor_unmapped(struct wl_listener *listener, void *data) {
	(void)data;
	struct idle_inhibitor *entry = wl_container_of(listener, entry, unmap);
	shale_events_changed(entry->server, SHALE_EVENTS_FOCUS);
}

static void inhibitor_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct idle_inhibitor *entry = wl_container_of(listener, entry, destroy);
	struct shale_server *server = entry->server;
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->map.link);
	wl_list_remove(&entry->unmap.link);
	wl_list_remove(&entry->link);
	free(entry);
	shale_events_changed(server, SHALE_EVENTS_FOCUS);
}

static void new_inhibitor(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, new_inhibitor);
	struct wlr_idle_inhibitor_v1 *inhibitor = data;
	struct idle_inhibitor *entry = shale_xcalloc(1, sizeof(*entry));
	entry->server = p->server;
	entry->inhibitor = inhibitor;
	entry->destroy.notify = inhibitor_destroy;
	wl_signal_add(&inhibitor->events.destroy, &entry->destroy);
	entry->map.notify = inhibitor_mapped;
	wl_signal_add(&inhibitor->surface->events.map, &entry->map);
	entry->unmap.notify = inhibitor_unmapped;
	wl_signal_add(&inhibitor->surface->events.unmap, &entry->unmap);
	wl_list_insert(&p->inhibitors, &entry->link);
	shale_events_changed(entry->server, SHALE_EVENTS_FOCUS);
}

static void power_mode(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, power_mode);
	struct shale_server *server = p->server;
	struct wlr_output_power_v1_set_mode_event *event = data;
	struct shale_output *output;
	/* DPMS preserves workspace ownership and fades before disabling. */
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == event->output) {
			output->sleeps_until_input = false;
			shale_output_set_power(output, event->mode == ZWLR_OUTPUT_POWER_V1_MODE_ON);
			break;
		}
	}
	shale_protocols_update_idle(server);
}

static void ring(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, ring);
	struct shale_server *server = p->server;
	struct wlr_xdg_system_bell_v1_ring_event *event = data;
	if (server->session_locked || event->surface == NULL) {
		return;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(event->surface);
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_surface(toplevel) == root &&
		    shale_toplevel_subspace(toplevel) != 0 &&
		    !shale_toplevel_is_focused(server, toplevel) &&
		    shale_toplevel_find_activation(toplevel, false) != SHALE_ACTIVATION_OFF) {
			shale_tree_set_flag(toplevel, SHALE_WINDOW_FLAG_URGENT, true);
			return;
		}
	}
}

void shale_protocols_relative_motion_for_seat(struct shale_server *server, struct wlr_seat *seat,
					      uint32_t time_msec, double dx, double dy,
					      double raw_dx, double raw_dy) {
	if (server->protocols == NULL || server->session_locked ||
	    server->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    server->overview.phase != SHALE_OVERVIEW_HIDDEN) {
		return;
	}
	wlr_relative_pointer_manager_v1_send_relative_motion(server->protocols->relative_manager,
							     seat, (uint64_t)time_msec * 1000, dx,
							     dy, raw_dx, raw_dy);
}

void shale_protocols_relative_motion(struct shale_server *server, uint32_t time, double dx,
				     double dy, double raw_dx, double raw_dy) {
	shale_protocols_relative_motion_for_seat(server, server->seat, time, dx, dy, raw_dx,
						 raw_dy);
}

static void primary_selection(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, primary_selection);
	struct wlr_seat_request_set_primary_selection_event *event = data;
	/* wlroots validates the originating seat client's serial. */
	if (!p->server->session_locked) {
		wlr_seat_set_primary_selection(p->server->seat, event->source, event->serial);
	}
}

bool shale_protocols_is_virtual(struct shale_server *server, struct wlr_input_device *device) {
	if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		return wlr_input_device_get_virtual_keyboard(device) != NULL;
	}
	const struct wlr_virtual_pointer_v1 *pointer;
	if (server->protocols != NULL) {
		wl_list_for_each(
		    pointer, &server->protocols->virtual_pointer_manager->virtual_pointers, link) {
			if (&pointer->pointer.base == device) {
				return true;
			}
		}
	}
	return false;
}

static void new_virtual_pointer(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, new_virtual_pointer);
	struct wlr_virtual_pointer_v1_new_pointer_event *event = data;
	if (event->suggested_seat != NULL && event->suggested_seat != p->server->seat) {
		shale_transient_seats_add_device(p->server, event->suggested_seat,
						 &event->new_pointer->pointer.base,
						 event->suggested_output);
		return;
	}
	struct wlr_input_device *device = &event->new_pointer->pointer.base;
	shale_input_add_device(p->server, device);
	if (event->suggested_output != NULL) {
		wlr_cursor_map_input_to_output(p->server->cursor, device, event->suggested_output);
	}
}

bool shale_protocols_shortcuts_inhibited(struct shale_server *server) {
	struct shale_protocols *p = server->protocols;
	if (p == NULL) {
		return false;
	}
	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	bool allowed =
	    !shale_input_is_modal(server) && server->cursor_mode == SHALE_CURSOR_PASSTHROUGH;
	bool inhibited = false;
	struct wlr_keyboard_shortcuts_inhibitor_v1 *entry;
	wl_list_for_each(entry, &p->shortcuts_manager->inhibitors, link) {
		bool active = entry->seat == server->seat && allowed && entry->surface == focused &&
			      focused != p->shortcuts_suspended_surface;
		if (active && !entry->active) {
			shale_bindings_stop_repeat(server);
			wlr_keyboard_shortcuts_inhibitor_v1_activate(entry);
			shale_events_changed(server, SHALE_EVENTS_FOCUS);
		} else if (!active && entry->active) {
			wlr_keyboard_shortcuts_inhibitor_v1_deactivate(entry);
			shale_events_changed(server, SHALE_EVENTS_FOCUS);
		}
		inhibited |= active;
	}
	return inhibited;
}

bool shale_protocols_grabs_keyboard(struct shale_toplevel *toplevel) {
	if (toplevel->server->protocols == NULL) {
		return false;
	}
	const struct wlr_keyboard_shortcuts_inhibitor_v1 *entry;
	wl_list_for_each(entry, &toplevel->server->protocols->shortcuts_manager->inhibitors, link) {
		if (entry->active && wlr_surface_get_root_surface(entry->surface) ==
					 shale_toplevel_surface(toplevel)) {
			return true;
		}
	}
	return false;
}

void shale_protocols_release_shortcuts(struct shale_server *server) {
	if (server->protocols == NULL) {
		return;
	}
	server->protocols->shortcuts_suspended_surface =
	    server->seat->keyboard_state.focused_surface;
	shale_protocols_shortcuts_inhibited(server);
}

struct shortcuts_end {
	struct shale_server *server;
	struct wl_listener destroy;
};

static void shortcuts_ended(struct wl_listener *listener, void *data) {
	(void)data;
	struct shortcuts_end *end = wl_container_of(listener, end, destroy);
	shale_events_changed(end->server, SHALE_EVENTS_FOCUS);
	wl_list_remove(&end->destroy.link);
	free(end);
}

static void shortcuts_changed(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, new_shortcuts_inhibitor);
	struct wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor = data;
	struct shortcuts_end *end = shale_xcalloc(1, sizeof(*end));
	end->server = p->server;
	end->destroy.notify = shortcuts_ended;
	wl_signal_add(&inhibitor->events.destroy, &end->destroy);
	shale_protocols_shortcuts_inhibited(p->server);
}

static void keyboard_focus_changed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_protocols *p = wl_container_of(listener, p, keyboard_focus);
	p->shortcuts_suspended_surface = NULL;
	shale_protocols_shortcuts_inhibited(p->server);
}

struct dialog_policy {
	struct shale_server *server;
	struct wlr_xdg_dialog_v1 *dialog;
	struct wl_listener modal, destroy;
};

static void dialog_apply_modal(struct dialog_policy *policy) {
	struct wlr_scene_tree *tree = policy->dialog->xdg_toplevel->base->data;
	struct shale_toplevel *toplevel = tree ? tree->node.data : NULL;
	if (toplevel == NULL || shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	if (policy->dialog->modal && shale_toplevel_is_tiled(toplevel) &&
	    shale_toplevel_window(toplevel)->state == SHALE_WINDOW_TILED) {
		shale_tree_float_toplevel(policy->server, toplevel);
	}
	if (policy->dialog->modal && toplevel->xdg_toplevel->base->surface->mapped) {
		/* The keyboard stays with its own window: no other one loses it, and no workspace
		 * comes. */
		struct shale_toplevel *focused = policy->server->focused_toplevel;
		bool allowed = focused != NULL && shale_toplevel_drawn(toplevel) &&
			       (focused == toplevel || focused == shale_toplevel_parent(toplevel));
		shale_toplevel_apply_activation(
		    toplevel, shale_toplevel_find_activation(toplevel, allowed), "modal dialog");
	}
}

static void dialog_modal(struct wl_listener *listener, void *data) {
	(void)data;
	struct dialog_policy *policy = wl_container_of(listener, policy, modal);
	dialog_apply_modal(policy);
}

static void dialog_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct dialog_policy *policy = wl_container_of(listener, policy, destroy);
	wl_list_remove(&policy->modal.link);
	wl_list_remove(&policy->destroy.link);
	free(policy);
}

static void new_dialog(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, new_dialog);
	struct dialog_policy *policy = shale_xcalloc(1, sizeof(*policy));
	policy->server = p->server;
	policy->dialog = data;
	policy->modal.notify = dialog_modal;
	policy->destroy.notify = dialog_destroy;
	wl_signal_add(&policy->dialog->events.set_modal, &policy->modal);
	wl_signal_add(&policy->dialog->events.destroy, &policy->destroy);
	dialog_apply_modal(policy);
}

static void set_icon(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, set_icon);
	struct wlr_xdg_toplevel_icon_manager_v1_set_icon_event *event = data;
	struct wlr_scene_tree *tree = event->toplevel->base->data;
	struct shale_toplevel *toplevel = tree ? tree->node.data : NULL;
	if (toplevel == NULL) {
		return;
	}
	struct wlr_xdg_toplevel_icon_v1 *icon =
	    event->icon ? wlr_xdg_toplevel_icon_v1_ref(event->icon) : NULL;
	wlr_xdg_toplevel_icon_v1_unref(toplevel->icon);
	toplevel->icon = icon;
	shale_overview_request_rebuild(p->server);
}

static void new_virtual_keyboard(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, new_virtual_keyboard);
	struct wlr_virtual_keyboard_v1 *keyboard = data;
	if (keyboard->seat == p->server->seat) {
		shale_input_add_device(p->server, &keyboard->keyboard.base);
	} else {
		shale_transient_seats_add_device(p->server, keyboard->seat,
						 &keyboard->keyboard.base, NULL);
	}
}

bool shale_protocols_init(struct shale_server *server) {
	server->protocols = shale_xcalloc(1, sizeof(*server->protocols));
	server->protocols->server = server;
	server->protocols->icon_manager =
	    wlr_xdg_toplevel_icon_manager_v1_create(server->wl_display, 1);
	server->protocols->dialog_manager = wlr_xdg_wm_dialog_v1_create(server->wl_display, 1);
	server->protocols->shortcuts_manager =
	    wlr_keyboard_shortcuts_inhibit_v1_create(server->wl_display);
	server->protocols->virtual_keyboard_manager =
	    wlr_virtual_keyboard_manager_v1_create(server->wl_display);
	server->protocols->virtual_pointer_manager =
	    wlr_virtual_pointer_manager_v1_create(server->wl_display);
	struct wlr_xdg_foreign_registry *foreign =
	    wlr_xdg_foreign_registry_create(server->wl_display);
	wl_list_init(&server->protocols->inhibitors);
	server->protocols->relative_manager =
	    wlr_relative_pointer_manager_v1_create(server->wl_display);
	server->protocols->bell = wlr_xdg_system_bell_v1_create(server->wl_display, 1);
	server->protocols->power_manager = wlr_output_power_manager_v1_create(server->wl_display);
	server->protocols->idle_manager = wlr_idle_inhibit_v1_create(server->wl_display);
	/* Advisory metadata only: accepting hints does not promise VRR/HDR. */
	server->protocols->content_type_manager =
	    wlr_content_type_manager_v1_create(server->wl_display, 1);
	if (server->protocols->icon_manager == NULL || server->protocols->dialog_manager == NULL ||
	    server->protocols->shortcuts_manager == NULL ||
	    server->protocols->virtual_keyboard_manager == NULL ||
	    server->protocols->virtual_pointer_manager == NULL ||
	    server->protocols->content_type_manager == NULL ||
	    server->protocols->relative_manager == NULL || server->protocols->bell == NULL ||
	    foreign == NULL || wlr_xdg_foreign_v2_create(server->wl_display, foreign) == NULL ||
	    server->protocols->idle_manager == NULL || server->protocols->power_manager == NULL ||
	    wlr_ext_data_control_manager_v1_create(server->wl_display, 1) == NULL ||
	    wlr_primary_selection_v1_device_manager_create(server->wl_display) == NULL) {
		free(server->protocols);
		server->protocols = NULL;
		return false;
	}
	int sizes[] = {24, 32, 48};
	wlr_xdg_toplevel_icon_manager_v1_set_sizes(server->protocols->icon_manager, sizes, 3);
	server->protocols->set_icon.notify = set_icon;
	wl_signal_add(&server->protocols->icon_manager->events.set_icon,
		      &server->protocols->set_icon);
	server->protocols->new_dialog.notify = new_dialog;
	wl_signal_add(&server->protocols->dialog_manager->events.new_dialog,
		      &server->protocols->new_dialog);
	server->protocols->new_shortcuts_inhibitor.notify = shortcuts_changed;
	wl_signal_add(&server->protocols->shortcuts_manager->events.new_inhibitor,
		      &server->protocols->new_shortcuts_inhibitor);
	server->protocols->keyboard_focus.notify = keyboard_focus_changed;
	wl_signal_add(&server->seat->keyboard_state.events.focus_change,
		      &server->protocols->keyboard_focus);
	server->protocols->new_virtual_keyboard.notify = new_virtual_keyboard;
	wl_signal_add(&server->protocols->virtual_keyboard_manager->events.new_virtual_keyboard,
		      &server->protocols->new_virtual_keyboard);
	server->protocols->new_virtual_pointer.notify = new_virtual_pointer;
	wl_signal_add(&server->protocols->virtual_pointer_manager->events.new_virtual_pointer,
		      &server->protocols->new_virtual_pointer);
	server->protocols->ring.notify = ring;
	wl_signal_add(&server->protocols->bell->events.ring, &server->protocols->ring);
	server->protocols->power_mode.notify = power_mode;
	wl_signal_add(&server->protocols->power_manager->events.set_mode,
		      &server->protocols->power_mode);
	server->protocols->new_inhibitor.notify = new_inhibitor;
	wl_signal_add(&server->protocols->idle_manager->events.new_inhibitor,
		      &server->protocols->new_inhibitor);
	server->protocols->primary_selection.notify = primary_selection;
	wl_signal_add(&server->seat->events.request_set_primary_selection,
		      &server->protocols->primary_selection);
	if (!shale_gestures_init(server) || !shale_constraints_init(server) ||
	    !shale_text_input_init(server) || !shale_input_method_init(server) ||
	    !shale_workspaces_init(server) || !shale_syncobj_init(server) ||
	    !shale_pacing_init(server) || !shale_dnd_init(server) ||
	    !shale_toplevel_drag_init(server) || !shale_transient_seats_init(server)) {
		shale_protocols_finish(server);
		return false;
	}
	server->tearing_manager = wlr_tearing_control_manager_v1_create(server->wl_display, 1);
	if (!server->tearing_manager) {
		shale_protocols_finish(server);
		return false;
	}
	shale_drm_lease_init(server);
	return true;
}

void shale_protocols_finish(struct shale_server *server) {
	server->tearing_manager = NULL;
	/* Finish transient seats before DND, and input methods before text
	 * inputs, while their dependencies are live. */
	shale_transient_seats_finish(server);
	shale_toplevel_drag_finish(server);
	shale_dnd_finish(server);
	shale_pacing_finish(server);
	shale_syncobj_finish(server);
	shale_workspaces_finish(server);
	shale_input_method_finish(server);
	shale_text_input_finish(server);
	shale_drm_lease_finish(server);
	shale_constraints_finish(server);
	shale_gestures_finish(server);
	if (server->protocols != NULL) {
		struct idle_inhibitor *entry, *tmp;
		wl_list_for_each_safe(entry, tmp, &server->protocols->inhibitors, link) {
			wl_list_remove(&entry->destroy.link);
			wl_list_remove(&entry->map.link);
			wl_list_remove(&entry->unmap.link);
			wl_list_remove(&entry->link);
			free(entry);
		}
		wl_list_remove(&server->protocols->set_icon.link);
		wl_list_remove(&server->protocols->new_dialog.link);
		wl_list_remove(&server->protocols->keyboard_focus.link);
		wl_list_remove(&server->protocols->new_shortcuts_inhibitor.link);
		wl_list_remove(&server->protocols->new_virtual_keyboard.link);
		wl_list_remove(&server->protocols->new_virtual_pointer.link);
		wl_list_remove(&server->protocols->ring.link);
		wl_list_remove(&server->protocols->power_mode.link);
		wl_list_remove(&server->protocols->new_inhibitor.link);
		wl_list_remove(&server->protocols->primary_selection.link);
	}
	free(server->protocols);
	server->protocols = NULL;
}
