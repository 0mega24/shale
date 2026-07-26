#include <assert.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-util.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "shale.h"

struct opacity_ctx {
	struct shale_toplevel *toplevel;
	float opacity;
	int corner_radius;
	bool blur;
};

struct dest_size_ctx {
	int width;
	int height;
};

struct animation_tick_ctx {
	uint32_t now;
	bool any_active;
};

static struct shale_desktop *config_desktop_for_toplevel(struct shale_toplevel *toplevel);
static int effect_border_width(struct shale_toplevel *toplevel);
static void shale_blur_update(struct shale_toplevel *toplevel, bool enabled,
	int corner_radius);
static void unmanage_toplevel(struct shale_toplevel *toplevel);
void shale_foreign_toplevel_update(struct shale_toplevel *toplevel);

static void set_buffer_opacity(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	struct opacity_ctx *ctx = data;
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, ctx->opacity);
	wlr_scene_buffer_set_corner_radius(buffer, ctx->corner_radius);
	if (ctx->blur && ctx->toplevel != NULL && ctx->toplevel->blur != NULL) {
		struct wlr_scene_surface *scene_surface =
			wlr_scene_surface_try_from_buffer(buffer);
		if (scene_surface != NULL &&
				scene_surface->surface == shale_toplevel_surface(ctx->toplevel)) {
			wlr_scene_blur_set_transparency_mask_source(ctx->toplevel->blur,
				buffer);
		}
	}
}

static void set_buffer_dest_size(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	struct dest_size_ctx *ctx = data;
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_dest_size(buffer, ctx->width, ctx->height);
}

static bool animation_equal(struct shale_animation_effect a,
		struct shale_animation_effect b) {
	return a.window_open == b.window_open &&
		a.window_close == b.window_close &&
		a.move == b.move &&
		a.resize == b.resize &&
		a.workspace == b.workspace;
}

static uint32_t now_msec(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static double anim_state_progress(const struct shale_animation_state *anim, uint32_t now) {
	if (anim == NULL || !anim->active || anim->duration_ms == 0) {
		return 1.0;
	}
	uint32_t elapsed = now - anim->start_ms;
	if (elapsed >= anim->duration_ms) {
		return 1.0;
	}
	return (double)elapsed / (double)anim->duration_ms;
}

static double lerp(double a, double b, double t) {
	return a + (b - a) * t;
}

static struct wlr_box lerp_box(struct wlr_box a, struct wlr_box b, double t) {
	return (struct wlr_box){
		.x = (int)lround(lerp(a.x, b.x, t)),
		.y = (int)lround(lerp(a.y, b.y, t)),
		.width = (int)lround(lerp(a.width, b.width, t)),
		.height = (int)lround(lerp(a.height, b.height, t)),
	};
}

static double anim_opacity_at(const struct shale_animation_state *anim, double eased) {
	double opacity = lerp(anim->opacity_from, anim->opacity_to, eased);
	double lo = fmin(anim->opacity_from, anim->opacity_to);
	double hi = fmax(anim->opacity_from, anim->opacity_to);
	if (opacity < lo) opacity = lo;
	if (opacity > hi) opacity = hi;
	if (opacity < 0.0) opacity = 0.0;
	if (opacity > 1.0) opacity = 1.0;
	return opacity;
}

double shale_toplevel_render_opacity(struct shale_toplevel *toplevel) {
	double target = shale_toplevel_effective_opacity(toplevel);
	if (toplevel == NULL || !toplevel->anim.active ||
			!(toplevel->anim.tracks & SHALE_ANIM_TRACK_OPACITY)) {
		return target;
	}
	double eased = shale_curve_eval(toplevel->anim.curve,
		anim_state_progress(&toplevel->anim, now_msec()));
	return anim_opacity_at(&toplevel->anim, eased);
}

static void schedule_effect_frame(struct shale_server *server) {
	if (server == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

/* Interpolated box for both the geometry-tween track and the scale track
 * (scale is just a box tween from a shrunk box to the full-size box). Keeps
 * content buffer, border rects, and blur node in sync — the same three
 * things animation_apply_one() already had to keep in sync for opacity. */
static void animation_apply_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	int bw = effect_border_width(toplevel);
	int width = box.width > bw * 2 ? box.width - bw * 2 : 1;
	int height = box.height > bw * 2 ? box.height - bw * 2 : 1;
	wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x + bw, box.y + bw);
	struct dest_size_ctx dctx = {.width = width, .height = height};
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
		set_buffer_dest_size, &dctx);
	bool focused = shale_toplevel_is_focused(toplevel->server, toplevel);
	shale_border_update_box(toplevel, box, focused, false, bw == 0);
	shale_blur_update(toplevel, shale_toplevel_effective_blur(toplevel),
		shale_toplevel_effective_corner_radius(toplevel));
	schedule_effect_frame(toplevel->server);
}

static void anim_finish(struct shale_toplevel *toplevel) {
	struct shale_animation_state *anim = &toplevel->anim;
	void (*on_complete)(struct shale_toplevel *, void *) = anim->on_complete;
	void *on_complete_data = anim->on_complete_data;
	anim->active = false;
	anim->tracks = 0;
	anim->on_complete = NULL;
	anim->on_complete_data = NULL;
	if (on_complete != NULL) {
		on_complete(toplevel, on_complete_data);
	}
}

static void animation_apply_one(struct shale_toplevel *toplevel, uint32_t now,
		bool *any_active) {
	if (toplevel == NULL || toplevel->scene_tree == NULL || !toplevel->anim.active) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	double raw_t = anim_state_progress(anim, now);
	double eased = shale_curve_eval(anim->curve, raw_t);
	bool done = raw_t >= 1.0;

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double opacity = done ? anim->opacity_to : anim_opacity_at(anim, eased);
		int corner_radius = shale_toplevel_effective_corner_radius(toplevel);
		bool blur = shale_toplevel_effective_blur(toplevel);
		struct opacity_ctx ctx = {
			.toplevel = toplevel,
			.opacity = (float)opacity,
			.corner_radius = corner_radius,
			.blur = blur,
		};
		wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
			set_buffer_opacity, &ctx);
		if (toplevel->node != NULL) {
			shale_border_update(toplevel,
				shale_toplevel_is_focused(toplevel->server, toplevel));
		} else if (toplevel->scratchpad_entry != NULL) {
			shale_border_update_box(toplevel, toplevel->scratchpad_box,
				shale_toplevel_is_focused(toplevel->server, toplevel), false, false);
		}
	}
	if (anim->tracks & (SHALE_ANIM_TRACK_SCALE)) {
		struct wlr_box box = done ? anim->box_to : lerp_box(anim->box_from, anim->box_to, eased);
		animation_apply_box(toplevel, box);
	}

	if (done) {
		anim_finish(toplevel);
	} else {
		*any_active = true;
	}
}

static void animation_apply_leaf(struct shale_node *n, void *data) {
	if (n->client == NULL) {
		return;
	}
	struct animation_tick_ctx *ctx = data;
	animation_apply_one(n->client, ctx->now, &ctx->any_active);
}

static void set_layer_buffer_opacity(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, *(float *)data);
}

/* Minimal effects for layer-shell surfaces: opacity-only, no box tween (see
 * struct shale_layer_surface comment for why scale/close are out of scope). */
static void layer_animation_apply_one(struct shale_layer_surface *surface,
		uint32_t now, bool *any_active) {
	if (surface == NULL || !surface->anim.active ||
			surface->scene_layer_surface == NULL ||
			surface->scene_layer_surface->tree == NULL) {
		return;
	}
	struct shale_animation_state *anim = &surface->anim;
	double raw_t = anim_state_progress(anim, now);
	bool done = raw_t >= 1.0;
	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double eased = shale_curve_eval(anim->curve, raw_t);
		float opacity = (float)(done ? anim->opacity_to : anim_opacity_at(anim, eased));
		wlr_scene_node_for_each_buffer(&surface->scene_layer_surface->tree->node,
			set_layer_buffer_opacity, &opacity);
	}
	if (done) {
		anim->active = false;
		anim->tracks = 0;
	} else {
		*any_active = true;
	}
}

bool shale_animation_tick(struct shale_server *server) {
	if (server == NULL) {
		return false;
	}
	struct animation_tick_ctx ctx = {
		.now = now_msec(),
		.any_active = false,
	};
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, animation_apply_leaf, &ctx);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		animation_apply_one(entry->toplevel, ctx.now, &ctx.any_active);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		animation_apply_one(scratch->toplevel, ctx.now, &ctx.any_active);
	}
	struct shale_layer_surface *layer_surface;
	wl_list_for_each(layer_surface, &server->layer_surfaces, link) {
		layer_animation_apply_one(layer_surface, ctx.now, &ctx.any_active);
	}
	return ctx.any_active;
}

static int animation_timer_cb(void *data) {
	struct shale_server *server = data;
	bool any_active = shale_animation_tick(server);
	schedule_effect_frame(server);
	if (any_active) {
		wl_event_source_timer_update(server->animation_timer, 16);
	}
	return 0;
}

void shale_animation_init(struct shale_server *server) {
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	server->animation_timer = wl_event_loop_add_timer(loop, animation_timer_cb, server);
}

static void animation_schedule(struct shale_server *server) {
	schedule_effect_frame(server);
	if (server != NULL && server->animation_timer != NULL) {
		wl_event_source_timer_update(server->animation_timer, 0);
	}
}

uint32_t shale_now_msec(void) {
	return now_msec();
}

void shale_animation_kick(struct shale_server *server) {
	animation_schedule(server);
}

struct shale_desktop *shale_toplevel_config_desktop(struct shale_toplevel *toplevel) {
	return config_desktop_for_toplevel(toplevel);
}

/* The on-screen box a toplevel currently occupies, for whichever placement
 * mechanism owns it (tiled/floating go through apply_outer_box_with_border
 * in tree.c and track last_outer_box there; scratchpad windows are
 * positioned directly by scratchpad.c and never touch that path). */
static struct wlr_box toplevel_current_box(struct shale_toplevel *toplevel, bool *ok) {
	if (toplevel->node != NULL) {
		*ok = toplevel->has_outer_box;
		return toplevel->last_outer_box;
	}
	*ok = toplevel->scratchpad_entry != NULL;
	return toplevel->scratchpad_box;
}

static struct wlr_box anim_scaled_offset_box(struct wlr_box target,
		const struct shale_anim_kind_spec *spec) {
	double scale = spec->scale_from;
	if (scale <= 0.0 || scale > 1.0) {
		scale = 1.0;
	}
	int shrink_w = (int)lround(target.width * (1.0 - scale) / 2.0);
	int shrink_h = (int)lround(target.height * (1.0 - scale) / 2.0);
	struct wlr_box box = {
		.x = target.x + shrink_w + spec->offset_dx,
		.y = target.y + shrink_h + spec->offset_dy,
		.width = target.width > shrink_w * 2 ? target.width - shrink_w * 2 : 1,
		.height = target.height > shrink_h * 2 ? target.height - shrink_h * 2 : 1,
	};
	return box;
}

/* Resolves the animation spec for `kind`, folding in the matching legacy flat
 * duration: window_open for open/show, window_close for the teardown kinds.
 * (Geometry's move/resize legacy split is chosen by the caller in tree.c.) */
static struct shale_anim_kind_spec toplevel_resolve_kind(struct shale_toplevel *toplevel,
		enum shale_anim_kind kind) {
	struct shale_animation_effect legacy = toplevel->node != NULL ?
		shale_node_effective_animation(toplevel->server, toplevel->node) :
		toplevel->applied_animation;
	int legacy_dur = (kind == SHALE_ANIM_KIND_OPEN || kind == SHALE_ANIM_KIND_SHOW) ?
		legacy.window_open : legacy.window_close;
	return shale_animation_resolve(toplevel, kind, legacy_dur);
}

/* Shared by open/show (both structurally identical per the profile table)
 * and by scratchpad/workspace show. */
static void toplevel_start_enter_animation(struct shale_toplevel *toplevel,
		enum shale_anim_kind kind) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, kind);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
		.active = true,
		.tracks = tracks,
		.start_ms = now_msec(),
		.duration_ms = spec.duration_ms,
		.curve = spec.curve,
	};
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = spec.opacity_from;
		anim->opacity_to = shale_toplevel_effective_opacity(toplevel);
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = anim_scaled_offset_box(target, &spec);
		anim->box_to = target;
	}
	animation_schedule(toplevel->server);
}

static void toplevel_start_open_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_OPEN);
}

void shale_toplevel_start_show_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_SHOW);
}

/* Called from apply_outer_box_with_border() (tree.c) when a tiled/floating
 * layout box changes: the real layout target is already applied by the
 * caller, this only drives the purely-visual interpolation from the
 * previous on-screen box to the new one. */
void shale_toplevel_start_geometry_animation(struct shale_toplevel *toplevel,
		struct wlr_box from, struct wlr_box to, uint32_t duration_ms,
		struct shale_curve curve) {
	if (toplevel == NULL || duration_ms == 0) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
		.active = true,
		.tracks = SHALE_ANIM_TRACK_SCALE,
		.start_ms = now_msec(),
		.duration_ms = duration_ms,
		.curve = curve,
		.box_from = from,
		.box_to = to,
	};
	animation_schedule(toplevel->server);
}

/* Starts a fade(+shrink) animation ending with `on_complete` firing once the
 * animation finishes. Shared by close and kill (§1.5) — both are
 * Shale-initiated, so both get to animate before the real teardown request
 * goes out; client self-unmap (unmanage_toplevel) never uses this. */
static void toplevel_start_close_animation(struct shale_toplevel *toplevel,
		void (*on_complete)(struct shale_toplevel *, void *)) {
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_CLOSE);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
		.active = true,
		.tracks = tracks,
		.start_ms = now_msec(),
		.duration_ms = spec.duration_ms,
		.curve = spec.curve,
		.on_complete = on_complete,
	};
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = shale_toplevel_effective_opacity(toplevel);
		anim->opacity_to = spec.opacity_to;
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = target;
		anim->box_to = anim_scaled_offset_box(target, &spec);
	}
	animation_schedule(toplevel->server);
}

static void corner_masks_clear(struct shale_toplevel *toplevel) {
	if (!toplevel->corner_masks_initialized) {
		return;
	}
	struct shale_corner_mask *mask, *tmp;
	wl_list_for_each_safe(mask, tmp, &toplevel->corner_masks, link) {
		wl_list_remove(&mask->link);
		wlr_scene_node_destroy(&mask->rect->node);
		free(mask);
	}
}

static int effect_border_width(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0;
	}
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		struct shale_desktop *d = shale_focused_desktop(toplevel->server);
		int bw = shale_config_get_int_for_desktop(toplevel->server, d,
			"border_width", 2);
		return bw > 0 ? bw : 0;
	}
	struct shale_desktop *d = shale_node_owning_desktop(toplevel->server, n);
	bool hide = (d != NULL && d->layout == DESKTOP_MONOCLE &&
		 shale_config_get_bool_for_desktop(toplevel->server, d,
			 "borderless_monocle", true)) ||
		n->state == NODE_FULLSCREEN ||
		(n->flags & NODE_FLAG_BORDERLESS) != 0;
	if (hide) {
		return 0;
	}
	int bw = shale_config_get_int_for_desktop(toplevel->server, d,
		"border_width", 2);
	return bw > 0 ? bw : 0;
}

static struct shale_desktop *config_desktop_for_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->node != NULL) {
		return shale_node_owning_desktop(toplevel->server, toplevel->node);
	}
	return shale_focused_desktop(toplevel->server);
}

static struct wlr_box effect_outer_box(struct shale_toplevel *toplevel) {
	if (toplevel->node != NULL) {
		return toplevel->node->rectangle;
	}
	return toplevel->scratchpad_box;
}

void shale_corner_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	corner_masks_clear(toplevel);
}

static void shale_blur_update(struct shale_toplevel *toplevel, bool enabled,
		int corner_radius) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		if (toplevel != NULL && toplevel->blur != NULL) {
			wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		}
		return;
	}
	bool fullscreen = n != NULL && n->state == NODE_FULLSCREEN;
	bool visible = enabled && !fullscreen &&
		toplevel->scene_tree->node.enabled;
	if (!visible) {
		if (toplevel->blur != NULL) {
			wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		}
		return;
	}
	if (toplevel->blur == NULL) {
		toplevel->blur = wlr_scene_blur_create(toplevel->scene_tree, 1, 1);
		wlr_scene_node_lower_to_bottom(&toplevel->blur->node);
	}
	int bw = effect_border_width(toplevel);
	struct wlr_box box = effect_outer_box(toplevel);
	int width = box.width > bw * 2 ? box.width - bw * 2 : 1;
	int height = box.height > bw * 2 ? box.height - bw * 2 : 1;
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	int configured_strength = shale_config_get_int_for_desktop(toplevel->server, d,
		"blur.strength", 0);
	float strength = configured_strength > 0 ? (float)configured_strength / 10.0f : 1.0f;
	if (strength > 1.0f) {
		strength = 1.0f;
	}
	wlr_scene_blur_set_size(toplevel->blur, width, height);
	wlr_scene_blur_set_corner_radius(toplevel->blur, corner_radius);
	wlr_scene_blur_set_strength(toplevel->blur, strength);
	wlr_scene_node_set_position(&toplevel->blur->node, 0, 0);
	wlr_scene_node_set_enabled(&toplevel->blur->node, true);
}

void shale_effects_apply_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_node *n = toplevel->node;
	double opacity = shale_toplevel_effective_opacity(toplevel);
	int corner_radius = shale_toplevel_effective_corner_radius(toplevel);
	bool blur = shale_toplevel_effective_blur(toplevel);
	struct shale_animation_effect animation =
		n != NULL ? shale_node_effective_animation(toplevel->server, n) :
		toplevel->applied_animation;
	bool initialized = n != NULL ? n->effects_initialized : toplevel->effects_initialized;
	double applied_opacity = n != NULL ? n->applied_opacity : toplevel->applied_opacity;
	int applied_corner_radius = n != NULL ?
		n->applied_corner_radius : toplevel->applied_corner_radius;
	bool applied_blur = n != NULL ? n->applied_blur : toplevel->applied_blur;
	struct shale_animation_effect applied_animation =
		n != NULL ? n->applied_animation : toplevel->applied_animation;
	bool opacity_dirty = !initialized || applied_opacity != opacity;
	bool corner_dirty = !initialized || applied_corner_radius != corner_radius;
	bool blur_dirty = !initialized || applied_blur != blur;
	bool animation_dirty = !initialized ||
		!animation_equal(applied_animation, animation);
	shale_blur_update(toplevel, blur, corner_radius);
	struct opacity_ctx ctx = {
		.toplevel = toplevel,
		.opacity = (float)shale_toplevel_render_opacity(toplevel),
		.corner_radius = corner_radius,
		.blur = blur,
	};
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
		set_buffer_opacity, &ctx);
	if (opacity_dirty || corner_dirty || blur_dirty || animation_dirty) {
		schedule_effect_frame(toplevel->server);
	}
	if (n != NULL) {
		n->effects_initialized = true;
		n->applied_opacity = opacity;
		n->applied_corner_radius = corner_radius;
		n->applied_blur = blur;
		n->applied_animation = animation;
	} else {
		toplevel->effects_initialized = true;
		toplevel->applied_opacity = opacity;
		toplevel->applied_corner_radius = corner_radius;
		toplevel->applied_blur = blur;
		toplevel->applied_animation = animation;
	}
	shale_corner_update(toplevel);
}

static void apply_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_effects_apply_toplevel(n->client);
	}
}

void shale_effects_apply_all(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, apply_effects_leaf, NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		shale_effects_apply_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		shale_effects_apply_toplevel(scratch->toplevel);
	}
}

struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->surface;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->surface;
	}
	return NULL;
}

const char *shale_toplevel_app_id(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->app_id;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->class;
	}
	return NULL;
}

const char *shale_toplevel_instance(struct shale_toplevel *toplevel) {
	return toplevel != NULL && toplevel->xwayland_surface != NULL ?
		toplevel->xwayland_surface->instance : "";
}

const char *shale_toplevel_title(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->title;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->title;
	}
	return NULL;
}

void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height) {
	if (width < 1) width = 1;
	if (height < 1) height = 1;
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, width, height);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_configure(toplevel->xwayland_surface,
			toplevel->scene_tree->node.x, toplevel->scene_tree->node.y,
			width, height);
	}
}

void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, activated);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_activate(toplevel->xwayland_surface, activated);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_activated(
			toplevel->foreign_handle, activated);
	}
}

void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, fullscreen);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(toplevel->xwayland_surface, fullscreen);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_fullscreen(
			toplevel->foreign_handle, fullscreen);
	}
}

static void shale_toplevel_send_close_now(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(toplevel->xdg_toplevel);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(toplevel->xwayland_surface);
	}
}

static void foreign_toplevel_update_output(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return;
	}
	struct shale_monitor *m = shale_toplevel_monitor(toplevel->server, toplevel);
	struct wlr_output *output = m != NULL && m->output != NULL ?
		m->output->wlr_output : NULL;
	if (output == toplevel->foreign_output) {
		return;
	}
	if (toplevel->foreign_output != NULL) {
		wlr_foreign_toplevel_handle_v1_output_leave(
			toplevel->foreign_handle, toplevel->foreign_output);
	}
	toplevel->foreign_output = output;
	if (output != NULL) {
		wlr_foreign_toplevel_handle_v1_output_enter(
			toplevel->foreign_handle, output);
	}
}

void shale_foreign_toplevel_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return;
	}
	const char *title = shale_toplevel_title(toplevel);
	const char *app_id = shale_toplevel_app_id(toplevel);
	wlr_foreign_toplevel_handle_v1_set_title(toplevel->foreign_handle,
		title != NULL ? title : "");
	wlr_foreign_toplevel_handle_v1_set_app_id(toplevel->foreign_handle,
		app_id != NULL ? app_id : "");
	wlr_foreign_toplevel_handle_v1_set_activated(toplevel->foreign_handle,
		shale_toplevel_is_focused(toplevel->server, toplevel));
	wlr_foreign_toplevel_handle_v1_set_fullscreen(toplevel->foreign_handle,
		toplevel->node != NULL && toplevel->node->state == NODE_FULLSCREEN);
	foreign_toplevel_update_output(toplevel);
}

static void foreign_unlink_listeners(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->foreign_request_activate.link);
	wl_list_remove(&toplevel->foreign_request_close.link);
	wl_list_remove(&toplevel->foreign_request_fullscreen.link);
	wl_list_remove(&toplevel->foreign_request_maximize.link);
	wl_list_remove(&toplevel->foreign_request_minimize.link);
	wl_list_remove(&toplevel->foreign_handle_destroy.link);
}

void shale_foreign_toplevel_destroy(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return;
	}
	foreign_unlink_listeners(toplevel);
	toplevel->foreign_output = NULL;
	wlr_foreign_toplevel_handle_v1_destroy(toplevel->foreign_handle);
	toplevel->foreign_handle = NULL;
}

static void foreign_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_handle_destroy);
	foreign_unlink_listeners(toplevel);
	toplevel->foreign_handle = NULL;
	toplevel->foreign_output = NULL;
}

static void foreign_request_activate(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_request_activate);
	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		struct shale_desktop *d =
			shale_node_owning_desktop(toplevel->server, toplevel->node);
		if (d != NULL && d->monitor != NULL && d->monitor->desk != d) {
			shale_desktop_focus(toplevel->server, d);
		}
	}
	if (toplevel->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
	}
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_close(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_request_close);
	shale_toplevel_close(toplevel);
}

static void foreign_request_fullscreen(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_request_fullscreen);
	struct wlr_foreign_toplevel_handle_v1_fullscreen_event *event = data;
	shale_tree_set_fullscreen(toplevel->server, toplevel, event->fullscreen);
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_request_maximize);
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_maximized(
			toplevel->foreign_handle, false);
	}
}

static void foreign_request_minimize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, foreign_request_minimize);
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_minimized(
			toplevel->foreign_handle, false);
	}
}

void shale_foreign_toplevel_create(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle != NULL ||
			toplevel->server->foreign_toplevel_manager == NULL) {
		return;
	}
	toplevel->foreign_handle = wlr_foreign_toplevel_handle_v1_create(
		toplevel->server->foreign_toplevel_manager);
	toplevel->foreign_handle->data = toplevel;

	toplevel->foreign_request_activate.notify = foreign_request_activate;
	wl_signal_add(&toplevel->foreign_handle->events.request_activate,
		&toplevel->foreign_request_activate);
	toplevel->foreign_request_close.notify = foreign_request_close;
	wl_signal_add(&toplevel->foreign_handle->events.request_close,
		&toplevel->foreign_request_close);
	toplevel->foreign_request_fullscreen.notify = foreign_request_fullscreen;
	wl_signal_add(&toplevel->foreign_handle->events.request_fullscreen,
		&toplevel->foreign_request_fullscreen);
	toplevel->foreign_request_maximize.notify = foreign_request_maximize;
	wl_signal_add(&toplevel->foreign_handle->events.request_maximize,
		&toplevel->foreign_request_maximize);
	toplevel->foreign_request_minimize.notify = foreign_request_minimize;
	wl_signal_add(&toplevel->foreign_handle->events.request_minimize,
		&toplevel->foreign_request_minimize);
	toplevel->foreign_handle_destroy.notify = foreign_handle_destroy;
	wl_signal_add(&toplevel->foreign_handle->events.destroy,
		&toplevel->foreign_handle_destroy);

	shale_foreign_toplevel_update(toplevel);
}

static void shale_toplevel_kill_now(struct shale_toplevel *toplevel) {
	pid_t pid = 0;
	if (toplevel->xdg_toplevel != NULL) {
		struct wl_client *client = wl_resource_get_client(
			toplevel->xdg_toplevel->base->resource);
		wl_client_get_credentials(client, &pid, NULL, NULL);
	} else if (toplevel->xwayland_surface != NULL) {
		pid = toplevel->xwayland_surface->pid;
	}
	if (pid > 0) {
		kill(pid, SIGKILL);
	}
}

static void cancel_close_timeout(struct shale_toplevel *toplevel) {
	if (toplevel->close_timeout_timer != NULL) {
		wl_event_source_remove(toplevel->close_timeout_timer);
		toplevel->close_timeout_timer = NULL;
	}
}

/* Frozen/unresponsive clients must not leave an invisible-but-still-mapped
 * ghost window after a Shale-initiated close/kill: force removal if the
 * client never actually unmaps within 2x the close-animation duration. */
static int close_safety_timeout_cb(void *data) {
	struct shale_toplevel *toplevel = data;
	toplevel->close_timeout_timer = NULL;
	unmanage_toplevel(toplevel);
	return 0;
}

static void arm_close_safety_timeout(struct shale_toplevel *toplevel) {
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_CLOSE);
	if (spec.duration_ms == 0) {
		return;
	}
	struct wl_event_loop *loop = wl_display_get_event_loop(toplevel->server->wl_display);
	toplevel->close_timeout_timer = wl_event_loop_add_timer(loop, close_safety_timeout_cb, toplevel);
	wl_event_source_timer_update(toplevel->close_timeout_timer,
		(int)(spec.duration_ms * 2));
}

/* Used by scratchpad/workspace hide: fades (and, per slide profiles, slides)
 * the window out while it's still enabled, then invokes on_complete to do
 * the actual wlr_scene_node_set_enabled(false)/teardown. If no hide
 * animation is configured, on_complete fires synchronously so callers don't
 * need a separate instant-hide code path. */
void shale_toplevel_start_hide_animation(struct shale_toplevel *toplevel,
		void (*on_complete)(struct shale_toplevel *toplevel, void *user_data),
		void *user_data) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_HIDE);
	/* Box tweening isn't meaningful for hide -- the scene node stays enabled
	 * at its existing geometry until on_complete disables it -- so only the
	 * opacity track applies here even if the profile also defines SCALE. */
	uint32_t tracks = spec.tracks & SHALE_ANIM_TRACK_OPACITY;
	if (spec.duration_ms == 0 || tracks == 0) {
		if (on_complete != NULL) {
			on_complete(toplevel, user_data);
		}
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
		.active = true,
		.tracks = tracks,
		.start_ms = now_msec(),
		.duration_ms = spec.duration_ms,
		.curve = spec.curve,
		.opacity_from = shale_toplevel_effective_opacity(toplevel),
		.opacity_to = spec.opacity_to,
		.on_complete = on_complete,
		.on_complete_data = user_data,
	};
	animation_schedule(toplevel->server);
}

static void close_animation_send_close(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	shale_toplevel_send_close_now(toplevel);
	arm_close_safety_timeout(toplevel);
}

static void close_animation_send_kill(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	shale_toplevel_kill_now(toplevel);
	/* SIGKILL is not ignorable — no client cooperation needed, so no
	 * safety timeout: unmap follows almost immediately via wlroots' own
	 * destroy signal once the process actually dies. */
}

static bool close_animation_enabled(struct shale_toplevel *toplevel) {
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_CLOSE);
	return spec.duration_ms > 0 && spec.tracks != 0;
}

void shale_toplevel_close(struct shale_toplevel *toplevel) {
	if (toplevel->close_pending) {
		return;
	}
	if (!close_animation_enabled(toplevel)) {
		shale_toplevel_send_close_now(toplevel);
		return;
	}
	toplevel->close_pending = true;
	toplevel_start_close_animation(toplevel, close_animation_send_close);
}

void shale_toplevel_kill(struct shale_toplevel *toplevel) {
	if (toplevel->close_pending) {
		return;
	}
	if (!close_animation_enabled(toplevel)) {
		shale_toplevel_kill_now(toplevel);
		return;
	}
	toplevel->close_pending = true;
	toplevel_start_close_animation(toplevel, close_animation_send_kill);
}

static bool rule_bool(struct shale_server *server, struct shale_toplevel *toplevel,
		const char *key, bool *out) {
	char value[32];
	if (!shale_rule_match_option(server, toplevel, key, value, sizeof(value))) {
		return false;
	}
	if (strcmp(value, "on") == 0) {
		*out = true;
		return true;
	}
	if (strcmp(value, "off") == 0) {
		*out = false;
		return true;
	}
	return false;
}

static void apply_rule_flag(struct shale_toplevel *toplevel,
		const char *key, unsigned int bit) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, key, &value)) {
		shale_tree_set_flag(toplevel, bit, value);
	}
}

static void apply_rule_border(struct shale_toplevel *toplevel) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, "border", &value)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_BORDERLESS, !value);
	}
}

static void apply_rule_center(struct shale_toplevel *toplevel,
		struct shale_desktop *dest) {
	bool value;
	if (!rule_bool(toplevel->server, toplevel, "center", &value) ||
			!value || toplevel->node == NULL ||
			toplevel->node->state != NODE_FLOATING) {
		return;
	}

	struct wlr_box layout = shale_desktop_layout_rect(dest);
	struct wlr_box box = toplevel->node->rectangle;
	box.x = layout.x + (layout.width - box.width) / 2;
	box.y = layout.y + (layout.height - box.height) / 2;
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, false);
}

void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (toplevel == NULL) {
		return;
	}

	char value[64];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"opacity", value, sizeof(value))) {
		double opacity = 1.0;
		if (sscanf(value, "%lf", &opacity) == 1) {
			if (opacity < 0.0) opacity = 0.0;
			if (opacity > 1.0) opacity = 1.0;
			if (n != NULL) {
				n->opacity = opacity;
				n->opacity_override = true;
			} else {
				toplevel->opacity = opacity;
				toplevel->opacity_override = true;
			}
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel,
			"corner", value, sizeof(value))) {
		int radius = 0;
		if (sscanf(value, "%d", &radius) == 1) {
			if (n != NULL) {
				n->corner_radius = radius < 0 ? 0 : radius;
				n->corner_radius_override = true;
			} else {
				toplevel->corner_radius = radius < 0 ? 0 : radius;
				toplevel->corner_radius_override = true;
			}
		}
	}
	bool blur;
	if (rule_bool(toplevel->server, toplevel, "blur", &blur)) {
		if (n != NULL) {
			n->blur = blur;
		} else {
			toplevel->blur_override = blur;
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel,
			"animation", value, sizeof(value))) {
		snprintf(toplevel->animation_profile_override,
			sizeof(toplevel->animation_profile_override), "%s", value);
	}
	if (shale_rule_match_option(toplevel->server, toplevel,
			"animation_curve", value, sizeof(value))) {
		struct shale_curve curve;
		if (shale_curve_parse(value, &curve)) {
			toplevel->animation_curve_override = curve;
			toplevel->animation_curve_override_set = true;
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static void shale_node_reset_rule_effects(struct shale_node *n) {
	n->opacity = 1.0;
	n->opacity_override = false;
	n->corner_radius = 0;
	n->corner_radius_override = false;
	n->blur = false;
}

/* animation.* rule overrides live on shale_toplevel (like blur_override),
 * not on shale_node -- both tiled/floating (n != NULL) and scratchpad
 * (n == NULL) toplevels share one override slot. */
static void toplevel_reset_animation_rule_overrides(struct shale_toplevel *toplevel) {
	toplevel->animation_profile_override[0] = '\0';
	toplevel->animation_curve_override_set = false;
}

static void reapply_rule_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_node_reset_rule_effects(n);
		toplevel_reset_animation_rule_overrides(n->client);
		shale_toplevel_apply_rule_effects(n->client);
	}
}

static void reapply_rule_effects_toplevel(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (toplevel == NULL) {
		return;
	}
	if (n != NULL) {
		shale_node_reset_rule_effects(n);
	} else {
		toplevel->opacity = 1.0;
		toplevel->opacity_override = false;
		toplevel->corner_radius = 0;
		toplevel->corner_radius_override = false;
		toplevel->blur_override = false;
	}
	toplevel_reset_animation_rule_overrides(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
}

void shale_rule_effects_reapply_all(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, reapply_rule_effects_leaf, NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		reapply_rule_effects_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		reapply_rule_effects_toplevel(scratch->toplevel);
	}
}

static struct shale_desktop *rule_desktop(struct shale_server *server, const char *value) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
			strcmp(value, "newest") == 0) {
		return shale_focused_desktop(server);
	}
	if (strcmp(value, "next") == 0) {
		return m->desk != NULL && m->desk->next != NULL ? m->desk->next : m->desk_head;
	}
	if (strcmp(value, "prev") == 0) {
		return m->desk != NULL && m->desk->prev != NULL ? m->desk->prev : m->desk_tail;
	}
	for (struct shale_monitor *mon = server->mon_head; mon != NULL; mon = mon->next) {
		for (struct shale_desktop *d = mon->desk_head; d != NULL; d = d->next) {
			if (strcmp(value, d->name) == 0) {
				return d;
			}
		}
	}
	return NULL;
}

/*
 * Transient/dialog windows (an xdg_toplevel with set_parent, or an
 * xwayland WM_TRANSIENT_FOR surface) should float like any other WM's
 * dialog handling, not get force-tiled into a BSP slot -- a fixed-size
 * confirm/replace dialog squeezed into an arbitrary tile refuses the
 * requested configure and commits its own natural size instead, leaving
 * the border drawn against the (too-small) requested rectangle instead
 * of the dialog's real rendered size. Found via manual real-desktop
 * testing (a Nemo file-replace dialog): headless contract tests never
 * map a transient child, so this never surfaced there.
 */
static bool toplevel_is_transient(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->parent != NULL;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->parent != NULL;
	}
	return false;
}

static struct shale_monitor *rule_monitor(struct shale_server *server, const char *value) {
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
			strcmp(value, "newest") == 0) {
		return shale_focused_monitor(server);
	}
	if (strcmp(value, "next") == 0) {
		return server->mon != NULL && server->mon->next != NULL ? server->mon->next : server->mon_head;
	}
	if (strcmp(value, "prev") == 0) {
		return server->mon != NULL && server->mon->prev != NULL ? server->mon->prev : server->mon_tail;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(value, m->name) == 0) {
			return m;
		}
	}
	return NULL;
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	if (shale_rule_match_state(toplevel->server, toplevel, "scratch")) {
		shale_scratchpad_add(toplevel->server, toplevel);
		return;
	}

	struct shale_desktop *mapped_from = shale_focused_desktop(toplevel->server);
	struct shale_desktop *dest = mapped_from;
	bool allow_focus = true;
	bool follow = false;
	rule_bool(toplevel->server, toplevel, "follow", &follow);
	char monitor[128];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"monitor", monitor, sizeof(monitor))) {
		struct shale_monitor *dest_m = rule_monitor(toplevel->server, monitor);
		if (dest_m != NULL && dest_m->desk != NULL) {
			dest = dest_m->desk;
		}
	}
	char desktop[128];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"desktop", desktop, sizeof(desktop))) {
		struct shale_desktop *rule_dest = rule_desktop(toplevel->server, desktop);
		if (rule_dest != NULL) {
			dest = rule_dest;
		}
	}
	if (dest != mapped_from) {
		allow_focus = false;
	}
	shale_tree_insert_toplevel_on_desktop(toplevel->server, toplevel, dest);
	bool visible = dest->monitor != NULL && dest->monitor->desk == dest;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, visible);
	if (shale_rule_match_state(toplevel->server, toplevel, "floating") ||
			toplevel_is_transient(toplevel)) {
		shale_tree_float_toplevel(toplevel->server, toplevel);
		apply_rule_center(toplevel, dest);
	} else if (shale_rule_match_state(toplevel->server, toplevel, "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	char layer[32];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"layer", layer, sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_layer(toplevel, LAYER_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_layer(toplevel, LAYER_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_layer(toplevel, LAYER_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", NODE_FLAG_STICKY);
	apply_rule_flag(toplevel, "private", NODE_FLAG_PRIVATE);
	apply_rule_flag(toplevel, "locked", NODE_FLAG_LOCKED);
	apply_rule_flag(toplevel, "marked", NODE_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", NODE_FLAG_URGENT);
	apply_rule_flag(toplevel, "hidden", NODE_FLAG_HIDDEN);
	apply_rule_border(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
	shale_foreign_toplevel_create(toplevel);
	toplevel_start_open_animation(toplevel);
	shale_effects_apply_toplevel(toplevel);
	struct shale_desktop *owner = shale_node_owning_desktop(toplevel->server, toplevel->node);
	if (!allow_focus && follow && owner != NULL) {
		shale_desktop_focus(toplevel->server, owner);
		allow_focus = true;
	}
	if (allow_focus && (owner == NULL || owner->monitor == NULL || owner->monitor->desk == owner)) {
		shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	}
}

static void toplevel_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	(void)data;
	shale_toplevel_map(toplevel);
}

void shale_toplevel_reset_animation_state(struct shale_toplevel *toplevel) {
	cancel_close_timeout(toplevel);
	toplevel->close_pending = false;
	toplevel->anim.active = false;
	toplevel->anim.tracks = 0;
	toplevel->anim.on_complete = NULL;
}

static void unmanage_toplevel(struct shale_toplevel *toplevel) {
	shale_foreign_toplevel_destroy(toplevel);
	shale_toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	if (toplevel == toplevel->server->focused_toplevel) {
		toplevel->server->focused_toplevel = NULL;
	}

	if (toplevel->scratchpad_entry != NULL) {
		shale_scratchpad_remove(toplevel);
	} else if (toplevel->floating_entry != NULL) {
		shale_tree_remove_floating_toplevel(toplevel->server, toplevel);
	} else {
		shale_tree_remove_toplevel(toplevel->server, toplevel);
	}
	if (toplevel->blur != NULL) {
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
	}
	corner_masks_clear(toplevel);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	unmanage_toplevel(toplevel);
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, commit);

	if (toplevel->xdg_toplevel->base->initial_commit) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
		if (toplevel->xdg_decoration != NULL) {
			wlr_xdg_toplevel_decoration_v1_set_mode(toplevel->xdg_decoration,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
		}
	} else if (toplevel->node != NULL) {
		shale_effects_apply_toplevel(toplevel);
	}
}

static void xdg_toplevel_set_title(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_title);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_app_id(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_app_id);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	unmanage_toplevel(toplevel);

	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->border[i]->node);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->border_corner[i]->node);
		}
	}
	if (toplevel->blur != NULL) {
		wlr_scene_node_destroy(&toplevel->blur->node);
	}
	corner_masks_clear(toplevel);

	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_app_id.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	free(toplevel);
}

/*
 * Floating/fullscreen state is IPC-driven (`shalec node -t`), not
 * client-initiated: interactive move/resize requests from clients are
 * ignored so the tree/floating-list keeps owning geometry.
 */
static void xdg_toplevel_request_move(struct wl_listener *listener, void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_resize(struct wl_listener *listener, void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, request_maximize);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

static void xdg_toplevel_request_fullscreen(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, request_fullscreen);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct shale_toplevel *toplevel = calloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->scene_tree =
		wlr_scene_xdg_surface_create(&toplevel->server->scene->tree, xdg_toplevel->base);
	toplevel->scene_tree->node.data = toplevel;
	xdg_toplevel->base->data = toplevel->scene_tree;
	wl_list_init(&toplevel->corner_masks);
	toplevel->corner_masks_initialized = true;

	toplevel->map.notify = toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);

	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
	toplevel->set_title.notify = xdg_toplevel_set_title;
	wl_signal_add(&xdg_toplevel->events.set_title, &toplevel->set_title);
	toplevel->set_app_id.notify = xdg_toplevel_set_app_id;
	wl_signal_add(&xdg_toplevel->events.set_app_id, &toplevel->set_app_id);

	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &toplevel->request_fullscreen);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, commit);

	if (popup->xdg_popup->base->initial_commit) {
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, destroy);

	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);

	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_popup *xdg_popup = data;

	struct shale_popup *popup = calloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;

	struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	struct wlr_scene_tree *parent_tree = parent != NULL ? parent->data : NULL;
	if (parent_tree == NULL) {
		struct wlr_layer_surface_v1 *layer_surface =
			wlr_layer_surface_v1_try_from_wlr_surface(xdg_popup->parent);
		parent_tree = layer_surface != NULL ? layer_surface->surface->data : NULL;
	}
	if (parent_tree != NULL && xdg_popup->base->data == NULL) {
		xdg_popup->base->data = wlr_scene_xdg_surface_create(parent_tree,
			xdg_popup->base);
	}

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);

	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

/*
 * The tree owns every window's border, so clients are always forced into
 * server-side decoration mode: no client-drawn titlebar, no close button.
 */
struct shale_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct shale_toplevel *toplevel;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, request_mode);
	/*
	 * Calling set_mode before the xdg_surface's initial commit schedules a
	 * configure on an uninitialized surface. If that's the case here,
	 * xdg_toplevel_commit's initial_commit branch applies the mode instead
	 * once the surface is ready (matches sway's xdg_decoration.c).
	 */
	if (decoration->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(decoration->deco,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, destroy);
	if (decoration->toplevel != NULL) {
		decoration->toplevel->xdg_decoration = NULL;
	}
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void server_new_toplevel_decoration(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	struct wlr_scene_tree *tree = deco->toplevel->base->data;
	struct shale_toplevel *toplevel = tree->node.data;

	struct shale_decoration *decoration = calloc(1, sizeof(*decoration));
	decoration->deco = deco;
	decoration->toplevel = toplevel;
	toplevel->xdg_decoration = deco;

	decoration->request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);
}

static void xdg_activation_request_activate(struct wl_listener *listener, void *data) {
	struct shale_server *server =
		wl_container_of(listener, server, xdg_activation_request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *event = data;

	struct wlr_xdg_toplevel *xdg_toplevel =
		wlr_xdg_toplevel_try_from_wlr_surface(event->surface);
	if (xdg_toplevel == NULL || xdg_toplevel->base->data == NULL) {
		return;
	}
	struct wlr_scene_tree *tree = xdg_toplevel->base->data;
	struct shale_toplevel *toplevel = tree->node.data;
	if (toplevel != NULL) {
		shale_focus_toplevel(toplevel, event->surface);
	}
}

void shale_surface_init(struct shale_server *server) {
	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 3);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_decoration_manager = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(&server->xdg_decoration_manager->events.new_toplevel_decoration,
		&server->new_toplevel_decoration);

	server->xdg_activation = wlr_xdg_activation_v1_create(server->wl_display);
	server->xdg_activation_request_activate.notify = xdg_activation_request_activate;
	wl_signal_add(&server->xdg_activation->events.request_activate,
		&server->xdg_activation_request_activate);
}
