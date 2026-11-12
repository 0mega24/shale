#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include "shale.h"

struct shale_scratchpad_pending {
	char profile[64];
	uint32_t spawned_ms;
	struct wl_list link;
};

#define SCRATCHPAD_PENDING_TIMEOUT_MS 10000

static void show_and_focus(struct shale_server *server,
			   struct shale_toplevel *toplevel);

static void purge_stale_pending(struct shale_server *server) {
	struct shale_scratchpad_pending *p, *tmp;
	wl_list_for_each_safe(p, tmp, &server->scratchpad.pending, link) {
		if (shale_now_msec() - p->spawned_ms >
		    SCRATCHPAD_PENDING_TIMEOUT_MS) {
			wl_list_remove(&p->link);
			free(p);
		}
	}
}

static struct shale_scratchpad_pending *
find_pending_by_profile(struct shale_server *server, const char *profile) {
	const char *key = "";
	if (profile != NULL) {
		key = profile;
	}
	purge_stale_pending(server);
	struct shale_scratchpad_pending *p;
	/* The list unlink in the loop body is invisible to the analyzer. */
	/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
	wl_list_for_each(p, &server->scratchpad.pending, link) {
		if (strcmp(p->profile, key) == 0) {
			/* The list unlink in the loop body is invisible to the
			 * analyzer. */
			/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
			return p;
		}
	}
	return NULL;
}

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
	double width_ratio = shale_config_get_double_for_desktop(
	    server, d, "scratch.width_ratio", 0.5);
	double height_ratio = shale_config_get_double_for_desktop(
	    server, d, "scratch.height_ratio", 0.5);
	int w = (int)(box.width * width_ratio);
	int h = (int)(box.height * height_ratio);
	int x = box.x + (box.width - w) / 2;
	int y = box.y + (box.height - h) / 2;
	return (struct wlr_box){x, y, w, h};
}

static void position_entry(struct shale_server *server,
			   struct shale_toplevel *toplevel, bool focused) {
	struct wlr_box box = scratchpad_box(server);
	toplevel->scratchpad_box = box;
	int bw = shale_config_get_int_for_desktop(
	    server, shale_focused_desktop(server), "border_width", 2);
	int client_w = 1;
	if (box.width > bw * 2) {
		client_w = box.width - bw * 2;
	}
	int client_h = 1;
	if (box.height > bw * 2) {
		client_h = box.height - bw * 2;
	}
	wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x + bw,
				    box.y + bw);
	shale_toplevel_set_size(toplevel, client_w, client_h);
	shale_border_update_box(toplevel, box, focused, false, false);
	shale_effects_apply_toplevel(toplevel);
}

static void disable_entry_scene(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_set_enabled(&toplevel->border[i]->node,
						   false);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_set_enabled(
			    &toplevel->border_corner[i]->node, false);
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static bool entry_hiding(struct shale_toplevel *toplevel) {
	return toplevel->anim.active &&
	       toplevel->anim.on_complete == disable_entry_scene;
}

static void set_entry_visible(struct shale_toplevel *toplevel, bool visible) {
	if (visible) {
		bool entering = !toplevel->scene_tree->node.enabled ||
				entry_hiding(toplevel);
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		for (int i = 0; i < 4; i++) {
			if (toplevel->border[i] != NULL) {
				wlr_scene_node_set_enabled(
				    &toplevel->border[i]->node, true);
			}
			if (toplevel->border_corner[i] != NULL) {
				wlr_scene_node_set_enabled(
				    &toplevel->border_corner[i]->node, true);
			}
		}
		shale_effects_apply_toplevel(toplevel);
		if (entering) {
			shale_toplevel_start_show_animation(toplevel);
		}
		return;
	}
	/* Hiding twice would restart the fade from full opacity. */
	if (!toplevel->scene_tree->node.enabled || entry_hiding(toplevel)) {
		return;
	}
	shale_toplevel_start_hide_animation(toplevel, disable_entry_scene,
					    NULL);
}

static void hide_entry(struct shale_server *server,
		       struct shale_toplevel *toplevel) {
	shale_focus_fallback(server, toplevel);
	set_entry_visible(toplevel, false);
}

static const char *default_profile(struct shale_toplevel *toplevel) {
	if (toplevel->scratchpad_profile[0] != '\0') {
		return toplevel->scratchpad_profile;
	}
	const char *app_id = shale_toplevel_app_id(toplevel);
	return app_id != NULL ? app_id : "";
}

static void add_entry(struct shale_server *server,
		      struct shale_toplevel *toplevel, const char *profile) {
	struct shale_scratchpad_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;
	snprintf(entry->profile, sizeof(entry->profile), "%s", profile);
	snprintf(toplevel->scratchpad_profile,
		 sizeof(toplevel->scratchpad_profile), "%s", profile);
	toplevel->scratchpad_entry = entry;

	wl_list_insert(&server->scratchpad.entries, &entry->link);
	position_entry(server, toplevel, false);
	shale_toplevel_apply_rule_effects(toplevel);
}

void shale_scratchpad_add(struct shale_server *server,
			  struct shale_toplevel *toplevel) {
	char pending_profile[64] = "";
	const char *profile = default_profile(toplevel);
	bool requested = pop_oldest_pending(server, pending_profile,
					    sizeof(pending_profile));
	if (requested) {
		profile = pending_profile;
	}
	/* A newly mapped scratchpad has never been shown. Hiding it with a
	 * fade exposes its initial client geometry for the duration of the
	 * fade. */
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	add_entry(server, toplevel, profile);
	if (requested) {
		show_and_focus(server, toplevel);
	} else {
		disable_entry_scene(toplevel, NULL);
	}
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

static struct shale_scratchpad_entry *
find_for_profile(struct shale_server *server, const char *profile) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (profile == NULL || profile[0] == '\0' ||
		    strcasecmp(entry->profile, profile) == 0) {
			return entry;
		}
	}
	return NULL;
}

static void hide_all_except(struct shale_server *server,
			    struct shale_toplevel *except) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (entry->toplevel != except &&
		    entry->toplevel->scene_tree->node.enabled) {
			set_entry_visible(entry->toplevel, false);
		}
	}
}

void shale_scratchpad_blur(struct shale_server *server,
			   struct wlr_surface *prev_surface,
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
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (shale_toplevel_surface(entry->toplevel) == prev_surface &&
		    entry->toplevel->scene_tree->node.enabled) {
			set_entry_visible(entry->toplevel, false);
			return;
		}
	}
}

static void show_and_focus(struct shale_server *server,
			   struct shale_toplevel *toplevel) {
	hide_all_except(server, toplevel);
	/* Resolve the target before the show animation captures its box. */
	position_entry(server, toplevel, true);
	set_entry_visible(toplevel, true);
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	server->scratchpad.last_shown = toplevel;
}

static bool is_focused_visible_scratch(struct shale_server *server,
				       struct shale_scratchpad_entry *entry) {
	struct wlr_surface *focused =
	    server->seat->keyboard_state.focused_surface;
	return shale_toplevel_surface(entry->toplevel) == focused &&
	       entry->toplevel->scene_tree->node.enabled;
}

void shale_scratchpad_toggle(struct shale_server *server, const char *profile) {
	const char *effective_profile = profile;
	if (effective_profile == NULL) {
		const char *def =
		    shale_config_get(server, "scratchpad.default");
		if (def != NULL && def[0] != '\0') {
			effective_profile = def;
		}
	}

	if (profile == NULL) {
		struct shale_scratchpad_entry *focused_entry;
		wl_list_for_each(focused_entry, &server->scratchpad.entries,
				 link) {
			if (is_focused_visible_scratch(server, focused_entry)) {
				hide_entry(server, focused_entry->toplevel);
				return;
			}
		}
	}

	struct shale_scratchpad_entry *entry =
	    find_for_profile(server, effective_profile);
	if (entry != NULL) {
		if (profile != NULL &&
		    is_focused_visible_scratch(server, entry)) {
			hide_entry(server, entry->toplevel);
			return;
		}
		show_and_focus(server, entry->toplevel);
		return;
	}

	/* A promoted window still answers its profile: focus it in the tree
	 * rather than spawning a second instance. */
	if (effective_profile != NULL && effective_profile[0] != '\0') {
		struct shale_toplevel *top;
		wl_list_for_each(top, &server->capture_toplevels,
				 capture_link) {
			if (top->node != NULL &&
			    strcasecmp(top->scratchpad_profile,
				       effective_profile) == 0 &&
			    shale_toplevel_activate_visible(top)) {
				return;
			}
		}
	}

	if (find_pending_by_profile(server, effective_profile) != NULL) {
		return;
	}

	const char *cmd;
	char key[128];
	if (effective_profile != NULL && effective_profile[0] != '\0') {
		snprintf(key, sizeof(key), "scratchpad.profile_%s",
			 effective_profile);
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
		struct shale_scratchpad_pending *pend =
		    shale_xcalloc(1, sizeof(*pend));
		const char *profile_key = "";
		if (effective_profile != NULL) {
			profile_key = effective_profile;
		}
		snprintf(pend->profile, sizeof(pend->profile), "%s",
			 profile_key);
		pend->spawned_ms = shale_now_msec();
		/* tail-insert: pop_oldest_pending() reads from the head (FIFO).
		 */
		wl_list_insert(server->scratchpad.pending.prev, &pend->link);
	}
}

void shale_scratchpad_list_profiles(struct shale_server *server, char *out,
				    size_t out_len) {
	out[0] = '\0';
	const char prefix[] = "scratchpad.profile_";
	const size_t prefix_len = sizeof(prefix) - 1;
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (strncmp(e->key, prefix, prefix_len) == 0) {
			size_t len = strlen(out);
			if (len >= out_len) {
				break;
			}
			snprintf(out + len, out_len - len, "%s=%s\n",
				 e->key + prefix_len, e->value);
		}
	}
}

void shale_scratchpad_toggle_last(struct shale_server *server) {
	struct shale_toplevel *toplevel = server->scratchpad.last_shown;
	if (toplevel == NULL || toplevel->scratchpad_entry == NULL) {
		server->scratchpad.last_shown = NULL;
		return;
	}
	if (toplevel->scene_tree->node.enabled && !entry_hiding(toplevel)) {
		hide_entry(server, toplevel);
	} else {
		show_and_focus(server, toplevel);
	}
}

void shale_scratchpad_hide_all(struct shale_server *server,
			       const char *profile) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (profile != NULL && profile[0] != '\0' &&
		    strcasecmp(entry->profile, profile) != 0) {
			continue;
		}
		hide_entry(server, entry->toplevel);
	}
}

void shale_scratchpad_hide_focused(struct shale_server *server) {
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (is_focused_visible_scratch(server, entry)) {
			hide_entry(server, entry->toplevel);
			return;
		}
	}
}

static bool entry_visible(struct shale_scratchpad_entry *entry) {
	return entry->toplevel->scene_tree->node.enabled &&
	       !entry_hiding(entry->toplevel);
}

static struct shale_scratchpad_entry *
find_promote_target(struct shale_server *server, const char *profile, bool last,
		    char *err, size_t errlen) {
	if (last) {
		struct shale_toplevel *toplevel = server->scratchpad.last_shown;
		if (toplevel == NULL || toplevel->scratchpad_entry == NULL) {
			snprintf(err, errlen,
				 "no last scratchpad window to promote");
			return NULL;
		}
		if (!entry_visible(toplevel->scratchpad_entry)) {
			snprintf(err, errlen,
				 "last scratchpad window is hidden");
			return NULL;
		}
		return toplevel->scratchpad_entry;
	}

	struct shale_scratchpad_entry *entry;
	if (profile != NULL && profile[0] != '\0') {
		wl_list_for_each(entry, &server->scratchpad.entries, link) {
			if (strcasecmp(entry->profile, profile) == 0 &&
			    entry_visible(entry)) {
				return entry;
			}
		}
		snprintf(err, errlen,
			 "no visible scratchpad window for profile '%s'",
			 profile);
		return NULL;
	}

	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		if (is_focused_visible_scratch(server, entry)) {
			return entry;
		}
	}
	snprintf(err, errlen,
		 "focused window is not a visible scratchpad window");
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
		snprintf(err, errlen,
			 "focused workspace cannot accept scratchpad window");
		return false;
	}
	toplevel->node->flags |= NODE_FLAG_LOCKED;
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	shale_border_update(toplevel, true);
	shale_overview_request_rebuild(server);
	return true;
}

bool shale_scratchpad_demote(struct shale_server *server, const char *profile,
			     char *err, size_t errlen) {
	struct shale_toplevel *toplevel = server->focused_toplevel;
	if (toplevel == NULL || toplevel->node == NULL) {
		snprintf(err, errlen, "no focused managed window to demote");
		return false;
	}
	if (toplevel->node->state == NODE_FULLSCREEN) {
		shale_toplevel_set_fullscreen(toplevel, false);
	}
	if (toplevel->maximized) {
		shale_toplevel_set_maximized(toplevel, false);
	}
	if (toplevel->floating_entry != NULL) {
		shale_tree_remove_floating_toplevel(server, toplevel);
	} else {
		shale_tree_remove_toplevel(server, toplevel);
	}
	if (profile == NULL || profile[0] == '\0') {
		profile = default_profile(toplevel);
	}
	char key[64];
	snprintf(key, sizeof(key), "%s", profile);
	add_entry(server, toplevel, key);
	hide_entry(server, toplevel);
	server->scratchpad.last_shown = toplevel;
	shale_overview_request_rebuild(server);
	return true;
}

bool shale_scratchpad_move(struct shale_server *server, const char *profile,
			   char *err, size_t errlen) {
	struct shale_toplevel *focused = server->focused_toplevel;
	if (focused != NULL && focused->scratchpad_entry != NULL &&
	    entry_visible(focused->scratchpad_entry)) {
		return shale_scratchpad_promote(server, NULL, false, err,
						errlen);
	}
	return shale_scratchpad_demote(server, profile, err, errlen);
}

void shale_scratchpad_cycle(struct shale_server *server) {
	if (wl_list_empty(&server->scratchpad.entries)) {
		return;
	}

	struct wlr_surface *focused =
	    server->seat->keyboard_state.focused_surface;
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
	struct wl_list *next_link = server->scratchpad.entries.next;
	if (cur != NULL) {
		next_link = cur->link.next;
	}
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
			wlr_scene_node_raise_to_top(
			    &entry->toplevel->scene_tree->node);
			shale_log_debug(
			    "scratchpad: reasserted visible entry on top");
			return;
		}
	}
}
