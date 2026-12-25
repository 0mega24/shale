// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>

#include "overview_cards.h"

#define DRAG_DISTANCE 8 /* px: less is a click */
#define WHEEL_STEP 120	/* one click of a wheel, in the unit of wl_pointer.axis_value120 */
#define FINGER_STEP 80	/* px of two fingers */

static void commit_selected(struct shale_server *server, bool by_pointer) {
	if (server->overview.selected == NULL) {
		return;
	}
	shale_id window_id = server->overview.selected->window_id;
	server->overview.chosen_id = window_id;
	shale_overview_leave(server, "node", window_id, by_pointer);
}

/* The order in which an arrow looks: its own workspace, then along the line of the workspaces, then
 * what the next monitor shows. The thumbnails past the edge of a monitor lie where the next one is,
 * so the places alone do not tell. Negative: never. */
static int arrow_rank(struct shale_server *server, const struct shale_overview_card *from,
		      const struct shale_overview_card *card, bool down) {
	if (from->thumbnail == NULL || card->thumbnail == NULL ||
	    card->thumbnail == from->thumbnail) {
		return 0;
	}
	if (card->monitor_id == from->monitor_id) {
		bool vertical =
		    strcmp(shale_config_get(server, "overview.direction"), "vertical") == 0;
		return down == vertical ? 1 : -1;
	}
	return wlr_box_contains_point(&card->thumbnail->limits,
				      card->target.x + card->target.width / 2.0,
				      card->target.y + card->target.height / 2.0)
		   ? 2
		   : -1;
}

static void select_direction(struct shale_server *server, int dx, int dy) {
	struct shale_overview_card *from = server->overview.selected;
	if (from == NULL) {
		return;
	}
	double fx = from->target.x + from->target.width / 2.0;
	double fy = from->target.y + from->target.height / 2.0;
	double best_score = HUGE_VAL;
	int best_rank = INT_MAX;
	struct shale_overview_card *best = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card == from || !card->found) {
			continue;
		}
		double cx = card->target.x + card->target.width / 2.0;
		double cy = card->target.y + card->target.height / 2.0;
		double primary = dx != 0 ? (cx - fx) * dx : (cy - fy) * dy;
		int rank = arrow_rank(server, from, card, dy != 0);
		if (primary <= 0 || rank < 0) {
			continue;
		}
		double secondary = dx != 0 ? fabs(cy - fy) : fabs(cx - fx);
		double score = primary + secondary * 2.0;
		if (rank < best_rank || (rank == best_rank && score < best_score)) {
			best_rank = rank;
			best_score = score;
			best = card;
		}
	}
	shale_overview_show_card(server, best);
}

/* The cards change now and not in the next frame, so that Enter takes a window that it found. */
static void change_search(struct shale_server *server, const char *search) {
	if (strcmp(server->overview.search, search) == 0) {
		return;
	}
	snprintf(server->overview.search, sizeof(server->overview.search), "%s", search);
	if (!shale_overview_update_cards(server)) {
		shale_overview_destroy(server);
		return;
	}
	shale_overview_show_card(server, server->overview.selected);
}

static bool is_switching(const struct shale_server *server) {
	return strcmp(server->overview.style, "switcher") == 0;
}

/* The arrow that a letter stands for: with ctrl, or in the switcher, where nothing types. */
static xkb_keysym_t find_arrow(xkb_keysym_t letter) {
	switch (letter) {
	case XKB_KEY_h:
		return XKB_KEY_Left;
	case XKB_KEY_j:
		return XKB_KEY_Down;
	case XKB_KEY_k:
		return XKB_KEY_Up;
	case XKB_KEY_l:
		return XKB_KEY_Right;
	default:
		return XKB_KEY_NoSymbol;
	}
}

static void type_text(struct shale_server *server, const char *text) {
	char search[sizeof(server->overview.search)];
	int length = snprintf(search, sizeof(search), "%s%s", server->overview.search, text);
	if (length < (int)sizeof(search)) { /* else there is no room for the whole character */
		change_search(server, search);
	}
}

static void erase_character(struct shale_server *server) {
	char search[sizeof(server->overview.search)];
	size_t length = strlen(server->overview.search);
	if (length > 0) {
		length--;
	}
	/* back to the start of the UTF-8 character */
	while (length > 0 && (server->overview.search[length] & 0xc0) == 0x80) {
		length--;
	}
	snprintf(search, sizeof(search), "%.*s", (int)length, server->overview.search);
	change_search(server, search);
}

/* False when the Overview has no use for this key. */
static bool use_key(struct shale_server *server, const struct shale_overview_key *key) {
	uint32_t held = key->modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO);
	unsigned char first = (unsigned char)key->text[0];
	if (!is_switching(server) && held == 0 && first >= ' ' && first != 0x7f) {
		type_text(server, key->text);
		return true;
	}
	xkb_keysym_t keysym = key->keysym;
	if ((is_switching(server) || held == WLR_MODIFIER_CTRL) &&
	    find_arrow(keysym) != XKB_KEY_NoSymbol) {
		keysym = find_arrow(keysym);
	}
	if (is_switching(server) && keysym == XKB_KEY_space) {
		keysym = XKB_KEY_Return;
	}
	switch (keysym) {
	case XKB_KEY_Escape:
		if (server->overview.search[0] != '\0') {
			change_search(server, "");
			break;
		}
		shale_overview_close(server);
		break;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		commit_selected(server, false);
		break;
	case XKB_KEY_BackSpace:
		if (is_switching(server)) {
			break;
		}
		if (held == WLR_MODIFIER_CTRL) {
			change_search(server, "");
		} else {
			erase_character(server);
		}
		break;
	case XKB_KEY_Tab:
		if (held != 0 && !is_switching(server) &&
		    shale_bindings_want(server, key->modifiers, keysym)) {
			return false;
		}
		if (key->modifiers & WLR_MODIFIER_SHIFT) {
			shale_overview_select_next(server, -1);
		} else {
			shale_overview_select_next(server, 1);
		}
		break;
	case XKB_KEY_Left:
		select_direction(server, -1, 0);
		break;
	case XKB_KEY_Right:
		select_direction(server, 1, 0);
		break;
	case XKB_KEY_Up:
		select_direction(server, 0, -1);
		break;
	case XKB_KEY_Down:
		select_direction(server, 0, 1);
		break;
	default: /* with one of these it can be a bind, such as the one that opened it */
		return held == 0;
	}
	return true;
}

bool shale_overview_handle_key(struct shale_server *server, const struct shale_overview_key *key) {
	bool own = key->released && server->overview.suppress_release == key->keysym;
	if (own) {
		server->overview.suppress_release = XKB_KEY_NoSymbol;
	}
	/* From the moment that it closes the keys are for the windows, while the pictures fade. */
	if (!shale_overview_is_open(server)) {
		return own;
	}
	if (shale_layer_takes_keyboard(server)) {
		return false; /* a launcher that opened above it */
	}
	if (key->released) {
		if (is_switching(server) && key->keysym == server->overview.release_key) {
			commit_selected(server, false);
			shale_overview_close(server); /* also with nothing to take */
		}
		return true;
	}
	bool used = use_key(server, key);
	if (used) {
		server->overview.suppress_release = key->keysym;
	}
	return used;
}

static struct shale_overview_card *card_at(struct shale_server *server, bool at_rest) {
	double x = server->cursor->x, y = server->cursor->y;
	struct shale_overview_card *card, *found = NULL;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->thumbnail != NULL &&
		    !wlr_box_contains_point(&card->thumbnail->limits, x, y)) {
			continue;
		}
		if (wlr_box_contains_point(at_rest ? &card->target : &card->current, x, y)) {
			found = card;
		}
	}
	return found;
}

/* The Overview covers the windows, so a surface at the pointer is a bar, a menu or a notification
 * above it. While a button is down on one, it keeps the pointer. */
static bool pointer_is_above(struct shale_server *server) {
	if (server->seat->pointer_state.button_count > 0) {
		return true;
	}
	double sx, sy;
	struct wlr_surface *surface = NULL;
	shale_subspace_toplevel_at(server, server->cursor->x, server->cursor->y, &surface, &sx,
				   &sy);
	return surface != NULL;
}

static void drag(struct shale_server *server) {
	struct shale_overview *overview = &server->overview;
	double dx = server->cursor->x - overview->press_point.x;
	double dy = server->cursor->y - overview->press_point.y;
	if (!overview->dragging && hypot(dx, dy) >= DRAG_DISTANCE &&
	    shale_overview_wants_thumbnails(server)) {
		overview->dragging = true;
	}
	if (overview->dragging) {
		shale_cursor_set_xcursor(server, "grabbing");
		shale_animation_schedule(server);
	}
}

/* On another workspace the window moves there, else its card goes back, as without a card here. */
static void drop(struct shale_server *server, struct shale_overview_card *card) {
	struct shale_overview_thumbnail *thumbnail =
	    card != NULL ? shale_overview_thumbnail_at(server, server->cursor->x, server->cursor->y)
			 : NULL;
	server->overview.dragging = false;
	shale_cursor_set_xcursor(server, "default");
	if (thumbnail != NULL && thumbnail->subspace_id != card->subspace_id) {
		shale_overview_run(server, "node", card->window_id, "-w", thumbnail->subspace_id);
		shale_overview_request_rebuild(server);
	} else if (!shale_overview_arrange(server, true)) {
		shale_overview_destroy(server);
	}
}

void shale_overview_cancel_press(struct shale_server *server) {
	server->overview.pressed = NULL;
	if (server->overview.dragging) {
		drop(server, NULL);
	}
}

bool shale_overview_handle_motion(struct shale_server *server) {
	if (!server->overview.active) {
		return false;
	}
	if (server->overview.pressed != NULL) {
		drag(server);
		return true;
	}
	if (pointer_is_above(server)) {
		return false;
	}
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING &&
	    shale_config_get_bool(server, "overview.select_on_hover", true)) {
		shale_overview_select_card(server, card_at(server, false));
	}
	shale_pointer_enter(server, NULL, 0, 0);
	shale_cursor_set_xcursor(server, "default");
	return true;
}

static void press(struct shale_server *server, uint32_t button) {
	struct shale_overview_card *card = card_at(server, false);
	if (card != NULL) {
		shale_overview_select_card(server, card);
		if (button == BTN_LEFT) {
			server->overview.pressed = card;
			server->overview.press_point =
			    (struct shale_dpoint){server->cursor->x, server->cursor->y};
			server->overview.press_box = card->current;
		} else if (button == BTN_MIDDLE) {
			shale_overview_run(server, "node", card->window_id, "-c", 0);
			card->dirty = true;
		}
		return;
	}
	if (button != BTN_LEFT) {
		return;
	}
	struct shale_overview_thumbnail *thumbnail =
	    shale_overview_thumbnail_at(server, server->cursor->x, server->cursor->y);
	if (thumbnail != NULL) {
		shale_overview_leave(server, "subspace", thumbnail->subspace_id, true);
	} else {
		shale_overview_close(server);
	}
}

/* Only presses are consumed. A release always goes to the seat: wlr_seat
 * drops a release whose press it did not get, and a lost release leaves the
 * button held there, which drops every later press of it. */
bool shale_overview_handle_button(struct shale_server *server, uint32_t button, bool pressed) {
	if (!server->overview.active) {
		return false;
	}
	bool closing = server->overview.phase == SHALE_OVERVIEW_CLOSING;
	if (pressed) {
		if (pointer_is_above(server)) {
			return false;
		}
		if (!closing && server->overview.pressed == NULL) {
			press(server, button);
		}
		return true;
	}
	struct shale_overview_card *card = server->overview.pressed;
	if (button != BTN_LEFT || card == NULL) {
		return false;
	}
	server->overview.pressed = NULL;
	if (server->overview.dragging) {
		drop(server, card);
	} else {
		shale_overview_select_card(server, card);
		commit_selected(server, true);
	}
	return false;
}

bool shale_overview_handle_axis(struct shale_server *server,
				const struct wlr_pointer_axis_event *event) {
	if (!server->overview.active || pointer_is_above(server)) {
		return false;
	}
	if (event->delta == 0) { /* the fingers stopped */
		server->overview.scroll = 0;
		return true;
	}
	bool wheel = event->delta_discrete != 0;
	int step = wheel ? WHEEL_STEP : FINGER_STEP;
	server->overview.scroll += wheel ? event->delta_discrete : event->delta;
	int steps = (int)(server->overview.scroll / step);
	server->overview.scroll -= steps * step;
	shale_id monitor = shale_monitor_at(server, server->cursor->x, server->cursor->y);
	if (steps == 0 || monitor == 0 || server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		return true;
	}
	for (int i = 0; i < abs(steps); i++) {
		shale_overview_step(server, monitor, steps);
	}
	if (server->overview.pressed == NULL) {
		shale_overview_select_card(server, card_at(server, true));
	}
	return true;
}

static bool require_open(struct shale_server *server, char *err, size_t errlen) {
	if (!shale_overview_is_open(server)) {
		snprintf(err, errlen, "the overview is not open");
		return false;
	}
	return true;
}

bool shale_overview_select(struct shale_server *server, shale_id window_id, char *err,
			   size_t errlen) {
	if (!require_open(server, err, errlen)) {
		return false;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->window_id == window_id) {
			shale_overview_show_card(server, card);
			return true;
		}
	}
	snprintf(err, errlen, "the overview has no card for this window");
	return false;
}

bool shale_overview_set_search(struct shale_server *server, const char *search, char *err,
			       size_t errlen) {
	if (!require_open(server, err, errlen)) {
		return false;
	}
	change_search(server, search);
	return true;
}
