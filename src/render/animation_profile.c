// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "shale.h"

#define CURVE_LINEAR {.kind = SHALE_CURVE_LINEAR}
#define CURVE_EASE_OUT {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP}
#define CURVE_OPEN {.kind = SHALE_CURVE_CUBIC_BEZIER, .x1 = 0.75, .y1 = 1.5, .x2 = 0.25, .y2 = 1.0}
#define CURVE_CLOSE {.kind = SHALE_CURVE_CUBIC_BEZIER, .x1 = 0.5, .y1 = 1.25, .x2 = 0.75, .y2 = 0.9}

/* One row per built-in profile. open and show always share one spec. */
struct builtin_profile {
	const char *name;
	struct shale_anim_kind_spec open_show;
	struct shale_anim_kind_spec hide;
	struct shale_anim_kind_spec close;
	struct shale_anim_kind_spec geometry;
};

static const struct builtin_profile builtins[] = {
    {
	.name = "default",
	.open_show =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 400,
		.curve = CURVE_OPEN,
		.opacity_from = 0.0,
		.opacity_to = 1.0,
		.scale_from = 0.6,
	    },
	.hide =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_CLOSE,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 0.6,
	    },
	.close =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_CLOSE,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 0.6,
	    },
	.geometry =
	    {
		.tracks = SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_LINEAR,
	    },
    },
    {
	.name = "appear",
	.open_show =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY,
		.duration_ms = 120,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 0.0,
		.opacity_to = 1.0,
	    },
	.hide =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY,
		.duration_ms = 120,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
	    },
	.close =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY,
		.duration_ms = 120,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
	    },
	/* bars/lockscreens shouldn't visually tween position */
	.geometry = {0},
    },
    {
	.name = "slide-right",
	.open_show =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 250,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 0.0,
		.opacity_to = 1.0,
		.scale_from = 1.0,
		.offset_dx = 60,
		.offset_dy = 0,
	    },
	.hide =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 1.0,
		.offset_dx = 60,
		.offset_dy = 0,
	    },
	.close =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 1.0,
		.offset_dx = 60,
		.offset_dy = 0,
	    },
	.geometry = {0},
    },
    {
	.name = "slide-up",
	.open_show =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 150,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 0.0,
		.opacity_to = 1.0,
		.scale_from = 1.0,
		.offset_dx = 0,
		.offset_dy = 20,
	    },
	.hide =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 150,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 1.0,
		.offset_dx = 0,
		.offset_dy = 20,
	    },
	.close =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 150,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 1.0,
		.offset_dx = 0,
		.offset_dy = 20,
	    },
	.geometry = {0},
    },
    {
	.name = "quick",
	.open_show =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 0.0,
		.opacity_to = 1.0,
		.scale_from = 0.8,
	    },
	.hide =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY,
		.duration_ms = 150,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
	    },
	.close =
	    {
		.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 200,
		.curve = CURVE_EASE_OUT,
		.opacity_from = 1.0,
		.opacity_to = 0.0,
		.scale_from = 0.8,
	    },
	.geometry =
	    {
		.tracks = SHALE_ANIM_TRACK_SCALE,
		.duration_ms = 150,
		.curve = CURVE_LINEAR,
	    },
    },
    {
	.name = "none",
	.open_show = {0},
	.hide = {0},
	.close = {0},
	.geometry = {0},
    },
};

struct shale_anim_profile_entry {
	char name[64];
	struct shale_anim_profile_def def;
	bool from_lua;
	struct wl_list link;
};

static struct shale_anim_profile_entry *find_entry(struct shale_server *server, const char *name) {
	struct shale_anim_profile_entry *e;
	wl_list_for_each(e, &server->anim_profiles, link) {
		if (strcmp(e->name, name) == 0) {
			return e;
		}
	}
	return NULL;
}

void shale_anim_profile_store_finish(struct shale_server *server) {
	struct shale_anim_profile_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->anim_profiles, link) {
		wl_list_remove(&e->link);
		free(e);
	}
}

static struct shale_anim_profile_def builtin_def(const struct builtin_profile *b) {
	return (struct shale_anim_profile_def){
	    .open = b->open_show,
	    .show = b->open_show,
	    .hide = b->hide,
	    .close = b->close,
	    .geometry = b->geometry,
	};
}

/* Lua builds each profile from this, not from the live store, so each load starts clean. */
bool shale_anim_profile_builtin_get(const char *name, struct shale_anim_profile_def *out) {
	for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
		if (strcmp(builtins[i].name, name) == 0) {
			*out = builtin_def(&builtins[i]);
			return true;
		}
	}
	return false;
}

void shale_anim_profile_store_reset(struct shale_server *server) {
	shale_anim_profile_store_finish(server);
	for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
		const struct builtin_profile *b = &builtins[i];
		struct shale_anim_profile_entry *entry = shale_xcalloc(1, sizeof(*entry));
		snprintf(entry->name, sizeof(entry->name), "%s", b->name);
		entry->def = builtin_def(b);
		entry->from_lua = false;
		wl_list_insert(server->anim_profiles.prev, &entry->link);
	}
}

void shale_anim_profile_store_init(struct shale_server *server) {
	wl_list_init(&server->anim_profiles);
	shale_anim_profile_store_reset(server);
}

bool shale_anim_profile_store_get(struct shale_server *server, const char *name,
				  struct shale_anim_profile_def *out) {
	struct shale_anim_profile_entry *e = find_entry(server, name);
	if (e == NULL) {
		return false;
	}
	*out = e->def;
	return true;
}

void shale_anim_profile_store_set(struct shale_server *server, const char *name,
				  const struct shale_anim_profile_def *def, bool from_lua) {
	struct shale_anim_profile_entry *e = find_entry(server, name);
	if (e == NULL) {
		e = shale_xcalloc(1, sizeof(*e));
		snprintf(e->name, sizeof(e->name), "%s", name);
		wl_list_insert(server->anim_profiles.prev, &e->link);
	}
	e->def = *def;
	e->from_lua = from_lua;
}

/* The result borrows profile storage; copy it before profile changes. */
const struct shale_anim_kind_spec *shale_anim_profile_resolve_kind(struct shale_server *server,
								   const char *name,
								   enum shale_anim_kind kind) {
	struct shale_anim_profile_entry *e = find_entry(server, name);
	if (e == NULL) {
		e = find_entry(server, "default");
	}
	const struct shale_anim_profile_def *def = &e->def;
	switch (kind) {
	case SHALE_ANIM_KIND_OPEN:
		return &def->open;
	case SHALE_ANIM_KIND_SHOW:
		return &def->show;
	case SHALE_ANIM_KIND_HIDE:
		return &def->hide;
	case SHALE_ANIM_KIND_CLOSE:
		return &def->close;
	case SHALE_ANIM_KIND_GEOMETRY:
		return &def->geometry;
	}
	return &def->open;
}

const struct shale_anim_kind_spec *shale_workspace_show_spec(struct shale_server *server) {
	const char *profile = shale_config_get(server, "animation.profile");
	return shale_anim_profile_resolve_kind(server, profile, SHALE_ANIM_KIND_SHOW);
}

bool shale_anim_profile_is_animated(struct shale_server *server, const char *name) {
	for (int kind = SHALE_ANIM_KIND_OPEN; kind <= SHALE_ANIM_KIND_GEOMETRY; kind++) {
		if (shale_anim_profile_resolve_kind(server, name, kind)->duration_ms > 0) {
			return true;
		}
	}
	return false;
}

const char *shale_toplevel_resolved_profile(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return "default";
	}
	if (toplevel->animation_profile_override[0] != '\0') {
		return toplevel->animation_profile_override;
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	const char *name = shale_config_get_for_subspace(toplevel->server, d, "animation.profile");
	if (name != NULL && name[0] != '\0') {
		return name;
	}
	return "default";
}

struct shale_anim_kind_spec shale_animation_resolve(enum shale_anim_kind kind,
						    struct shale_toplevel *toplevel) {
	/* The Overview moves pictures of the windows. Behind it they are in their place at once. */
	if (toplevel == NULL || toplevel->server->overview.active) {
		return (struct shale_anim_kind_spec){0};
	}
	bool shows = kind == SHALE_ANIM_KIND_SHOW;
	if (toplevel->server->workspace_change.changes == SHALE_WORKSPACE_FADE &&
	    (shows || kind == SHALE_ANIM_KIND_HIDE)) {
		/* All windows by one profile, so that the workspaces fade as a whole. */
		const struct shale_anim_kind_spec *show =
		    shale_workspace_show_spec(toplevel->server);
		return (struct shale_anim_kind_spec){.tracks = SHALE_ANIM_TRACK_OPACITY,
						     .duration_ms = show->duration_ms,
						     .curve = show->curve,
						     .opacity_to = shows ? 1 : 0,
						     .scale_from = 1};
	}
	const char *profile = shale_toplevel_resolved_profile(toplevel);
	struct shale_anim_kind_spec spec =
	    *shale_anim_profile_resolve_kind(toplevel->server, profile, kind);

	if (kind != SHALE_ANIM_KIND_GEOMETRY && shale_toplevel_is_fullscreen(toplevel)) {
		spec.tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	return spec;
}
