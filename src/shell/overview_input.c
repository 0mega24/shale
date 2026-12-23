// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>

#include "overview_cards.h"

static void commit_selected(struct shale_server *server, bool by_pointer) {
	if (server->overview.selected == NULL) {
		return;
	}
	server->overview.action_pending = true;
	server->overview.pending_by_pointer = by_pointer;
	server->overview.pending_id = server->overview.selected->window_id;
	shale_overview_close(server);
}

static void select_direction(struct shale_server *server, int dx, int dy) {
	struct shale_overview_card *from = server->overview.selected;
	if (from == NULL) {
		return;
	}
	double fx = from->target.x + from->target.width / 2.0;
	double fy = from->target.y + from->target.height / 2.0;
	double best_score = HUGE_VAL;
	struct shale_overview_card *best = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card == from) {
			continue;
		}
		double cx = card->target.x + card->target.width / 2.0;
		double cy = card->target.y + card->target.height / 2.0;
		double primary = dx != 0 ? (cx - fx) * dx : (cy - fy) * dy;
		if (primary <= 0) {
			continue;
		}
		double secondary = dx != 0 ? fabs(cy - fy) : fabs(cx - fx);
		double score = primary + secondary * 2.0;
		if (score < best_score) {
			best_score = score;
			best = card;
		}
	}
	shale_overview_select_card(server, best);
}

/* The cards change now and not in the next frame, so that Enter takes a window that it found. */
static void change_search(struct shale_server *server, const char *search) {
	if (strcmp(server->overview.search, search) == 0) {
		return;
	}
	snprintf(server->overview.search, sizeof(server->overview.search), "%s", search);
	if (!shale_overview_reconcile_cards(server)) {
		shale_overview_destroy(server);
	}
}

static bool is_switching(const struct shale_server *server) {
	return strcmp(server->overview.mode, "switch") == 0;
}

/* The arrow that a letter stands for: with ctrl, or in the switch mode, where nothing types. */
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
		server->overview.suppress_release = key->keysym;
		shale_overview_close(server);
		break;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		server->overview.suppress_release = key->keysym;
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
	if (!server->overview.active) {
		if (key->released && server->overview.suppress_release == key->keysym) {
			server->overview.suppress_release = XKB_KEY_NoSymbol;
			return true;
		}
		return false;
	}
	bool closing = server->overview.phase == SHALE_OVERVIEW_CLOSING;
	if (key->released) {
		if (!closing && is_switching(server) &&
		    key->keysym == server->overview.release_key) {
			commit_selected(server, false);
			shale_overview_close(server); /* also with nothing to take */
		}
		return true;
	}
	return closing || use_key(server, key);
}

static struct shale_overview_card *card_at(struct shale_server *server, double x, double y) {
	struct shale_overview_card *card;
	wl_list_for_each_reverse(card, &server->overview.cards, link) {
		if (x >= card->current.x && y >= card->current.y &&
		    x < card->current.x + card->current.width &&
		    y < card->current.y + card->current.height) {
			return card;
		}
	}
	return NULL;
}

bool shale_overview_handle_motion(struct shale_server *server) {
	if (!server->overview.active) {
		return false;
	}
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING &&
	    shale_config_get_bool(server, "overview.focus_follows_mouse", true)) {
		shale_overview_select_card(server,
					   card_at(server, server->cursor->x, server->cursor->y));
	}
	shale_pointer_enter(server, NULL, 0, 0);
	shale_cursor_set_xcursor(server, "default");
	return true;
}

/* Only presses are consumed. A release always goes to the seat: wlr_seat
 * drops a release whose press it did not get, and a lost release leaves the
 * button held there, which drops every later press of it. */
bool shale_overview_handle_button(struct shale_server *server, uint32_t button, bool pressed) {
	if (!server->overview.active || !pressed) {
		return false;
	}
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING) {
		struct shale_overview_card *card =
		    card_at(server, server->cursor->x, server->cursor->y);
		if (card != NULL) {
			shale_overview_select_card(server, card);
		}
		if (button == BTN_LEFT && card != NULL) {
			commit_selected(server, true);
		} else if (button == BTN_LEFT) {
			shale_overview_close(server);
		} else if (button == BTN_MIDDLE && card != NULL) {
			shale_overview_dispatch_action(server, "node -c {}", card->window_id);
			card->dirty = true;
		}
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
		if (window_id != 0 && card->window_id == window_id) {
			shale_overview_select_card(server, card);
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
