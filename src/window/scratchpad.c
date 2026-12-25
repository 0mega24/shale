// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/util/log.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

/* A program that a toggle started. It stays in the list when it has its window: a second window of
 * the same program must not take the launch of another one. */
struct shale_scratchpad_pending {
	char profile[64];
	uint32_t spawned_ms;
	pid_t pid;
	char token[64];	    /* what XDG_ACTIVATION_TOKEN was for it */
	bool guessed, done; /* a window has it that may be another one, or its own window */
	bool early;	    /* its first window has it, and no rule asked for that one: a splash? */
	struct wl_list link;
};

#define SCRATCHPAD_PENDING_TIMEOUT_MS 10000

static void show_and_focus(struct shale_server *server, struct shale_toplevel *toplevel);

static bool is_shown(struct shale_toplevel *toplevel) {
	return toplevel->scene_tree->node.enabled && !shale_toplevel_hiding(toplevel);
}

static bool is_fresh(const struct shale_scratchpad_pending *p) {
	return shale_now_msec() - p->spawned_ms <= SCRATCHPAD_PENDING_TIMEOUT_MS;
}

static bool waits_for_window(const struct shale_scratchpad_pending *p) {
	return !p->guessed && !p->done && !p->early && is_fresh(p);
}

static void purge_stale_pending(struct shale_server *server) {
	struct shale_scratchpad_pending *p, *tmp;
	wl_list_for_each_safe(p, tmp, &server->scratchpad.pending, link) {
		if (!is_fresh(p)) {
			wl_list_remove(&p->link);
			free(p);
		}
	}
}

static bool is_starting(struct shale_server *server, const char *profile) {
	struct shale_scratchpad_pending *p;
	wl_list_for_each(p, &server->scratchpad.pending, link) {
		if (waits_for_window(p) && strcmp(p->profile, profile) == 0) {
			return true;
		}
	}
	return false;
}

/* The launch that a window surely belongs to: by its token, else by its process. */
static struct shale_scratchpad_pending *find_own_launch(struct shale_toplevel *toplevel) {
	pid_t pid = shale_toplevel_pid(toplevel);
	struct shale_scratchpad_pending *p;
	wl_list_for_each(p, &toplevel->server->scratchpad.pending, link) {
		if (toplevel->launch != 0 ? p->pid == toplevel->launch
					  : shale_child_started(p->pid, pid)) {
			return p;
		}
	}
	return NULL;
}

bool shale_scratchpad_started(struct shale_toplevel *toplevel) {
	const struct shale_scratchpad_pending *own = find_own_launch(toplevel);
	return toplevel->scratchpad_by_toggle ||
	       (own != NULL && !own->done && !own->early && is_fresh(own));
}

/* A window that says nothing gets the oldest launch. Its real window still gets it later. */
static struct shale_scratchpad_pending *guess_launch(struct shale_server *server) {
	struct shale_scratchpad_pending *p;
	wl_list_for_each(p, &server->scratchpad.pending, link) {
		if (waits_for_window(p)) {
			return p;
		}
	}
	return NULL;
}

/* The profile that a toggle promised to this new window, or NULL. */
static const char *take_launch(struct shale_toplevel *toplevel) {
	struct shale_scratchpad_pending *own = find_own_launch(toplevel);
	if (own != NULL) {
		/* A window that has the rule still gets the launch after one that has not. */
		const bool ruled = shale_rule_match_state(toplevel->server, toplevel, "scratchpad");
		const bool first = !own->done && (ruled || !own->early) && is_fresh(own);
		if (ruled) {
			own->done = true;
		} else {
			own->early = true;
			toplevel->scratchpad_by_toggle = true;
		}
		return first ? own->profile : NULL;
	}
	struct shale_scratchpad_pending *guess = guess_launch(toplevel->server);
	if (guess == NULL) {
		return NULL;
	}
	guess->guessed = true;
	return guess->profile;
}

bool shale_scratchpad_take_token(struct shale_toplevel *toplevel, const char *token) {
	struct shale_scratchpad_pending *p;
	wl_list_for_each(p, &toplevel->server->scratchpad.pending, link) {
		if (strcmp(p->token, token) == 0) {
			toplevel->launch = p->pid;
			return true;
		}
	}
	return false;
}

/* The token names the launch when a server opens the window, as with footclient. */
static void launch_profile(struct shale_server *server, const char *profile) {
	char key[128];
	snprintf(key, sizeof(key), "scratchpad.command.%s", profile);
	const char *cmd = shale_config_get(server, key);
	if (cmd == NULL || cmd[0] == '\0') {
		return;
	}
	struct wlr_xdg_activation_token_v1 *token =
	    wlr_xdg_activation_token_v1_create(server->xdg_activation);
	const char *name = token != NULL ? wlr_xdg_activation_token_v1_get_name(token) : "";
	setenv("XDG_ACTIVATION_TOKEN", name, true);
	pid_t pid = shale_spawn_command(&server->children, cmd);
	unsetenv("XDG_ACTIVATION_TOKEN");
	if (pid <= 0) {
		return;
	}
	purge_stale_pending(server);
	struct shale_scratchpad_pending *p = shale_xcalloc(1, sizeof(*p));
	snprintf(p->profile, sizeof(p->profile), "%s", profile);
	snprintf(p->token, sizeof(p->token), "%s", name);
	p->spawned_ms = shale_now_msec();
	p->pid = pid;
	wl_list_insert(server->scratchpad.pending.prev, &p->link); /* the oldest one first */
}

void shale_scratchpad_init(struct shale_server *server) {
	wl_list_init(&server->scratchpad.windows);
	wl_list_init(&server->scratchpad.pending);
	server->scratchpad.last_shown = NULL;
}

/* They show on the monitor with the focus, wherever their boxes reach. */
static shale_id place_monitor(struct shale_server *server) {
	const shale_id m = shale_placement_focused(server);
	return m != 0 ? m : shale_focused_monitor(server); /* none is here: the last one */
}

struct wlr_box shale_scratchpad_box(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	shale_id m = place_monitor(server);
	shale_id d = shale_monitor_subspace(server, m);
	struct wlr_box box = d == 0 && m != 0 ? shale_monitor_free_rect(server, m)
					      : shale_subspace_layout_rect(server, d);
	if (toplevel->scratchpad_placed) {
		box = shale_floating_resolve_place(toplevel, toplevel->scratchpad_place, box);
		const struct wlr_box drawn = shale_placement_drawn_box(toplevel, box);
		struct wlr_box kept = drawn;
		shale_monitor_keep_on(server, m, &kept);
		box.x += kept.x - drawn.x;
		box.y += kept.y - drawn.y;
		return box;
	}
	double width_ratio =
	    shale_config_get_double_for_subspace(server, d, "scratchpad.width_ratio", 0.5);
	double height_ratio =
	    shale_config_get_double_for_subspace(server, d, "scratchpad.height_ratio", 0.5);
	struct wlr_box centered =
	    box_center_in((struct wlr_box){.width = (int)(box.width * width_ratio),
					   .height = (int)(box.height * height_ratio)},
			  box);
	return shale_rule_place(toplevel, shale_placement_limit_size(toplevel, centered, box), box);
}

static void draw_entry(struct shale_toplevel *toplevel, bool focused) {
	toplevel->given = shale_scratchpad_box(toplevel);
	toplevel->scratchpad_monitor = place_monitor(toplevel->server);
	toplevel->rounded.edges = 0; /* it stays around its middle */
	struct wlr_box box = shale_placement_drawn_box(toplevel, toplevel->given);
	toplevel->box = box;
	toplevel->has_outer_box = true;
	if (!shale_toplevel_hiding(toplevel)) {
		toplevel->anim.box_to = box; /* a running show must end at the new box */
		toplevel->anim.full = (struct shale_isize){box.width, box.height};
	}
	shale_events_changed_window(toplevel);
	toplevel->applied_border_width = shale_toplevel_border_width(toplevel);
	struct wlr_box content = box_inset(box, toplevel->applied_border_width);
	shale_toplevel_set_position(toplevel, content.x, content.y);
	shale_border_update_box(toplevel, box, focused, false, false);
	shale_effects_apply_toplevel(toplevel);
}

static void position_entry(struct shale_toplevel *toplevel, bool focused) {
	draw_entry(toplevel, focused);
	const struct wlr_box asked = box_inset(toplevel->given, toplevel->applied_border_width);
	shale_toplevel_set_size(toplevel, asked.width, asked.height);
}

/* One that is hidden already stays hidden when the others come back. */
static void hide_dialog(struct shale_toplevel *dialog, struct shale_toplevel *toplevel) {
	if (!shale_toplevel_is_minimized(dialog)) {
		dialog->hidden_with = toplevel->id;
		shale_tree_set_flag(dialog, SHALE_WINDOW_FLAG_MINIMIZED, true);
	}
}

static void hide_dialogs(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_toplevel *dialog;
	wl_list_for_each(dialog, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(dialog) != 0 &&
		    shale_toplevel_in_family_of(dialog, toplevel)) {
			hide_dialog(dialog, toplevel);
		}
	}
}

static void hide_family(struct shale_server *server, struct shale_toplevel *toplevel) {
	hide_dialogs(server, toplevel);
	shale_toplevel_set_visible(toplevel, false);
}

/* The dialogs go first: core gives the focus of one to its parent. */
static void hide_entry(struct shale_server *server, struct shale_toplevel *toplevel) {
	hide_family(server, toplevel);
	shale_window_hide_scratchpad(&server->model, toplevel->id);
	shale_refocus(server);
}

/* d: where they come back, or NULL for where they were. */
static void show_dialogs(struct shale_server *server, struct shale_toplevel *toplevel, shale_id d) {
	struct shale_toplevel *dialog;
	wl_list_for_each(dialog, &server->capture_toplevels, capture_link) {
		if (dialog->hidden_with != toplevel->id) {
			continue;
		}
		dialog->hidden_with = 0;
		if (d != 0 && shale_toplevel_subspace(dialog) != d) {
			shale_tree_move_toplevel_to_subspace(server, dialog, d);
		}
		shale_tree_set_flag(dialog, SHALE_WINDOW_FLAG_MINIMIZED, false);
	}
}

/* It comes to another monitor, as when its own one goes: its dialogs come along. */
static void take_dialogs_along(struct shale_server *server, struct shale_toplevel *toplevel) {
	const shale_id d = shale_monitor_subspace(server, toplevel->scratchpad_monitor);
	struct shale_toplevel *dialog;
	wl_list_for_each(dialog, &server->capture_toplevels, capture_link) {
		if (!shale_toplevel_is_minimized(dialog) &&
		    shale_toplevel_in_family_of(dialog, toplevel)) {
			shale_tree_move_toplevel_to_subspace(server, dialog, d);
		}
	}
}

static const char *default_profile(struct shale_toplevel *toplevel) {
	if (toplevel->scratchpad_profile[0] != '\0') {
		return toplevel->scratchpad_profile;
	}
	const char *app_id = shale_toplevel_app_id(toplevel);
	return app_id != NULL ? app_id : "";
}

static void add_entry(struct shale_server *server, struct shale_toplevel *toplevel,
		      const char *profile) {
	if (profile != toplevel->scratchpad_profile) {
		snprintf(toplevel->scratchpad_profile, sizeof(toplevel->scratchpad_profile), "%s",
			 profile);
	}
	shale_placement_make_scratch(toplevel);
	toplevel->scratchpad_focus = 0;
	wl_list_insert(&server->scratchpad.windows, &toplevel->scratchpad_link);
	position_entry(toplevel, false);
	shale_toplevel_apply_rule_effects(toplevel);
}

void shale_scratchpad_add(struct shale_server *server, struct shale_toplevel *toplevel) {
	const char *launched = take_launch(toplevel);
	/* A newly mapped scratchpad has never been shown. Hiding it with a
	 * fade exposes its initial client geometry for the duration of the
	 * fade. */
	shale_toplevel_set_enabled(toplevel, false);
	add_entry(server, toplevel, launched != NULL ? launched : default_profile(toplevel));
	if (launched != NULL) {
		show_and_focus(server, toplevel);
	}
}

void shale_scratchpad_remove(struct shale_toplevel *toplevel) {
	if (!shale_placement_is_scratchpad(toplevel)) {
		return;
	}
	if (toplevel->server->scratchpad.last_shown == toplevel) {
		toplevel->server->scratchpad.last_shown = NULL;
	}
	wl_list_remove(&toplevel->scratchpad_link);
	show_dialogs(toplevel->server, toplevel, 0);
	shale_events_changed_window(toplevel);
}

static struct shale_toplevel *find_for_profile(struct shale_server *server, const char *profile) {
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		if (profile == NULL || profile[0] == '\0' ||
		    strcasecmp(entry->scratchpad_profile, profile) == 0) {
			return entry;
		}
	}
	return NULL;
}

void shale_scratchpad_blur(struct shale_server *server, struct wlr_surface *prev_surface,
			   struct wlr_surface *next_surface) {
	if (prev_surface == NULL) {
		return;
	}
	struct wlr_surface *next_root = NULL;
	if (next_surface != NULL) {
		next_root = wlr_surface_get_root_surface(next_surface);
	}
	if (prev_surface == next_surface || prev_surface == next_root) {
		return;
	}
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		if (shale_toplevel_surface(entry) == prev_surface &&
		    entry->scene_tree->node.enabled) {
			hide_family(server, entry);
			shale_window_hide_scratchpad(&server->model, entry->id);
			return;
		}
	}
}

/* The window of its family that had the keyboard last, or else itself. */
static struct shale_toplevel *last_focus(struct shale_server *server,
					 struct shale_toplevel *toplevel) {
	struct shale_toplevel *last = shale_placement_window(server, toplevel->scratchpad_focus);
	return last != NULL && shale_toplevel_surface(last)->mapped &&
		       shale_toplevel_in_family_of(last, toplevel)
		   ? last
		   : toplevel;
}

static void show_entry(struct shale_server *server, struct shale_toplevel *toplevel) {
	/* Resolve the target before the show animation captures its box. */
	position_entry(toplevel, true);
	shale_toplevel_set_visible(toplevel, true);
	server->scratchpad.last_shown = toplevel;
	show_dialogs(server, toplevel, shale_focused_subspace(server));
}

void shale_scratchpad_place(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0) {
		return; /* no monitor is here: they stay as they are */
	}
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		const struct wlr_box place = shale_scratchpad_box(entry);
		const bool moves = entry->scratchpad_monitor != place_monitor(server);
		if (is_shown(entry) && (moves || !wlr_box_equal(&place, &entry->given))) {
			position_entry(entry, true);
			if (moves && shale_placement_is_visible(entry)) {
				take_dialogs_along(server, entry);
			}
		}
	}
}

void shale_scratchpad_take_answer(struct shale_toplevel *toplevel, struct shale_isize drawn) {
	shale_placement_learn_drawn(toplevel, drawn);
	const struct wlr_box box = shale_placement_drawn_box(toplevel, toplevel->given);
	if (is_shown(toplevel) && !wlr_box_equal(&box, &toplevel->box)) {
		draw_entry(toplevel, true); /* it is asked for its size when it comes again */
	}
}

void shale_scratchpad_update(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0) {
		return; /* no monitor is here: they stay as they are */
	}
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		bool visible = shale_placement_is_visible(entry);
		if (visible) {
			entry->scratchpad_focus = server->model.now.focus;
		}
		if (!visible && is_shown(entry)) {
			hide_family(server, entry);
		} else if (visible && !is_shown(entry)) {
			show_entry(server, entry);
		}
	}
	shale_scratchpad_place(server);
}

static void show_and_focus(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (server->session_locked) {
		return;
	}
	struct shale_toplevel *focus = last_focus(server, toplevel);
	show_entry(server, toplevel);
	/* It shows at once, also when the keyboard has to wait for a layer surface. */
	shale_placement_focus_window(focus, false);
	shale_scratchpad_update(server);
	shale_toplevel_show_for_focus(focus);
	shale_focus_toplevel(focus, shale_toplevel_surface(focus));
	shale_scene_restack(server);
}

bool shale_scratchpad_show(struct shale_toplevel *toplevel) {
	show_and_focus(toplevel->server, toplevel);
	return !toplevel->server->session_locked;
}

void shale_scratchpad_set_place(struct shale_toplevel *toplevel,
				const struct shale_length place[4]) {
	memcpy(toplevel->scratchpad_place, place, sizeof(toplevel->scratchpad_place));
	toplevel->scratchpad_placed = true;
	position_entry(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

static bool is_focused_visible_scratch(struct shale_server *server, struct shale_toplevel *entry) {
	return shale_toplevel_in_family_of(server->focused_toplevel, entry) &&
	       entry->scene_tree->node.enabled;
}

/* The one that shows and has the focus, itself or a dialog of it. */
static struct shale_toplevel *find_front(struct shale_server *server) {
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		if (is_focused_visible_scratch(server, entry)) {
			return entry;
		}
	}
	return NULL;
}

void shale_scratchpad_toggle(struct shale_server *server, const char *profile) {
	const char *effective_profile = profile;
	if (effective_profile == NULL) {
		const char *def = shale_config_get(server, "scratchpad.default");
		if (def != NULL && def[0] != '\0') {
			effective_profile = def;
		}
	}

	if (profile == NULL) {
		struct shale_toplevel *front = find_front(server);
		if (front != NULL) {
			hide_entry(server, front);
			return;
		}
	}

	struct shale_toplevel *entry = find_for_profile(server, effective_profile);
	if (entry != NULL) {
		if (profile != NULL && is_focused_visible_scratch(server, entry)) {
			hide_entry(server, entry);
			return;
		}
		show_and_focus(server, entry);
		return;
	}

	if (effective_profile == NULL || effective_profile[0] == '\0') {
		return;
	}
	/* A window that moved out still answers its profile: focus it in the tree
	 * rather than spawning a second instance. */
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(top) != 0 &&
		    strcasecmp(top->scratchpad_profile, effective_profile) == 0 &&
		    shale_toplevel_activate_visible(top)) {
			return;
		}
	}

	if (!is_starting(server, effective_profile)) {
		launch_profile(server, effective_profile);
	}
}

void shale_scratchpad_toggle_last(struct shale_server *server) {
	struct shale_toplevel *toplevel = server->scratchpad.last_shown;
	if (toplevel == NULL || !shale_placement_is_scratchpad(toplevel)) {
		server->scratchpad.last_shown = NULL;
		return;
	}
	if (toplevel->scene_tree->node.enabled && !shale_toplevel_hiding(toplevel)) {
		hide_entry(server, toplevel);
	} else {
		show_and_focus(server, toplevel);
	}
}

void shale_scratchpad_hide_all(struct shale_server *server, const char *profile) {
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		if (profile != NULL && profile[0] != '\0' &&
		    strcasecmp(entry->scratchpad_profile, profile) != 0) {
			continue;
		}
		hide_entry(server, entry);
	}
}

bool shale_scratchpad_hide_dialog(struct shale_toplevel *dialog) {
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &dialog->server->scratchpad.windows, scratchpad_link) {
		if (!is_shown(entry) && shale_toplevel_in_family_of(dialog, entry)) {
			hide_dialog(dialog, entry);
			/* Alone on its workspace the dialog had the focus already. */
			shale_window_hide_scratchpad(&dialog->server->model, entry->id);
			return true;
		}
	}
	return false;
}

void shale_scratchpad_show_family(struct shale_toplevel *dialog) {
	struct shale_toplevel *entry;
	wl_list_for_each(entry, &dialog->server->scratchpad.windows, scratchpad_link) {
		if (entry->id == dialog->hidden_with) {
			show_entry(dialog->server, entry);
			return;
		}
	}
}

void shale_scratchpad_take_out(struct shale_toplevel *toplevel, shale_id d) {
	struct shale_server *server = toplevel->server;
	shale_scratchpad_remove(toplevel);
	toplevel->scratchpad_by_toggle = false;
	shale_toplevel_set_visible(toplevel, true);
	shale_placement_open(server, d);
	shale_tree_insert_toplevel_on_subspace(server, toplevel, d);
	shale_foreign_toplevel_create(toplevel); /* it has none when it opened in there */
	shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_overview_request_rebuild(server);
}

/* It becomes a window of the focused subspace. */
static bool move_out(struct shale_server *server, struct shale_toplevel *toplevel, char *err,
		     size_t errlen) {
	shale_id d = shale_placement_open_blank(server, server->focused_monitor);
	if (d == 0) {
		snprintf(err, errlen, "focused workspace cannot accept scratchpad window");
		return false;
	}
	shale_scratchpad_take_out(toplevel, d);
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	return true;
}

static bool move_in(struct shale_server *server, const char *profile, char *err, size_t errlen) {
	struct shale_toplevel *toplevel = server->focused_toplevel;
	if (toplevel == NULL || shale_toplevel_subspace(toplevel) == 0) {
		snprintf(err, errlen, "no focused window to move");
		return false;
	}
	if (shale_toplevel_is_fullscreen(toplevel)) {
		shale_toplevel_set_fullscreen(toplevel, false);
	}
	if (shale_toplevel_is_maximized(toplevel)) {
		shale_toplevel_set_maximized(toplevel, false);
	}
	shale_tree_remove_toplevel(server, toplevel, true);
	if (profile == NULL || profile[0] == '\0') {
		profile = default_profile(toplevel);
	}
	char key[64];
	snprintf(key, sizeof(key), "%s", profile);
	unsigned int flags = toplevel->flags;
	add_entry(server, toplevel, key);
	toplevel->flags = flags; /* the rules applied again; the border stays */
	hide_entry(server, toplevel);
	server->scratchpad.last_shown = toplevel;
	shale_overview_request_rebuild(server);
	return true;
}

bool shale_scratchpad_move(struct shale_server *server, const char *profile, char *err,
			   size_t errlen) {
	struct shale_toplevel *front = find_front(server);
	return front != NULL ? move_out(server, front, err, errlen)
			     : move_in(server, profile, err, errlen);
}

void shale_scratchpad_cycle(struct shale_server *server) {
	if (wl_list_empty(&server->scratchpad.windows)) {
		return;
	}

	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	struct shale_toplevel *entry, *cur = NULL;
	wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
		if (shale_toplevel_surface(entry) == focused) {
			cur = entry;
			break;
		}
	}
	if (cur == NULL) {
		wl_list_for_each(entry, &server->scratchpad.windows, scratchpad_link) {
			if (entry->scene_tree->node.enabled) {
				cur = entry;
				break;
			}
		}
	}

	struct shale_toplevel *next;
	struct wl_list *next_link = server->scratchpad.windows.next;
	if (cur != NULL) {
		next_link = cur->scratchpad_link.next;
	}
	if (next_link == &server->scratchpad.windows) {
		next_link = next_link->next;
	}
	next = wl_container_of(next_link, next, scratchpad_link);

	show_and_focus(server, next);
}
