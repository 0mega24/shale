#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#include "shale.h"

enum shale_monitor_profile_action_kind {
	MON_PROFILE_POS,
	MON_PROFILE_MODE,
	MON_PROFILE_DESKTOPS,
	MON_PROFILE_NAME,
	MON_PROFILE_CONFIG,
};

struct shale_monitor_profile_action {
	enum shale_monitor_profile_action_kind kind;
	int x, y;
	int width, height;
	double refresh_hz;
	char names[32][64];
	int name_count;
	char str[128];
	char key[128];
	char value[256];
	struct wl_list link;
};

struct shale_monitor_profile {
	char identity[128];
	struct wl_list
	    actions; /* shale_monitor_profile_action.link, declaration order */
	struct wl_list link;
};

void shale_monitor_profile_store_init(struct shale_server *server) {
	wl_list_init(&server->monitor_profiles);
}

void shale_monitor_profile_store_clear(struct shale_server *server) {
	struct shale_monitor_profile *p, *ptmp;
	wl_list_for_each_safe(p, ptmp, &server->monitor_profiles, link) {
		struct shale_monitor_profile_action *a, *atmp;
		wl_list_for_each_safe(a, atmp, &p->actions, link) {
			wl_list_remove(&a->link);
			free(a);
		}
		wl_list_remove(&p->link);
		free(p);
	}
}

static struct shale_monitor_profile *find_or_create(struct shale_server *server,
						    const char *identity) {
	struct shale_monitor_profile *p;
	wl_list_for_each(p, &server->monitor_profiles, link) {
		if (strcmp(p->identity, identity) == 0) {
			return p;
		}
	}
	p = shale_xcalloc(1, sizeof(*p));
	snprintf(p->identity, sizeof(p->identity), "%s", identity);
	wl_list_init(&p->actions);
	wl_list_insert(server->monitor_profiles.prev, &p->link);
	return p;
}

static struct shale_monitor_profile_action *
add_action(struct shale_server *server, const char *identity,
	   enum shale_monitor_profile_action_kind kind) {
	struct shale_monitor_profile *p = find_or_create(server, identity);
	struct shale_monitor_profile_action *a = shale_xcalloc(1, sizeof(*a));
	a->kind = kind;
	wl_list_insert(p->actions.prev, &a->link);
	return a;
}

void shale_monitor_profile_add_pos(struct shale_server *server,
				   const char *identity, int x, int y) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_POS);
	a->x = x;
	a->y = y;
}

void shale_monitor_profile_add_mode(struct shale_server *server,
				    const char *identity, int width, int height,
				    double refresh_hz) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_MODE);
	a->width = width;
	a->height = height;
	a->refresh_hz = refresh_hz;
}

void shale_monitor_profile_add_desktops(struct shale_server *server,
					const char *identity,
					const char names[][64],
					int name_count) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_DESKTOPS);
	if (name_count > 32) {
		name_count = 32;
	}
	a->name_count = name_count;
	for (int i = 0; i < name_count; i++) {
		snprintf(a->names[i], sizeof(a->names[i]), "%s", names[i]);
	}
}

void shale_monitor_profile_add_name(struct shale_server *server,
				    const char *identity, const char *name) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_NAME);
	snprintf(a->str, sizeof(a->str), "%s", name);
}

void shale_monitor_profile_add_config(struct shale_server *server,
				      const char *identity, const char *key,
				      const char *value) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_CONFIG);
	snprintf(a->key, sizeof(a->key), "%s", key);
	snprintf(a->value, sizeof(a->value), "%s", value);
}

static void monitor_profile_apply(struct shale_server *server,
				  struct shale_monitor *m,
				  bool preserve_desktops) {
	if (m == NULL || m->output == NULL) {
		return;
	}
	char identity[128];
	shale_monitor_identity_string(m, identity, sizeof(identity));

	struct shale_monitor_profile *p;
	wl_list_for_each(p, &server->monitor_profiles, link) {
		if (strcmp(p->identity, identity) == 0) {
			goto found;
		}
	}
	return;

found:;
	struct shale_monitor_profile_action *a;
	wl_list_for_each(a, &p->actions, link) {
		switch (a->kind) {
		case MON_PROFILE_POS:
			wlr_output_layout_add(server->output_layout,
					      m->output->wlr_output, a->x,
					      a->y);
			shale_output_update_monitor_rect(server, m->output);
			break;
		case MON_PROFILE_MODE: {
			struct wlr_output_state state;
			wlr_output_state_init(&state);
			wlr_output_state_set_custom_mode(
			    &state, a->width, a->height,
			    (int)(a->refresh_hz * 1000));
			wlr_output_commit_state(m->output->wlr_output, &state);
			wlr_output_state_finish(&state);
			shale_output_update_monitor_rect(server, m->output);
			break;
		}
		case MON_PROFILE_DESKTOPS: {
			if (preserve_desktops) {
				break;
			}
			char err[256];
			if (!shale_monitor_reset_desktops(
				server, m, (const char (*)[64])a->names,
				a->name_count, err, sizeof(err))) {
				shale_log_error("monitor_profile: %s: %s",
						identity, err);
			}
			break;
		}
		case MON_PROFILE_NAME:
			snprintf(m->name, sizeof(m->name), "%.63s", a->str);
			break;
		case MON_PROFILE_CONFIG:
			shale_config_set_for_monitor_lua(server, m, a->key,
							 a->value);
			break;
		}
	}
}

void shale_monitor_profile_apply(struct shale_server *server,
				 struct shale_monitor *m) {
	monitor_profile_apply(server, m, false);
}

void shale_monitor_profile_apply_resume(struct shale_server *server,
					struct shale_monitor *m) {
	/* Reapply KMS placement/mode and scoped settings, but do not rename,
	 * remove, or refocus entries in the preserved desktop ring. */
	monitor_profile_apply(server, m, true);
}
