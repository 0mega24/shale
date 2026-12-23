// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#include "shale.h"

struct shale_monitor_profile_action {
	struct shale_monitor_profile_value v;
	struct wl_list link;
};

struct shale_monitor_profile {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	struct wl_list actions; /* shale_monitor_profile_action.link, declaration order */
	struct wl_list link;
};

/* The desktop list that an output got last. It outlives the monitor, which an unplug frees. */
struct applied_desktops {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	struct shale_monitor_profile_value v;
	struct wl_list link;
};

void shale_monitor_profile_store_init(struct shale_server *server) {
	wl_list_init(&server->monitor_profiles);
	wl_list_init(&server->applied_desktops);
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

static struct shale_monitor_profile *find_profile(struct shale_server *server,
						  const char *identity) {
	struct shale_monitor_profile *p;
	wl_list_for_each(p, &server->monitor_profiles, link) {
		if (strcmp(p->identity, identity) == 0) {
			return p;
		}
	}
	return NULL;
}

static struct shale_monitor_profile *find_output_profile(struct shale_server *server,
							 struct shale_output *output) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	return find_profile(server, identity);
}

static struct shale_monitor_profile *find_or_create(struct shale_server *server,
						    const char *identity) {
	struct shale_monitor_profile *p = find_profile(server, identity);
	if (p == NULL) {
		p = shale_xcalloc(1, sizeof(*p));
		snprintf(p->identity, sizeof(p->identity), "%s", identity);
		wl_list_init(&p->actions);
		wl_list_insert(server->monitor_profiles.prev, &p->link);
	}
	return p;
}

void shale_monitor_profile_add(struct shale_server *server, const char *identity,
			       const struct shale_monitor_profile_value *value) {
	struct shale_monitor_profile *p = find_or_create(server, identity);
	struct shale_monitor_profile_action *a = shale_xcalloc(1, sizeof(*a));
	a->v = *value;
	wl_list_insert(p->actions.prev, &a->link);
}

const struct shale_monitor_profile_value *
shale_monitor_profile_find(struct shale_server *server, const char *identity,
			   const struct shale_monitor_profile_value *want) {
	const struct shale_monitor_profile_value *found = NULL;
	struct shale_monitor_profile *p = find_profile(server, identity);
	if (p == NULL) {
		return NULL;
	}
	struct shale_monitor_profile_action *a;
	wl_list_for_each(a, &p->actions, link) {
		if (a->v.field == want->field && strcmp(a->v.key, want->key) == 0) {
			found = &a->v; /* the last one wins */
		}
	}
	return found;
}

bool shale_monitor_profile_value_same(const struct shale_monitor_profile_value *a,
				      const struct shale_monitor_profile_value *b) {
	bool same = a->field == b->field && a->x == b->x && a->y == b->y && a->width == b->width &&
		    a->height == b->height && a->refresh_mhz == b->refresh_mhz &&
		    a->scale == b->scale && a->transform == b->transform &&
		    a->enabled == b->enabled && a->name_count == b->name_count &&
		    strcmp(a->str, b->str) == 0 && strcmp(a->key, b->key) == 0 &&
		    strcmp(a->value, b->value) == 0;
	for (int i = 0; same && i < a->name_count; i++) {
		same = strcmp(a->names[i], b->names[i]) == 0;
	}
	return same;
}

bool shale_monitor_profile_value_config(const struct shale_monitor_profile_value *v,
					struct shale_output_config *config) {
	switch (v->field) {
	case MON_PROFILE_POS:
		config->has_position = true;
		config->x = v->x;
		config->y = v->y;
		return true;
	case MON_PROFILE_MODE:
		config->has_mode = true;
		config->width = v->width;
		config->height = v->height;
		config->refresh_mhz = v->refresh_mhz;
		return true;
	case MON_PROFILE_SCALE:
		config->has_scale = true;
		config->scale = v->scale;
		return true;
	case MON_PROFILE_TRANSFORM:
		config->has_transform = true;
		config->transform = v->transform;
		return true;
	case MON_PROFILE_ENABLED:
		config->has_enabled = true;
		config->enabled = v->enabled;
		return true;
	case MON_PROFILE_DESKTOPS:
	case MON_PROFILE_NAME:
	case MON_PROFILE_CONFIG:
		break;
	}
	return false;
}

static bool has_place(struct shale_output *output, const struct shale_monitor_profile_value *v) {
	if (output->mirror_region) {
		return output->mirror_x == v->x && output->mirror_y == v->y;
	}
	const struct wlr_output_layout_output *place =
	    wlr_output_layout_get(output->server->output_layout, output->wlr_output);
	return place != NULL && place->x == v->x && place->y == v->y;
}

bool shale_monitor_profile_start_config(struct shale_output *output,
					const struct shale_monitor_profile_value *v,
					struct shale_output_config *config) {
	struct wlr_output *wlr_output = output->wlr_output;
	const struct wlr_output_mode *mode;
	switch (v->field) {
	case MON_PROFILE_POS:
		config->auto_position = has_place(output, v);
		return config->auto_position;
	case MON_PROFILE_MODE:
		mode = wlr_output_preferred_mode(wlr_output);
		if (mode == NULL || wlr_output->width != v->width ||
		    wlr_output->height != v->height) {
			return false;
		}
		config->has_mode = true;
		config->width = mode->width;
		config->height = mode->height;
		config->refresh_mhz = mode->refresh;
		return true;
	case MON_PROFILE_SCALE:
		config->has_scale = wlr_output->scale == (float)shale_output_scale_round(v->scale);
		config->scale = 1;
		return config->has_scale;
	case MON_PROFILE_TRANSFORM:
		config->has_transform = wlr_output->transform == v->transform;
		config->transform = WL_OUTPUT_TRANSFORM_NORMAL;
		return config->has_transform;
	case MON_PROFILE_ENABLED:
		config->has_enabled = !v->enabled && !wlr_output->enabled;
		config->enabled = true;
		return config->has_enabled;
	case MON_PROFILE_DESKTOPS:
	case MON_PROFILE_NAME:
	case MON_PROFILE_CONFIG:
		break;
	}
	return false;
}

bool shale_monitor_profile_output_config(struct shale_server *server, struct shale_output *output,
					 struct shale_output_config *config) {
	memset(config, 0, sizeof(*config));
	struct shale_monitor_profile *p = find_output_profile(server, output);
	if (p == NULL) {
		return false;
	}
	struct shale_monitor_profile_action *a;
	wl_list_for_each(a, &p->actions, link) {
		shale_monitor_profile_value_config(&a->v, config);
	}
	return true;
}

static bool monitor_profile_apply(struct shale_server *server, struct shale_output *output,
				  bool apply_output_state, char *err, size_t errlen) {
	struct shale_output_config config;
	if (output == NULL || !shale_monitor_profile_output_config(server, output, &config)) {
		return true;
	}
	if (apply_output_state &&
	    (config.has_position || config.has_mode || config.has_scale || config.has_transform ||
	     config.has_enabled) &&
	    !shale_output_configure(server, output, &config, err, errlen)) {
		return false;
	}
	struct shale_monitor *m = output->monitor;
	struct shale_monitor_profile *p = find_output_profile(server, output);
	if (!output->wlr_output->enabled || m == NULL) {
		const struct shale_monitor_profile_value *name = shale_monitor_profile_find(
		    server, p->identity,
		    &(struct shale_monitor_profile_value){.field = MON_PROFILE_NAME});
		if (name != NULL) {
			snprintf(output->name, sizeof(output->name), "%s", name->str);
		}
		return true;
	}
	struct shale_monitor_profile_action *a;
	wl_list_for_each(a, &p->actions, link) {
		switch (a->v.field) {
		case MON_PROFILE_NAME:
			snprintf(m->name, sizeof(m->name), "%s", a->v.str);
			shale_events_mark(server, SHALE_EVENTS_SCREENS);
			break;
		case MON_PROFILE_CONFIG:
			shale_config_set_for_monitor(
			    server, m, (struct shale_config_kv){a->v.key, a->v.value}, true);
			break;
		case MON_PROFILE_POS:
		case MON_PROFILE_MODE:
		case MON_PROFILE_SCALE:
		case MON_PROFILE_TRANSFORM:
		case MON_PROFILE_ENABLED:
		case MON_PROFILE_DESKTOPS:
			break;
		}
	}
	return true;
}

bool shale_monitor_profile_apply(struct shale_server *server, struct shale_monitor *m, char *err,
				 size_t errlen) {
	return monitor_profile_apply(server, m != NULL ? m->output : NULL, true, err, errlen);
}

void shale_monitor_profile_apply_logical(struct shale_server *server, struct shale_output *output) {
	char err[1];
	monitor_profile_apply(server, output, false, err, sizeof(err));
	struct shale_monitor *m = output->monitor;
	if (m == NULL || output->name[0] == '\0') {
		return;
	}
	/* Back from a mirror or from off, with the name it had, unless another screen took that. */
	bool taken = false;
	for (struct shale_monitor *other = server->mon_head; other != NULL; other = other->next) {
		taken = taken || (other != m && strcmp(other->name, output->name) == 0);
	}
	if (!taken) {
		snprintf(m->name, sizeof(m->name), "%s", output->name);
		shale_events_mark(server, SHALE_EVENTS_SCREENS);
	}
}

static struct applied_desktops *find_applied(struct shale_server *server, const char *identity) {
	struct applied_desktops *a;
	wl_list_for_each(a, &server->applied_desktops, link) {
		if (strcmp(a->identity, identity) == 0) {
			return a;
		}
	}
	return NULL;
}

void shale_monitor_profile_forget_desktops(struct shale_server *server, const char *identity) {
	struct applied_desktops *a = find_applied(server, identity);
	if (a != NULL) {
		wl_list_remove(&a->link);
		free(a);
	}
}

void shale_monitor_profile_apply_desktops(struct shale_server *server, struct shale_monitor *m) {
	const struct shale_monitor_profile_value *v = shale_monitor_profile_find(
	    server, m->identity,
	    &(struct shale_monitor_profile_value){.field = MON_PROFILE_DESKTOPS});
	if (v == NULL || v->name_count <= 0) {
		return;
	}
	struct applied_desktops *a = find_applied(server, m->identity);
	if (a == NULL) {
		a = shale_xcalloc(1, sizeof(*a));
		snprintf(a->identity, sizeof(a->identity), "%s", m->identity);
		wl_list_insert(&server->applied_desktops, &a->link);
	} else if (shale_monitor_profile_value_same(&a->v, v)) {
		return;
	}
	a->v = *v;
	shale_monitor_apply_desktop_list(server, m, (const char (*)[64])v->names, v->name_count);
}
