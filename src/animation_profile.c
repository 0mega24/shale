#include <stdlib.h>
#include <string.h>

#include "shale.h"

/* Internal indices into the compiled-in `profiles[]` table below, used only
 * to seed the runtime name-keyed store (shale_anim_profile_store_reset()).
 * Nothing outside this file resolves a profile by enum -- every other
 * caller goes through the store by name (see
 * shale_anim_profile_resolve_kind()). */
enum shale_anim_profile {
	ANIM_PROFILE_DEFAULT,
	ANIM_PROFILE_APPEAR,
	ANIM_PROFILE_SLIDE_RIGHT,
	ANIM_PROFILE_SLIDE_UP,
	ANIM_PROFILE_SKIPPY,
	ANIM_PROFILE_NONE,
};

#define CURVE_LINEAR ((struct shale_curve){.kind = SHALE_CURVE_LINEAR})
#define CURVE_EASE_OUT                                                         \
	((struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP})
/* The two picom curves named in the original spec. */
#define CURVE_OPEN                                                             \
	((struct shale_curve){.kind = SHALE_CURVE_CUBIC_BEZIER,                \
			      .x1 = 0.75,                                      \
			      .y1 = 1.5,                                       \
			      .x2 = 0.25,                                      \
			      .y2 = 1.0})
#define CURVE_CLOSE                                                            \
	((struct shale_curve){.kind = SHALE_CURVE_CUBIC_BEZIER,                \
			      .x1 = 0.5,                                       \
			      .y1 = 1.25,                                      \
			      .x2 = 0.75,                                      \
			      .y2 = 0.9})

/*
 * Only `default`'s numbers (400ms open fade, 200ms open scale, 200ms
 * hide/close, 200ms geometry) come directly from the user's picom.conf-
 * derived spec. Every other profile's timing here is a first-draft
 * placeholder pending the user's actual picom.conf values (see the plan's
 * open questions) -- deliberately not treated as final.
 */
static const struct shale_anim_profile_def profiles[] = {
    [ANIM_PROFILE_DEFAULT] =
	{
	    .open =
		{
		    .tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		    .duration_ms = 400,
		    .curve = CURVE_OPEN,
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		    .scale_from = 0.6,
		},
	    .show =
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
    [ANIM_PROFILE_APPEAR] =
	{
	    .open =
		{
		    .tracks = SHALE_ANIM_TRACK_OPACITY,
		    .duration_ms = 120,
		    .curve = CURVE_EASE_OUT,
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		},
	    .show =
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
	    .geometry =
		{0}, /* bars/lockscreens shouldn't visually tween position */
	},
    [ANIM_PROFILE_SLIDE_RIGHT] =
	{
	    .open =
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
	    .show =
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
    [ANIM_PROFILE_SLIDE_UP] =
	{
	    .open =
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
	    .show =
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
    [ANIM_PROFILE_SKIPPY] =
	{
	    .open =
		{
		    .tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
		    .duration_ms = 200,
		    .curve = CURVE_EASE_OUT,
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		    .scale_from = 0.8,
		},
	    .show =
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
    [ANIM_PROFILE_NONE] =
	{
	    .open = {0},
	    .show = {0},
	    .hide = {0},
	    .close = {0},
	    .geometry = {0},
	},
};

/*
 * Runtime named profile store (Phase 4 Stage 4b, docs/roadmap.md): seeded
 * from the six built-ins above, then mutable at runtime through Lua's
 * profile(name, opts) -- see config_lua.c's l_profile. Every profile lookup
 * in the rest of the compositor goes through this store by NAME, never
 * through the enum above, so a Lua-declared override or a wholly new
 * profile name behaves identically to a compiled-in one.
 */
struct shale_anim_profile_entry {
	char name[64];
	struct shale_anim_profile_def def;
	bool from_lua;
	struct wl_list link;
};

static const char *builtin_names[] = {
    [ANIM_PROFILE_DEFAULT] = "default",
    [ANIM_PROFILE_APPEAR] = "appear",
    [ANIM_PROFILE_SLIDE_RIGHT] = "slide-right",
    [ANIM_PROFILE_SLIDE_UP] = "slide-up",
    [ANIM_PROFILE_SKIPPY] = "skippy",
    [ANIM_PROFILE_NONE] = "none",
};

static struct shale_anim_profile_entry *find_entry(struct shale_server *server,
						   const char *name) {
	struct shale_anim_profile_entry *e;
	wl_list_for_each(e, &server->anim_profiles, link) {
		if (strcmp(e->name, name) == 0) {
			return e;
		}
	}
	return NULL;
}

void shale_anim_profile_store_reset(struct shale_server *server) {
	struct shale_anim_profile_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->anim_profiles, link) {
		wl_list_remove(&e->link);
		free(e);
	}
	for (size_t i = 0; i < sizeof(builtin_names) / sizeof(builtin_names[0]);
	     i++) {
		struct shale_anim_profile_entry *entry =
		    shale_xcalloc(1, sizeof(*entry));
		snprintf(entry->name, sizeof(entry->name), "%s",
			 builtin_names[i]);
		entry->def = profiles[i];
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
				  const struct shale_anim_profile_def *def,
				  bool from_lua) {
	struct shale_anim_profile_entry *e = find_entry(server, name);
	if (e == NULL) {
		e = shale_xcalloc(1, sizeof(*e));
		snprintf(e->name, sizeof(e->name), "%s", name);
		wl_list_insert(server->anim_profiles.prev, &e->link);
	}
	e->def = *def;
	e->from_lua = from_lua;
}

const struct shale_anim_kind_spec *
shale_anim_profile_resolve_kind(struct shale_server *server, const char *name,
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

const char *shale_toplevel_resolved_profile(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return "default";
	}
	if (toplevel->animation_profile_override[0] != '\0') {
		return toplevel->animation_profile_override;
	}
	struct shale_desktop *d = shale_toplevel_config_desktop(toplevel);
	const char *name = shale_config_get_for_desktop(toplevel->server, d,
							"animation.profile");
	return name != NULL && name[0] != '\0' ? name : "default";
}

struct shale_anim_kind_spec
shale_animation_resolve(struct shale_toplevel *toplevel,
			enum shale_anim_kind kind, int legacy_duration_ms) {
	if (toplevel == NULL) {
		return (struct shale_anim_kind_spec){0};
	}
	const char *profile = shale_toplevel_resolved_profile(toplevel);
	struct shale_anim_kind_spec spec =
	    *shale_anim_profile_resolve_kind(toplevel->server, profile, kind);
	if (spec.duration_ms == 0 && legacy_duration_ms > 0) {
		spec.duration_ms = (uint32_t)legacy_duration_ms;
	}

	if (toplevel->animation_curve_override_set) {
		spec.curve = toplevel->animation_curve_override;
	} else {
		struct shale_desktop *d =
		    shale_toplevel_config_desktop(toplevel);
		const char *curve_text = shale_config_get_for_desktop(
		    toplevel->server, d, "animation.curve");
		struct shale_curve parsed;
		if (curve_text != NULL && curve_text[0] != '\0' &&
		    shale_curve_parse(curve_text, &parsed)) {
			spec.curve = parsed;
		}
	}

	if (!spec.allow_scale_fullscreen && toplevel->node != NULL &&
	    toplevel->node->state == NODE_FULLSCREEN) {
		spec.tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	return spec;
}
