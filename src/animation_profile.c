#include <string.h>

#include "shale.h"

#define CURVE_LINEAR ((struct shale_curve){.kind = SHALE_CURVE_LINEAR})
#define CURVE_EASE_OUT ((struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP})
/* The two picom curves named in the original spec. */
#define CURVE_OPEN ((struct shale_curve){ \
	.kind = SHALE_CURVE_CUBIC_BEZIER, .x1 = 0.75, .y1 = 1.5, .x2 = 0.25, .y2 = 1.0})
#define CURVE_CLOSE ((struct shale_curve){ \
	.kind = SHALE_CURVE_CUBIC_BEZIER, .x1 = 0.5, .y1 = 1.25, .x2 = 0.75, .y2 = 0.9})

/*
 * Only `default`'s numbers (400ms open fade, 200ms open scale, 200ms
 * hide/close, 200ms geometry) come directly from the user's picom.conf-
 * derived spec. Every other profile's timing here is a first-draft
 * placeholder pending the user's actual picom.conf values (see the plan's
 * open questions) -- deliberately not treated as final.
 */
static const struct shale_anim_profile_def profiles[] = {
	[ANIM_PROFILE_DEFAULT] = {
		.open = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 400, .curve = CURVE_OPEN,
			.opacity_from = 0.0, .opacity_to = 1.0, .scale_from = 0.6,
		},
		.show = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 400, .curve = CURVE_OPEN,
			.opacity_from = 0.0, .opacity_to = 1.0, .scale_from = 0.6,
		},
		.hide = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 200, .curve = CURVE_CLOSE,
			.opacity_from = 1.0, .opacity_to = 0.0,
		},
		.close = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_CLOSE,
			.opacity_from = 1.0, .opacity_to = 0.0, .scale_from = 0.6,
		},
		.geometry = {
			.tracks = SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_LINEAR,
		},
	},
	[ANIM_PROFILE_APPEAR] = {
		.open = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 120, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
		},
		.show = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 120, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
		},
		.hide = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 120, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
		},
		.close = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 120, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
		},
		.geometry = {0}, /* bars/lockscreens shouldn't visually tween position */
	},
	[ANIM_PROFILE_SLIDE_RIGHT] = {
		.open = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 250, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
			.scale_from = 1.0, .offset_dx = 60, .offset_dy = 0,
		},
		.show = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 250, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
			.scale_from = 1.0, .offset_dx = 60, .offset_dy = 0,
		},
		.hide = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
			.scale_from = 1.0, .offset_dx = 60, .offset_dy = 0,
		},
		.close = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
			.scale_from = 1.0, .offset_dx = 60, .offset_dy = 0,
		},
		.geometry = {0},
	},
	[ANIM_PROFILE_SLIDE_UP] = {
		.open = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 150, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
			.scale_from = 1.0, .offset_dx = 0, .offset_dy = 20,
		},
		.show = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 150, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0,
			.scale_from = 1.0, .offset_dx = 0, .offset_dy = 20,
		},
		.hide = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 150, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
			.scale_from = 1.0, .offset_dx = 0, .offset_dy = 20,
		},
		.close = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 150, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
			.scale_from = 1.0, .offset_dx = 0, .offset_dy = 20,
		},
		.geometry = {0},
	},
	[ANIM_PROFILE_SKIPPY] = {
		.open = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0, .scale_from = 0.8,
		},
		.show = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_EASE_OUT,
			.opacity_from = 0.0, .opacity_to = 1.0, .scale_from = 0.8,
		},
		.hide = {
			.tracks = SHALE_ANIM_TRACK_OPACITY,
			.duration_ms = 150, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0,
		},
		.close = {
			.tracks = SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 200, .curve = CURVE_EASE_OUT,
			.opacity_from = 1.0, .opacity_to = 0.0, .scale_from = 0.8,
		},
		.geometry = {
			.tracks = SHALE_ANIM_TRACK_SCALE,
			.duration_ms = 150, .curve = CURVE_LINEAR,
		},
	},
	[ANIM_PROFILE_NONE] = {
		.open = {0}, .show = {0}, .hide = {0}, .close = {0}, .geometry = {0},
	},
};

enum shale_anim_profile shale_anim_profile_parse(const char *name) {
	if (name == NULL) {
		return ANIM_PROFILE_DEFAULT;
	}
	if (strcmp(name, "default") == 0) return ANIM_PROFILE_DEFAULT;
	if (strcmp(name, "appear") == 0) return ANIM_PROFILE_APPEAR;
	if (strcmp(name, "slide-right") == 0) return ANIM_PROFILE_SLIDE_RIGHT;
	if (strcmp(name, "slide-up") == 0) return ANIM_PROFILE_SLIDE_UP;
	if (strcmp(name, "skippy") == 0) return ANIM_PROFILE_SKIPPY;
	if (strcmp(name, "none") == 0) return ANIM_PROFILE_NONE;
	return ANIM_PROFILE_DEFAULT;
}

const struct shale_anim_kind_spec *shale_anim_profile_kind(
		enum shale_anim_profile profile, enum shale_anim_kind kind) {
	if (profile < 0 || profile >= (int)(sizeof(profiles) / sizeof(profiles[0]))) {
		profile = ANIM_PROFILE_DEFAULT;
	}
	const struct shale_anim_profile_def *def = &profiles[profile];
	switch (kind) {
	case SHALE_ANIM_KIND_OPEN: return &def->open;
	case SHALE_ANIM_KIND_SHOW: return &def->show;
	case SHALE_ANIM_KIND_HIDE: return &def->hide;
	case SHALE_ANIM_KIND_CLOSE: return &def->close;
	case SHALE_ANIM_KIND_GEOMETRY: return &def->geometry;
	}
	return &def->open;
}

const char *shale_anim_profile_name(enum shale_anim_profile profile) {
	switch (profile) {
	case ANIM_PROFILE_DEFAULT: return "default";
	case ANIM_PROFILE_APPEAR: return "appear";
	case ANIM_PROFILE_SLIDE_RIGHT: return "slide-right";
	case ANIM_PROFILE_SLIDE_UP: return "slide-up";
	case ANIM_PROFILE_SKIPPY: return "skippy";
	case ANIM_PROFILE_NONE: return "none";
	}
	return "default";
}

enum shale_anim_profile shale_toplevel_resolved_profile(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return ANIM_PROFILE_DEFAULT;
	}
	if (toplevel->animation_profile_override[0] != '\0') {
		return shale_anim_profile_parse(toplevel->animation_profile_override);
	}
	struct shale_desktop *d = shale_toplevel_config_desktop(toplevel);
	const char *name = shale_config_get_for_desktop(toplevel->server, d, "animation.profile");
	return shale_anim_profile_parse(name != NULL && name[0] != '\0' ? name : "default");
}

struct shale_anim_kind_spec shale_animation_resolve(struct shale_toplevel *toplevel,
		enum shale_anim_kind kind, int legacy_duration_ms) {
	if (toplevel == NULL) {
		return (struct shale_anim_kind_spec){0};
	}
	enum shale_anim_profile profile = shale_toplevel_resolved_profile(toplevel);
	struct shale_anim_kind_spec spec = *shale_anim_profile_kind(profile, kind);
	if (spec.duration_ms == 0 && legacy_duration_ms > 0) {
		spec.duration_ms = (uint32_t)legacy_duration_ms;
	}

	if (toplevel->animation_curve_override_set) {
		spec.curve = toplevel->animation_curve_override;
	} else {
		struct shale_desktop *d = shale_toplevel_config_desktop(toplevel);
		const char *curve_text = shale_config_get_for_desktop(toplevel->server, d, "animation.curve");
		struct shale_curve parsed;
		if (curve_text != NULL && curve_text[0] != '\0' && shale_curve_parse(curve_text, &parsed)) {
			spec.curve = parsed;
		}
	}

	if (!spec.allow_scale_fullscreen && toplevel->node != NULL &&
			toplevel->node->state == NODE_FULLSCREEN) {
		spec.tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	return spec;
}
