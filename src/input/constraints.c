// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/util/region.h>
#include "shale.h"

struct constraint_entry {
	struct shale_constraints *owner;
	struct wlr_pointer_constraint_v1 *constraint;
	struct wl_list link;
	struct wl_listener destroy, region;
};
struct shale_constraints {
	struct shale_server *server;
	struct wlr_pointer_constraints_v1 *manager;
	struct constraint_entry *active;
	struct wlr_surface *suspended;
	struct wl_list entries;
	struct wl_listener new_constraint, focus, keyboard_focus;
	struct wl_event_source *region_idle;
};
static bool allowed(struct shale_server *s) {
	return s->cursor && !shale_input_is_modal(s) && s->cursor_mode == SHALE_CURSOR_PASSTHROUGH;
}
/* The place that the client asked for, for the time after its lock. */
static void apply_hint(struct shale_server *s, const struct wlr_pointer_constraint_v1 *constraint) {
	if (!allowed(s) || constraint->type != WLR_POINTER_CONSTRAINT_V1_LOCKED ||
	    !constraint->current.cursor_hint.enabled || !constraint->surface->mapped ||
	    s->seat->pointer_state.focused_surface != constraint->surface) {
		return;
	}
	double x = constraint->current.cursor_hint.x;
	double y = constraint->current.cursor_hint.y;
	if (pixman_region32_contains_point(&constraint->surface->input_region, (int)x, (int)y,
					   NULL)) {
		wlr_cursor_warp_closest(s->cursor, NULL,
					s->cursor->x - s->seat->pointer_state.sx + x,
					s->cursor->y - s->seat->pointer_state.sy + y);
		wlr_seat_pointer_notify_motion(s->seat, shale_now_msec(), x, y);
	}
}
static void deactivate(struct shale_constraints *c, bool hint) {
	if (!c->active) {
		return;
	}
	struct wlr_pointer_constraint_v1 *constraint = c->active->constraint;
	c->active = NULL; /* One-shot deactivation can synchronously free the entry. */
	if (hint) {
		apply_hint(c->server, constraint);
	}
	wlr_pointer_constraint_v1_send_deactivated(constraint);
}
static struct wlr_surface *root(struct wlr_surface *surface) {
	return surface ? wlr_surface_get_root_surface(surface) : NULL;
}
/* The part of the window can move away from the pointer, and the window can move or change its
 * size. A lock of a whole window stays: the pointer goes along, and an X11 game with raw input
 * takes a point without a lock for a turn. */
static bool holds_pointer(const struct shale_constraints *c) {
	const struct wlr_pointer_constraint_v1 *constraint = c->active->constraint;
	const struct wlr_seat_pointer_state *pointer = &c->server->seat->pointer_state;
	return (constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED &&
		!pixman_region32_not_empty(&constraint->current.region)) ||
	       pixman_region32_contains_point(&constraint->region, (int)pointer->sx,
					      (int)pointer->sy, NULL);
}
static void update_constraint(struct shale_constraints *c) {
	struct shale_server *s = c->server;
	struct wlr_surface *surface = s->seat->pointer_state.focused_surface;
	/* Without the keyboard a window may not hold the pointer: the user went to another one. */
	if (root(surface) != root(s->seat->keyboard_state.focused_surface)) {
		surface = NULL;
	}
	if (c->active &&
	    (!allowed(s) || c->active->constraint->surface != surface || !holds_pointer(c))) {
		deactivate(c, false);
	}
	if (c->active || !allowed(s) || !surface || c->suspended == surface) {
		return;
	}
	struct constraint_entry *entry;
	wl_list_for_each(entry, &c->entries, link) {
		struct wlr_pointer_constraint_v1 *constraint = entry->constraint;
		if (constraint->seat != s->seat || constraint->surface != surface) {
			continue;
		}
		/* The effective region includes the surface input region, even
		 * when the constraint was created after the last surface
		 * commit. */
		pixman_region32_copy(&constraint->region, &surface->input_region);
		if (pixman_region32_not_empty(&constraint->current.region)) {
			pixman_region32_intersect(&constraint->region, &constraint->region,
						  &constraint->current.region);
		}
		if (!pixman_region32_contains_point(&constraint->region,
						    (int)s->seat->pointer_state.sx,
						    (int)s->seat->pointer_state.sy, NULL)) {
			continue;
		}
		c->active = entry;
		wlr_pointer_constraint_v1_send_activated(constraint);
		break;
	}
}
static void entry_destroy(struct constraint_entry *entry) {
	if (entry->owner->active == entry) {
		entry->owner->active = NULL;
	}
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->region.link);
	wl_list_remove(&entry->link);
	free(entry);
}
static void destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct constraint_entry *entry = wl_container_of(listener, entry, destroy);
	if (entry->owner->active == entry) {
		apply_hint(entry->owner->server, entry->constraint);
	}
	entry_destroy(entry);
}
static void region_check(void *data) {
	struct shale_constraints *c = data;
	c->region_idle = NULL;
	update_constraint(c);
}
static void region_changed(struct wl_listener *listener, void *data) {
	(void)data;
	struct constraint_entry *entry = wl_container_of(listener, entry, region);
	struct shale_constraints *c = entry->owner;
	/* The end of a one-shot constraint frees it, and wlroots aborts on that in this event. */
	if (!c->region_idle) {
		c->region_idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(c->server->wl_display), region_check, c);
	}
}
static void new_constraint(struct wl_listener *listener, void *data) {
	struct shale_constraints *c = wl_container_of(listener, c, new_constraint);
	struct wlr_pointer_constraint_v1 *constraint = data;
	struct constraint_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->owner = c;
	entry->constraint = constraint;
	entry->destroy.notify = destroyed;
	entry->region.notify = region_changed;
	wl_signal_add(&constraint->events.destroy, &entry->destroy);
	wl_signal_add(&constraint->events.set_region, &entry->region);
	wl_list_insert(&c->entries, &entry->link);
	update_constraint(c);
}
static void focus_changed(struct wl_listener *listener, void *data) {
	struct shale_constraints *c = wl_container_of(listener, c, focus);
	struct wlr_seat_pointer_focus_change_event *event = data;
	if (event->old_surface != event->new_surface) {
		c->suspended = NULL;
	}
	update_constraint(c);
}
static void keyboard_focus_changed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_constraints *c = wl_container_of(listener, c, keyboard_focus);
	update_constraint(c);
}
void shale_constraints_release(struct shale_server *s) {
	if (!s->constraints) {
		return;
	}
	s->constraints->suspended = s->seat->pointer_state.focused_surface;
	deactivate(s->constraints, true);
}
bool shale_constraints_locked_place(struct shale_server *s, struct shale_dpoint *place) {
	if (!shale_constraints_active(s) ||
	    s->constraints->active->constraint->type != WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		return false;
	}
	const struct wlr_pointer_constraint_v1_state *state =
	    &s->constraints->active->constraint->current;
	*place = (struct shale_dpoint){s->seat->pointer_state.sx, s->seat->pointer_state.sy};
	if (state->cursor_hint.enabled) {
		*place = (struct shale_dpoint){state->cursor_hint.x, state->cursor_hint.y};
	}
	return true;
}
bool shale_constraints_active(struct shale_server *s) {
	if (!s->constraints) {
		return false;
	}
	update_constraint(s->constraints);
	return s->constraints->active != NULL;
}
bool shale_constraints_motion(struct shale_server *s, double *dx, double *dy) {
	struct shale_constraints *c = s->constraints;
	if (!c) {
		return true;
	}
	update_constraint(c);
	if (!c->active) {
		return true;
	}
	struct wlr_pointer_constraint_v1 *constraint = c->active->constraint;
	if (constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		return false;
	}
	double sx = s->seat->pointer_state.sx, sy = s->seat->pointer_state.sy;
	double x, y;
	if (!wlr_region_confine(&constraint->region, sx, sy, sx + *dx, sy + *dy, &x, &y)) {
		return false;
	}
	*dx = x - sx;
	*dy = y - sy;
	return true;
}
bool shale_constraints_init(struct shale_server *s) {
	struct shale_constraints *c = shale_xcalloc(1, sizeof(*c));
	c->server = s;
	wl_list_init(&c->entries);
	c->manager = wlr_pointer_constraints_v1_create(s->wl_display);
	if (!c->manager) {
		free(c);
		return false;
	}
	s->constraints = c;
	c->new_constraint.notify = new_constraint;
	wl_signal_add(&c->manager->events.new_constraint, &c->new_constraint);
	c->focus.notify = focus_changed;
	wl_signal_add(&s->seat->pointer_state.events.focus_change, &c->focus);
	c->keyboard_focus.notify = keyboard_focus_changed;
	wl_signal_add(&s->seat->keyboard_state.events.focus_change, &c->keyboard_focus);
	return true;
}
void shale_constraints_finish(struct shale_server *s) {
	struct shale_constraints *c = s->constraints;
	if (!c) {
		return;
	}
	if (c->region_idle) {
		wl_event_source_remove(c->region_idle);
	}
	deactivate(c, false);
	struct constraint_entry *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &c->entries, link) {
		entry_destroy(entry);
	}
	wl_list_remove(&c->new_constraint.link);
	wl_list_remove(&c->focus.link);
	wl_list_remove(&c->keyboard_focus.link);
	free(c);
	s->constraints = NULL;
}
