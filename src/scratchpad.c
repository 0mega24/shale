#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include "shale.h"

/*
 * A scratchpad profile spawn (toggle() with no existing entry for that
 * profile) takes a moment before the client's first map -- until then,
 * find_for_profile() has nothing to find. Without tracking that a spawn is
 * already in flight, every toggle press in that window (a slightly slow-
 * starting terminal, or two presses close together) forks ANOTHER
 * instance of the same profile instead of waiting for the first one,
 * which is what a held/repeated bind visibly shows as a flicker of
 * terminals opening rather than one toggling.
 *
 * shale_scratchpad_add() also resolves the oldest pending entry (FIFO,
 * not PID-matched: shale_spawn_command()'s fork() runs "sh -c CMD", and a
 * profile's spawn command is typically "setsid alacritty ..." --  setsid
 * always forks again to become a session leader, so the PID shale_spawn_
 * command() returns is sh's, never the actual client's; there is no
 * reliable PID to match against) onto the newly-mapped window, and that
 * resolved PROFILE NAME -- not the client's own app_id/class, which only
 * accidentally matches the profile name for a spawn command whose --class
 * happens to equal the profile -- becomes entry->profile. This fixes
 * find_for_profile() for any profile whose spawn command's app_id/class
 * differs from the profile name, not just the double-spawn race. FIFO
 * matching can mis-assign if two different profiles are toggled within
 * the same map-delay window, but that's a narrow edge case next to
 * "named-profile toggle never worked at all" and "toggle flickers a new
 * terminal every press".
 */
struct shale_scratchpad_pending {
	char profile[64];
	uint32_t spawned_ms;
	struct wl_list link;
};

#define SCRATCHPAD_PENDING_TIMEOUT_MS 10000

static void purge_stale_pending(struct shale_server *server) {
	struct shale_scratchpad_pending *p, *tmp;
	wl_list_for_each_safe(p, tmp, &server->scratchpad.pending, link) {
		if (shale_now_msec() - p->spawned_ms > SCRATCHPAD_PENDING_TIMEOUT_MS) {
			/* self-heal: the spawned process never mapped (crashed,
			 * missing binary, etc) -- stop blocking future toggles for
			 * this profile. */
			wl_list_remove(&p->link);
			free(p);
		}
	}
}

static struct shale_scratchpad_pending *find_pending_by_profile(
		struct shale_server *server, const char *profile) {
	const char *key = profile != NULL ? profile : "";
	purge_stale_pending(server);
	struct shale_scratchpad_pending *p;
	wl_list_for_each(p, &server->scratchpad.pending, link) {
		if (strcmp(p->profile, key) == 0) {
			return p;
		}
	}
	return NULL;
}

/* Oldest-first: server->scratchpad.pending is a FIFO (new entries inserted
 * at the tail in shale_scratchpad_toggle()), so .next is the oldest. */
static bool pop_oldest_pending(struct shale_server *server, char *out_profile,
		size_t out_profile_len) {
	purge_stale_pending(server);
	if (wl_list_empty(&server->scratchpad.pending)) {
		return false;
	}
	struct shale_scratchpad_pending *p =
		wl_container_of(server->scratchpad.pending.next, p, link);
	snprintf(out_profile, out_profile_len, "%s", p->profile);
	wl_list_remove(&p->link);
	free(p);
	return true;
}

void shale_scratchpad_init(struct shale_server *server) {
	wl_list_init(&server->scratchpad.entries);
	wl_list_init(&server->scratchpad.pending);
	server->scratchpad.last_shown = NULL;
}

static struct wlr_box scratchpad_box(struct shale_server *server) {
	struct shale_desktop *d = shale_focused_desktop(server);
	struct wlr_box box = shale_desktop_layout_rect(d);
	double width_ratio = shale_config_get_double_for_desktop(server, d, "scratch.width_ratio", 0.5);
	double height_ratio = shale_config_get_double_for_desktop(server, d, "scratch.height_ratio", 0.5);
	int w = box.width * width_ratio;
	int h = box.height * height_ratio;
	int x = box.x + (box.width - w) / 2;
	int y = box.y + (box.height - h) / 2;
	return (struct wlr_box){x, y, w, h};
}

static void position_entry(struct shale_server *server, struct shale_toplevel *toplevel,
		bool focused) {
	struct wlr_box box = scratchpad_box(server);
	toplevel->scratchpad_box = box;
	int bw = shale_config_get_int_for_desktop(server, shale_focused_desktop(server), "border_width", 2);
	int client_w = box.width > bw * 2 ? box.width - bw * 2 : 1;
	int client_h = box.height > bw * 2 ? box.height - bw * 2 : 1;
	wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x + bw, box.y + bw);
	shale_toplevel_set_size(toplevel, client_w, client_h);
	shale_border_update_box(toplevel, box, focused, false, false);
	shale_effects_apply_toplevel(toplevel);
}

static void disable_entry_scene(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_set_enabled(&toplevel->border[i]->node, false);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_set_enabled(&toplevel->border_corner[i]->node, false);
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static void set_entry_visible(struct shale_toplevel *toplevel, bool visible) {
	if (visible) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		for (int i = 0; i < 4; i++) {
			if (toplevel->border[i] != NULL) {
				wlr_scene_node_set_enabled(&toplevel->border[i]->node, true);
			}
			if (toplevel->border_corner[i] != NULL) {
				wlr_scene_node_set_enabled(&toplevel->border_corner[i]->node, true);
			}
		}
		shale_effects_apply_toplevel(toplevel);
		shale_toplevel_start_show_animation(toplevel);
		return;
	}
	/* Fades out (per the resolved hide profile) before actually disabling
	 * the scene node; if no hide animation is configured, disable_entry_scene
	 * runs synchronously. */
	shale_toplevel_start_hide_animation(toplevel, disable_entry_scene, NULL);
}

void shale_scratchpad_add(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_scratchpad_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;

	char pending_profile[64] = "";
	if (pop_oldest_pending(server, pending_profile, sizeof(pending_profile))) {
		/* mapped as the direct result of a toggle() spawn -- use the
		 * profile name that spawn was for, not the client's own app_id. */
		snprintf(entry->profile, sizeof(entry->profile), "%s", pending_profile);
	} else {
		/* not toggle-spawned (a state=scratch rule matched an externally-
		 * launched or manually-run client) -- fall back to app_id as the
		 * profile key, same as before. */
		const char *app_id = shale_toplevel_app_id(toplevel);
		snprintf(entry->profile, sizeof(entry->profile), "%s", app_id != NULL ? app_id : "");
	}
	toplevel->scratchpad_entry = entry;

	wl_list_insert(&server->scratchpad.entries, &entry->link);
	position_entry(server, toplevel, false);
	shale_toplevel_apply_rule_effects(toplevel);
	set_entry_visible(toplevel, false);
}

void shale_scratchpad_remove(struct shale_toplevel *toplevel) {
	struct shale_scratchpad_entry *entry = toplevel->scratchpad_entry;
	if (entry == NULL) {
		return;
	}
	if (toplevel->server->scratchpad.last_shown == toplevel) {
		toplevel->server->scratchpad.last_shown = NULL;
	}
	wl_list_remove(&entry->link);
	free(entry);
	toplevel->scratchpad_entry = NULL;
}

static struct shale_scratchpad_entry *find_for_profile(struct shale_server *server,
		const char *profile) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (profile == NULL || profile[0] == '\0' || strcmp(entry->profile, profile) == 0) {
			return entry;
		}
	}
	return NULL;
}

static void hide_all_except(struct shale_server *server, struct shale_toplevel *except) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (entry->toplevel != except && entry->toplevel->scene_tree->node.enabled) {
			set_entry_visible(entry->toplevel, false);
		}
	}
}

void shale_scratchpad_blur(struct shale_server *server,
		struct wlr_surface *prev_surface, struct wlr_surface *next_surface) {
	if (prev_surface == NULL) {
		return;
	}
	struct wlr_surface *next_root = next_surface != NULL ?
		wlr_surface_get_root_surface(next_surface) : NULL;
	if (prev_surface == next_surface || prev_surface == next_root) {
		return;
	}
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (shale_toplevel_surface(entry->toplevel) == prev_surface &&
				entry->toplevel->scene_tree->node.enabled) {
			set_entry_visible(entry->toplevel, false);
			return;
		}
	}
}

static void show_and_focus(struct shale_server *server, struct shale_toplevel *toplevel) {
	hide_all_except(server, toplevel);
	set_entry_visible(toplevel, true);
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	position_entry(server, toplevel, true);
	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_raise_to_top(&toplevel->border[i]->node);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_raise_to_top(&toplevel->border_corner[i]->node);
		}
	}
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	server->scratchpad.last_shown = toplevel;
}

static bool is_focused_visible_scratch(struct shale_server *server,
		struct shale_scratchpad_entry *entry) {
	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	return shale_toplevel_surface(entry->toplevel) == focused &&
		entry->toplevel->scene_tree->node.enabled;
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
		/* bare `scratchpad toggle` (no profile): hide whichever scratch
		 * window currently has focus, regardless of its profile. */
		struct shale_scratchpad_entry *focused_entry;
		wl_list_for_each(focused_entry, &server->scratchpad.entries, link) {
			if (is_focused_visible_scratch(server, focused_entry)) {
				set_entry_visible(focused_entry->toplevel, false);
				return;
			}
		}
	}

	struct shale_scratchpad_entry *entry = find_for_profile(server, effective_profile);
	if (entry != NULL) {
		if (profile != NULL && is_focused_visible_scratch(server, entry)) {
			/* a NAMED profile toggles itself off too -- previously only
			 * the bare-toggle branch above ever hid anything, so a
			 * second press on a named-profile bind just refocused an
			 * already-visible window instead of hiding it. */
			set_entry_visible(entry->toplevel, false);
			return;
		}
		show_and_focus(server, entry->toplevel);
		return;
	}

	if (find_pending_by_profile(server, effective_profile) != NULL) {
		/* a spawn for this profile is already in flight, awaiting its
		 * first map -- don't fork a second one. Without this, pressing
		 * (or holding, via bind repeat) a scratchpad toggle bind before
		 * the first spawn has mapped forks a new client every press,
		 * which is what shows up on screen as terminals flickering open
		 * instead of one window toggling. */
		return;
	}

	const char *cmd;
	char key[128];
	if (effective_profile != NULL && effective_profile[0] != '\0') {
		snprintf(key, sizeof(key), "scratchpad.profile_%s", effective_profile);
		cmd = shale_config_get(server, key);
		if (cmd == NULL || cmd[0] == '\0') {
			return;
		}
	} else {
		cmd = shale_config_get(server, "scratchpad.spawn_command");
		if (cmd == NULL || cmd[0] == '\0') {
			return;
		}
	}

	pid_t pid = shale_spawn_command(server, cmd);
	if (pid > 0) {
		struct shale_scratchpad_pending *pend = shale_xcalloc(1, sizeof(*pend));
		snprintf(pend->profile, sizeof(pend->profile), "%s",
			effective_profile != NULL ? effective_profile : "");
		pend->spawned_ms = shale_now_msec();
		/* tail-insert: pop_oldest_pending() reads from the head (FIFO). */
		wl_list_insert(server->scratchpad.pending.prev, &pend->link);
	}
}

void shale_scratchpad_list_profiles(struct shale_server *server, char *out, size_t out_len) {
	out[0] = '\0';
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (strncmp(e->key, "scratchpad.profile_", 20) == 0) {
			size_t len = strlen(out);
			if (len >= out_len) {
				break;
			}
			snprintf(out + len, out_len - len, "%s=%s\n", e->key + 20, e->value);
		}
	}
}

void shale_scratchpad_toggle_last(struct shale_server *server) {
	struct shale_toplevel *toplevel = server->scratchpad.last_shown;
	if (toplevel == NULL || toplevel->scratchpad_entry == NULL) {
		server->scratchpad.last_shown = NULL;
		return;
	}
	if (toplevel->scene_tree->node.enabled) {
		set_entry_visible(toplevel, false);
	} else {
		show_and_focus(server, toplevel);
	}
}

void shale_scratchpad_hide_all(struct shale_server *server, const char *profile) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (profile != NULL && profile[0] != '\0' && strcmp(entry->profile, profile) != 0) {
			continue;
		}
		set_entry_visible(entry->toplevel, false);
	}
}

void shale_scratchpad_hide_focused(struct shale_server *server) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (is_focused_visible_scratch(server, entry)) {
			set_entry_visible(entry->toplevel, false);
			return;
		}
	}
}

static bool entry_visible(struct shale_scratchpad_entry *entry) {
	return entry->toplevel->scene_tree->node.enabled;
}

static struct shale_scratchpad_entry *find_promote_target(struct shale_server *server,
		const char *profile, bool last, char *err, size_t errlen) {
	if (last) {
		struct shale_toplevel *toplevel = server->scratchpad.last_shown;
		if (toplevel == NULL || toplevel->scratchpad_entry == NULL) {
			snprintf(err, errlen, "no last scratchpad window to promote");
			return NULL;
		}
		if (!entry_visible(toplevel->scratchpad_entry)) {
			snprintf(err, errlen, "last scratchpad window is hidden");
			return NULL;
		}
		return toplevel->scratchpad_entry;
	}

	struct shale_scratchpad_entry *entry;
	if (profile != NULL && profile[0] != '\0') {
		wl_list_for_each(entry, &server->scratchpad.entries, link) {
			if (strcmp(entry->profile, profile) == 0 && entry_visible(entry)) {
				return entry;
			}
		}
		snprintf(err, errlen, "no visible scratchpad window for profile '%s'", profile);
		return NULL;
	}

	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (is_focused_visible_scratch(server, entry)) {
			return entry;
		}
	}
	snprintf(err, errlen, "focused window is not a visible scratchpad window");
	return NULL;
}

bool shale_scratchpad_promote(struct shale_server *server, const char *profile,
		bool last, char *err, size_t errlen) {
	struct shale_scratchpad_entry *entry =
		find_promote_target(server, profile, last, err, errlen);
	if (entry == NULL) {
		return false;
	}

	struct shale_toplevel *toplevel = entry->toplevel;
	shale_scratchpad_remove(toplevel);
	set_entry_visible(toplevel, true);
	shale_tree_insert_toplevel(server, toplevel);
	if (toplevel->node == NULL) {
		snprintf(err, errlen, "focused workspace cannot accept scratchpad window");
		return false;
	}
	toplevel->node->flags |= NODE_FLAG_LOCKED;
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	shale_border_update(toplevel, true);
	return true;
}

void shale_scratchpad_cycle(struct shale_server *server) {
	if (wl_list_empty(&server->scratchpad.entries)) {
		return;
	}

	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	struct shale_scratchpad_entry *entry, *cur = NULL;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (shale_toplevel_surface(entry->toplevel) == focused) {
			cur = entry;
			break;
		}
	}
	if (cur == NULL) {
		wl_list_for_each(entry, &server->scratchpad.entries, link) {
			if (entry->toplevel->scene_tree->node.enabled) {
				cur = entry;
				break;
			}
		}
	}

	struct shale_scratchpad_entry *next;
	struct wl_list *next_link = (cur != NULL) ? cur->link.next : server->scratchpad.entries.next;
	if (next_link == &server->scratchpad.entries) {
		next_link = next_link->next;
	}
	next = wl_container_of(next_link, next, link);

	show_and_focus(server, next->toplevel);
}

void shale_scratchpad_keep_on_top(struct shale_server *server) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (entry->toplevel->scene_tree->node.enabled) {
			wlr_scene_node_raise_to_top(&entry->toplevel->scene_tree->node);
			shale_log_debug("scratchpad: reasserted visible entry on top");
			return;
		}
	}
}
