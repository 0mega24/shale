#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#include "shale.h"

enum shale_monitor_profile_action_kind {
	MON_PROFILE_POS,
	MON_PROFILE_MODE,
	MON_PROFILE_SCALE,
	MON_PROFILE_TRANSFORM,
	MON_PROFILE_ENABLED,
	MON_PROFILE_DESKTOPS,
	MON_PROFILE_NAME,
	MON_PROFILE_CONFIG,
};

struct shale_monitor_profile_action {
	enum shale_monitor_profile_action_kind kind;
	int x, y;
	int width, height;
	double refresh_hz;
	double scale;
	enum wl_output_transform transform;
	bool enabled;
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
				   const char *identity,
				   struct shale_ipoint pos) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_POS);
	a->x = pos.x;
	a->y = pos.y;
}

void shale_monitor_profile_add_mode(struct shale_server *server,
				    const char *identity,
				    struct shale_isize size,
				    double refresh_hz) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_MODE);
	a->width = size.width;
	a->height = size.height;
	a->refresh_hz = refresh_hz;
}

void shale_monitor_profile_add_scale(struct shale_server *server,
				     const char *identity, double scale) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_SCALE);
	a->scale = scale;
}

void shale_monitor_profile_add_transform(struct shale_server *server,
					 const char *identity,
					 enum wl_output_transform transform) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_TRANSFORM);
	a->transform = transform;
}

void shale_monitor_profile_add_enabled(struct shale_server *server,
				       const char *identity, bool enabled) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_ENABLED);
	a->enabled = enabled;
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

void shale_monitor_profile_add_name(const char *identity,
				    struct shale_server *server,
				    const char *name) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_NAME);
	snprintf(a->str, sizeof(a->str), "%s", name);
}

void shale_monitor_profile_add_config(struct shale_server *server,
				      const char *identity,
				      struct shale_config_kv kv) {
	struct shale_monitor_profile_action *a =
	    add_action(server, identity, MON_PROFILE_CONFIG);
	snprintf(a->key, sizeof(a->key), "%s", kv.key);
	snprintf(a->value, sizeof(a->value), "%s", kv.value);
}

bool shale_monitor_profile_output_config(struct shale_server *server,
					 struct shale_output *output,
					 struct shale_output_config *config) {
	memset(config, 0, sizeof(*config));
	char identity[128];
	shale_output_identity_string(output, identity, sizeof(identity));
	struct shale_monitor_profile *p;
	wl_list_for_each(p, &server->monitor_profiles, link) {
		if (strcmp(p->identity, identity) != 0) {
			continue;
		}
		struct shale_monitor_profile_action *a;
		wl_list_for_each(a, &p->actions, link) {
			switch (a->kind) {
			case MON_PROFILE_POS:
				config->has_position = true;
				config->x = a->x;
				config->y = a->y;
				break;
			case MON_PROFILE_MODE:
				config->has_mode = true;
				config->width = a->width;
				config->height = a->height;
				config->refresh_mhz =
				    (int)(a->refresh_hz * 1000);
				break;
			case MON_PROFILE_SCALE:
				config->has_scale = true;
				config->scale = a->scale;
				break;
			case MON_PROFILE_TRANSFORM:
				config->has_transform = true;
				config->transform = a->transform;
				break;
			case MON_PROFILE_ENABLED:
				config->has_enabled = true;
				config->enabled = a->enabled;
				break;
			default:
				break;
			}
		}
		return true;
	}
	return false;
}

static bool monitor_profile_apply(struct shale_server *server,
				  struct shale_output *output,
				  bool preserve_desktops,
				  bool apply_output_state, char *err,
				  size_t errlen) {
	if (output == NULL) {
		return true;
	}
	char identity[128];
	shale_output_identity_string(output, identity, sizeof(identity));

	struct shale_monitor_profile *p;
	wl_list_for_each(p, &server->monitor_profiles, link) {
		if (strcmp(p->identity, identity) == 0) {
			goto found;
		}
	}
	return true;

found:;
	struct shale_output_config config = {0};
	struct shale_monitor_profile_action *a;
	wl_list_for_each(a, &p->actions, link) {
		switch (a->kind) {
		case MON_PROFILE_POS:
			config.has_position = true;
			config.x = a->x;
			config.y = a->y;
			break;
		case MON_PROFILE_MODE:
			config.has_mode = true;
			config.width = a->width;
			config.height = a->height;
			config.refresh_mhz = (int)(a->refresh_hz * 1000);
			break;
		case MON_PROFILE_SCALE:
			config.has_scale = true;
			config.scale = a->scale;
			break;
		case MON_PROFILE_TRANSFORM:
			config.has_transform = true;
			config.transform = a->transform;
			break;
		case MON_PROFILE_ENABLED:
			config.has_enabled = true;
			config.enabled = a->enabled;
			break;
		default:
			break;
		}
	}
	if (apply_output_state &&
	    (config.has_position || config.has_mode || config.has_scale ||
	     config.has_transform || config.has_enabled) &&
	    !shale_output_configure(server, output, &config, err, errlen)) {
		return false;
	}
	if (!output->wlr_output->enabled || output->monitor == NULL) {
		return true;
	}
	struct shale_monitor *m = output->monitor;
	wl_list_for_each(a, &p->actions, link) {
		switch (a->kind) {
		case MON_PROFILE_DESKTOPS: {
			if (preserve_desktops) {
				break;
			}
			char desktop_err[256];
			if (!shale_monitor_reset_desktops(
				server, m, (const char (*)[64])a->names,
				a->name_count, desktop_err,
				sizeof(desktop_err))) {
				shale_log_error("monitor_profile: %s: %s",
						identity, desktop_err);
			}
			break;
		}
		case MON_PROFILE_NAME:
			snprintf(m->name, sizeof(m->name), "%.63s", a->str);
			break;
		case MON_PROFILE_CONFIG:
			shale_config_set_for_monitor_lua(
			    server, m,
			    (struct shale_config_kv){a->key, a->value});
			break;
		case MON_PROFILE_POS:
		case MON_PROFILE_MODE:
		case MON_PROFILE_SCALE:
		case MON_PROFILE_TRANSFORM:
		case MON_PROFILE_ENABLED:
			break;
		}
	}
	return true;
}

bool shale_monitor_profile_apply(struct shale_server *server,
				 struct shale_monitor *m, char *err,
				 size_t errlen) {
	return monitor_profile_apply(server, m != NULL ? m->output : NULL,
				     false, true, err, errlen);
}

bool shale_monitor_profile_apply_resume(struct shale_server *server,
					struct shale_monitor *m, char *err,
					size_t errlen) {
	/* Reapply KMS placement/mode and scoped settings, but do not rename,
	 * remove, or refocus entries in the preserved desktop ring. */
	return monitor_profile_apply(server, m != NULL ? m->output : NULL, true,
				     true, err, errlen);
}

bool shale_monitor_profile_apply_output(struct shale_server *server,
					struct shale_output *output,
					bool preserve_desktops, char *err,
					size_t errlen) {
	return monitor_profile_apply(server, output, preserve_desktops, true,
				     err, errlen);
}

void shale_monitor_profile_apply_logical(struct shale_server *server,
					 struct shale_output *output) {
	char err[1];
	monitor_profile_apply(server, output, false, false, err, sizeof(err));
}
