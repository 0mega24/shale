// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdlib.h>
#include <wlr/util/region.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

static int clamp_corner_radius(int radius, struct shale_isize size);

/* Scene helpers own source boxes (viewport, buffer scale and transform). Keep
 * those intact and clip all content against one window boundary instead. */
struct content_surface {
	struct wlr_addon addon;
	struct wl_listener client_commit, commit, outputs_update;
	struct shale_toplevel *toplevel;
	struct wlr_surface *surface;
	struct wlr_scene_buffer *buffer;
	wlr_scene_buffer_point_accepts_input_func_t accepts_input;
	double scale_x, scale_y;
	int radius;
	bool transform_valid, limited;
	struct wlr_box transform_box, clip, limits; /* no limits: an empty box */
	struct shale_ipoint placed;		    /* the node, after the crop */
	struct wlr_fbox source;
	enum wl_output_transform transform;
};

static void content_surface_destroy(struct wlr_addon *addon) {
	struct content_surface *content = wl_container_of(addon, content, addon);
	wl_list_remove(&content->client_commit.link);
	wl_list_remove(&content->commit.link);
	wl_list_remove(&content->outputs_update.link);
	wlr_addon_finish(addon);
	free(content);
}

static const struct wlr_addon_interface content_surface_impl = {
    .name = "shale-content",
    .destroy = content_surface_destroy,
};

bool shale_toplevel_scale_animating(const struct shale_toplevel *toplevel) {
	return toplevel->anim.active && (toplevel->anim.tracks & SHALE_ANIM_TRACK_SCALE);
}

struct wlr_box shale_toplevel_content_geometry(struct shale_toplevel *toplevel,
					       struct wlr_surface *surface) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->geometry;
	}
	return (struct wlr_box){.width = surface->current.width, .height = surface->current.height};
}

/* At rest a smaller client is centered in its tile, never stretched. */
static int rest_pad(int geo, int dest) { return geo >= dest ? 0 : (dest - geo) / 2; }

/* Reject the transparent portions of the common rounded boundary. */
static bool rounded_box_contains(struct wlr_box box, double radius, struct shale_dpoint point) {
	if (!wlr_box_contains_point(&box, point.x, point.y)) {
		return false;
	}
	double x = point.x - box.x, y = point.y - box.y;
	double dx = fmax(radius - x, fmax(x - (box.width - radius), 0));
	double dy = fmax(radius - y, fmax(y - (box.height - radius), 0));
	return dx * dx + dy * dy <= radius * radius;
}

/* The content box of the window at rest, in the layout. */
static struct wlr_box rest_content_box(struct shale_toplevel *toplevel) {
	struct wlr_box rest = toplevel->box;
	int bw = shale_toplevel_border_width(toplevel);
	struct wlr_scene_node *tree = &toplevel->scene_tree->node;
	int tree_x, tree_y;
	wlr_scene_node_coords(tree, &tree_x, &tree_y);
	/* The rest box shares the parent space of the tree, which may itself move. */
	return (struct wlr_box){
	    .x = tree_x - tree->x + rest.x + bw,
	    .y = tree_y - tree->y + rest.y + bw,
	    .width = rest.width > bw * 2 ? rest.width - bw * 2 : 1,
	    .height = rest.height > bw * 2 ? rest.height - bw * 2 : 1,
	};
}

/* The part of the content box that the window fills at rest. X has the new size at once. A Wayland
 * client can keep its own size, so only what it has drawn is sure. */
static struct wlr_box rest_filled_box(struct shale_toplevel *toplevel,
				      struct wlr_surface *surface) {
	struct wlr_box box = rest_content_box(toplevel);
	if (toplevel->xwayland_surface != NULL && shale_toplevel_awaits_size(toplevel, surface)) {
		return box;
	}
	struct wlr_box geo = shale_toplevel_content_geometry(toplevel, surface);
	return (struct wlr_box){
	    .x = box.x + rest_pad(geo.width, box.width),
	    .y = box.y + rest_pad(geo.height, box.height),
	    .width = geo.width < box.width ? geo.width : box.width,
	    .height = geo.height < box.height ? geo.height : box.height,
	};
}

/* What of the monitors the window may be drawn on, in the layout. False: all. A tile ends at the
 * edges of its monitor, with its shadow, a row of columns at the left and right edge of its
 * subspace or of the last one that it goes over, and a canvas at all four. A floating window has
 * limits only while the fingers move its workspace, or while it moves out of a row. This is the
 * only place that says it, for the picture, the input and the recordings. */
bool shale_toplevel_find_limits(const struct shale_toplevel *toplevel, struct wlr_box *limits) {
	const struct shale_server *server = toplevel->server;
	shale_id d = shale_toplevel_subspace(toplevel);
	bool tile = !shale_toplevel_is_floating(toplevel);
	bool row = tile && shale_subspace_pans(server, d);
	bool slides = toplevel->slide.active && server->workspace_change.cuts;
	bool leaves = toplevel->leaves_row && shale_toplevel_scale_animating(toplevel);
	if (!tile && !slides && !leaves) {
		return false;
	}
	const shale_id m = toplevel->slide.active	 ? toplevel->slide.monitor
			   : toplevel->slide.leaves != 0 ? toplevel->slide.leaves
							 : shale_toplevel_monitor(server, toplevel);
	*limits = shale_monitor_box(server, m);
	if (wlr_box_empty(limits)) {
		return false; /* no monitor shows it */
	}
	if (row && !shale_toplevel_is_fullscreen(toplevel)) {
		struct wlr_box area = shale_columns_view(server, d, m);
		int left = area.x, right = area.x + area.width;
		if (slides &&
		    server->workspace_change.row == 0) { /* the subspace moves, not its row */
			left = max_int(limits->x, left + toplevel->slide.x);
			right = min_int(limits->x + limits->width, right + toplevel->slide.x);
		}
		limits->x = left;
		limits->width = positive_or_zero(right - left);
		if (shale_subspace_is_canvas(server, d)) {
			int top = max_int(limits->y, area.y);
			int bottom = min_int(limits->y + limits->height, area.y + area.height);
			limits->y = top;
			limits->height = positive_or_zero(bottom - top);
		}
	}
	return true;
}

bool shale_toplevel_is_cut_at(const struct shale_toplevel *toplevel, double x, double y) {
	struct wlr_box limits;
	return wlr_box_contains_point(&toplevel->box, x, y) &&
	       shale_toplevel_find_limits(toplevel, &limits) &&
	       !wlr_box_contains_point(&limits, x, y);
}

struct wlr_box shale_toplevel_shown_box(const struct shale_toplevel *toplevel) {
	struct wlr_box box = toplevel->box, limits;
	if (shale_toplevel_find_limits(toplevel, &limits)) {
		wlr_box_intersection(&box, &box, &limits);
	}
	return box;
}

static struct shale_ipoint position_of(const struct shale_toplevel *toplevel) {
	return (struct shale_ipoint){toplevel->scene_tree->node.x, toplevel->scene_tree->node.y};
}

/* For the window when its tree is at this position. False: they are as they were. */
static bool apply_limits(struct shale_toplevel *toplevel, struct shale_ipoint position) {
	struct wlr_box limits;
	bool limited = shale_toplevel_find_limits(toplevel, &limits);
	if (limited) {
		int x, y;
		wlr_scene_node_coords(&toplevel->scene_tree->node, &x, &y);
		const struct shale_ipoint now = position_of(toplevel);
		limits.x -= x + position.x - now.x;
		limits.y -= y + position.y - now.y;
	}
	const bool changed = fx_tree_set_limits(toplevel->scene_tree, limited ? &limits : NULL);
	shale_tab_row_follow(toplevel);
	return changed;
}

void shale_toplevel_set_slide(struct shale_toplevel *toplevel, int x, int y) {
	struct wlr_scene_node *node = &toplevel->scene_tree->node;
	wlr_scene_node_set_position(node, node->x + x - toplevel->slide.x,
				    node->y + y - toplevel->slide.y);
	toplevel->slide.x = x;
	toplevel->slide.y = y;
	shale_tab_row_follow(toplevel);
	if (apply_limits(toplevel, position_of(toplevel))) {
		const struct wlr_box content = box_inset(shale_toplevel_effect_box(toplevel),
							 shale_toplevel_border_width(toplevel));
		shale_toplevel_apply_content(toplevel, content.width, content.height, true);
	}
}

/* A scale animation stretches the buffer over the moving tile. Accept only points the content
 * covers at rest, so a pointer that enters now still hits it when the animation ends. */
static bool rest_contains(struct shale_toplevel *toplevel, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL) {
		return false;
	}
	struct wlr_box filled = rest_filled_box(toplevel, surface);
	struct wlr_box dest = rest_content_box(toplevel);
	int radius = clamp_corner_radius(shale_toplevel_effective_corner_radius(toplevel),
					 (struct shale_isize){dest.width, dest.height});
	return wlr_box_contains_point(&filled, x, y) && !shale_toplevel_is_cut_at(toplevel, x, y) &&
	       rounded_box_contains(dest, radius, (struct shale_dpoint){x, y});
}

static bool content_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &content_surface_impl);
	struct content_surface *content = wl_container_of(addon, content, addon);
	struct shale_dpoint point = {*sx, *sy};
	int x, y;
	wlr_scene_node_coords(&buffer->node, &x, &y);
	/* What passes below a pointer that rests gets nothing. */
	if (shale_toplevel_hiding(content->toplevel) || content->toplevel->slide.active ||
	    (shale_toplevel_scale_animating(content->toplevel) &&
	     !rest_contains(content->toplevel, x + point.x, y + point.y))) {
		return false;
	}
	shale_scene_buffer_unclip_point(buffer, &point);
	*sx = point.x;
	*sy = point.y;
	if (!rounded_box_contains(shale_scene_buffer_get_corner_clip(buffer), content->radius,
				  point)) {
		return false;
	}
	*sx /= content->scale_x;
	*sy /= content->scale_y;
	return content->accepts_input == NULL || content->accepts_input(buffer, sx, sy);
}

void shale_pointer_geometry_changed(struct shale_toplevel *toplevel) {
	if (shale_toplevel_scale_animating(toplevel)) {
		toplevel->server->pointer_lookup_due = true;
	} else {
		shale_pointer_schedule_lookup(toplevel->server);
	}
}

bool shale_toplevel_awaits_size(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_surface *xdg = toplevel->xdg_toplevel->base;
		struct wlr_xdg_toplevel_configure *want = &toplevel->xdg_toplevel->scheduled;
		return xdg->scheduled_serial != xdg->current.configure_serial && want->width > 0 &&
		       (want->width != xdg->geometry.width || want->height != xdg->geometry.height);
	}
	return surface->current.width != toplevel->xwayland_surface->width ||
	       surface->current.height != toplevel->xwayland_surface->height;
}

bool shale_toplevel_settles_at(struct shale_toplevel *top, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(top);
	struct wlr_box box = rest_content_box(top);
	return surface != NULL && wlr_box_contains_point(&box, x, y) &&
	       !shale_toplevel_is_cut_at(top, x, y) &&
	       (shale_toplevel_scale_animating(top) || shale_toplevel_awaits_size(top, surface));
}

bool shale_toplevel_slides_to(struct shale_toplevel *top, double x, double y) {
	return shale_toplevel_scale_animating(top) && rest_contains(top, x, y);
}

struct shale_dpoint shale_toplevel_rest_point(struct shale_toplevel *top, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(top);
	struct wlr_box box = rest_content_box(top);
	struct wlr_box geo = shale_toplevel_content_geometry(top, surface);
	if (rest_contains(top, x, y)) {
		box = rest_filled_box(top, surface);
	}
	return (struct shale_dpoint){x - box.x + geo.x, y - box.y + geo.y};
}

/* Whether the content is where shale_effects_apply_toplevel would put it. */
static bool content_is_placed(struct shale_toplevel *toplevel) {
	if (shale_toplevel_scale_animating(toplevel)) {
		return false;
	}
	struct wlr_box geometry =
	    shale_toplevel_content_geometry(toplevel, shale_toplevel_surface(toplevel));
	struct wlr_box box =
	    box_inset(shale_toplevel_effect_box(toplevel), shale_toplevel_border_width(toplevel));
	return wlr_box_equal(&geometry, &toplevel->placed.geometry) &&
	       box.width == toplevel->placed.box.width && box.height == toplevel->placed.box.height;
}

static void content_committed(struct wl_listener *listener, void *data) {
	const struct wlr_surface *surface = data;
	const struct wlr_surface_state *now = &surface->current;
	struct content_surface *content = wl_container_of(listener, content, commit);
	/* Registered after the scene helper: restore effects after it resets
	 * the destination size and position, including on desynchronized
	 * children. */
	struct shale_toplevel *toplevel = content->toplevel;
	bool kept = content->transform_valid && shale_scene_buffer_kept(content->buffer);
	content->transform_valid = kept;
	/* New pixels in the same form need no effects again. A subsurface can be new or moved. */
	if (!kept || !wl_list_empty(&now->subsurfaces_above) ||
	    !wl_list_empty(&now->subsurfaces_below) || !content_is_placed(toplevel)) {
		shale_effects_apply_toplevel(toplevel);
	}
	if (shale_toplevel_subspace(toplevel) != 0) {
		shale_overview_mark_drawn(toplevel->server, toplevel->id, content->buffer,
					  &surface->buffer_damage);
	}
	shale_pointer_schedule_lookup_if_due(toplevel->server);
}

static void content_client_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct content_surface *content = wl_container_of(listener, content, client_commit);
	shale_resize_handle_commit(content->toplevel, content->surface);
}

struct content_transform_ctx {
	struct shale_toplevel *toplevel;
	struct wlr_surface *surface;
	struct wlr_scene_buffer *buffer;
	int origin_x, origin_y;
	int offset_x, offset_y;
	int dest_w, dest_h;
	int pad_x, pad_y;
	double scale_x, scale_y;
	int radius;
	bool limited;
	struct wlr_box limits; /* from the corner of the tree of the window */
};

/* wlroots gives a surface the largest scale of the monitors that show it, and the frames of the
 * fastest one. A column over the edge is on the monitor with most of it, so for its client that is
 * the only one. The core names it when the row is at rest: while it moves nothing changes. */
static void outputs_update(struct wl_listener *listener, void *data) {
	const struct content_surface *content = wl_container_of(listener, content, outputs_update);
	const struct shale_toplevel *toplevel = content->toplevel;
	const struct shale_server *server = toplevel->server;
	struct wlr_scene_outputs_update_event *event = data;
	if (!shale_toplevel_is_tiled(toplevel) ||
	    !shale_subspace_pans(server, shale_toplevel_subspace(toplevel))) {
		return;
	}
	const struct shale_output *own =
	    shale_monitor_output(server, shale_toplevel_monitor(server, toplevel));
	for (size_t i = 0; own != NULL && i < event->size; i++) {
		if (event->active[i] == own->scene_output) {
			event->active[0] = own->scene_output;
			event->size = 1;
		}
	}
}

void shale_toplevel_tell_monitor(struct shale_toplevel *toplevel) {
	shale_id m = shale_toplevel_monitor(toplevel->server, toplevel);
	if (m != toplevel->told_monitor && toplevel->content_tree != NULL) {
		toplevel->told_monitor = m;
		wlr_scene_node_for_each_buffer(&toplevel->content_tree->node,
					       shale_scene_buffer_tell_outputs, toplevel->server);
	}
}

static struct content_surface *content_surface_get(struct shale_toplevel *toplevel,
						   struct wlr_scene_buffer *buffer,
						   struct wlr_surface *surface) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &content_surface_impl);
	struct content_surface *content;
	if (addon != NULL) {
		return wl_container_of(addon, content, addon);
	}
	/* Crop state must reset before the content commit listener runs. */
	shale_scene_buffer_restore_clip(buffer);
	content = shale_xcalloc(1, sizeof(*content));
	content->toplevel = toplevel;
	content->surface = surface;
	content->buffer = buffer;
	content->accepts_input = buffer->point_accepts_input;
	wlr_addon_init(&content->addon, &buffer->node.addons, NULL, &content_surface_impl);
	content->commit.notify = content_committed;
	wl_signal_add(&surface->events.commit, &content->commit);
	content->outputs_update.notify = outputs_update; /* before the one of wlroots */
	wl_list_insert(&buffer->events.outputs_update.listener_list, &content->outputs_update.link);
	content->client_commit.notify = content_client_committed;
	wl_signal_add(&surface->events.client_commit, &content->client_commit);
	buffer->point_accepts_input = content_accepts_input;
	return content;
}

static void apply_content_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct content_transform_ctx *ctx = data;
	struct wlr_scene_buffer *buffer = ctx->buffer;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL || scene_surface->surface != surface) {
		return;
	}
	struct content_surface *content = content_surface_get(ctx->toplevel, buffer, surface);
	/* Round shared edges, so adjacent child surfaces cannot develop gaps.
	 */
	int x = (int)lround((sx - ctx->offset_x) * ctx->scale_x);
	int y = (int)lround((sy - ctx->offset_y) * ctx->scale_y);
	int width = (int)lround((sx - ctx->offset_x + surface->current.width) * ctx->scale_x) - x;
	int height = (int)lround((sy - ctx->offset_y + surface->current.height) * ctx->scale_y) - y;
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	x += ctx->pad_x;
	y += ctx->pad_y;
	content->scale_x =
	    surface->current.width > 0 ? (double)width / surface->current.width : 1.0;
	content->scale_y =
	    surface->current.height > 0 ? (double)height / surface->current.height : 1.0;
	int parent_x, parent_y;
	wlr_scene_node_coords(&buffer->node.parent->node, &parent_x, &parent_y);
	struct wlr_box box = {ctx->origin_x + x - parent_x, ctx->origin_y + y - parent_y, width,
			      height};
	struct wlr_box clip = {-x, -y, ctx->dest_w, ctx->dest_h}, limits = {0};
	if (ctx->limited) {
		limits = (struct wlr_box){ctx->limits.x - x, ctx->limits.y - y, ctx->limits.width,
					  ctx->limits.height};
	}
	struct wlr_fbox source;
	wlr_surface_get_buffer_source_box(surface, &source);
	/* Focus and animation updates also visit unchanged siblings. Restoring
	 * and reapplying a crop damages the entire buffer even when its final
	 * state is identical. A client commit invalidates this cache because
	 * the scene helper restores native geometry before our listener runs.
	 */
	if (content->transform_valid && buffer->node.x == content->placed.x &&
	    buffer->node.y == content->placed.y && wlr_box_equal(&content->transform_box, &box) &&
	    wlr_box_equal(&content->clip, &clip) && wlr_box_equal(&content->limits, &limits) &&
	    content->limited == ctx->limited && wlr_fbox_equal(&content->source, &source) &&
	    content->transform == surface->current.transform && content->radius == ctx->radius) {
		return;
	}
	if (!wlr_box_equal(&content->transform_box, &box) ||
	    !wlr_box_equal(&content->clip, &clip) || !wlr_box_equal(&content->limits, &limits)) {
		shale_pointer_geometry_changed(ctx->toplevel);
	}
	content->transform_valid = true;
	content->transform_box = box;
	content->clip = clip;
	content->limits = limits;
	content->limited = ctx->limited;
	content->source = source;
	content->transform = surface->current.transform;
	content->radius = ctx->radius;
	wlr_scene_buffer_set_transform(buffer, surface->current.transform);
	pixman_region32_t opaque;
	pixman_region32_init(&opaque);
	wlr_region_scale_xy(&opaque, &surface->opaque_region, (float)content->scale_x,
			    (float)content->scale_y);
	shale_scene_buffer_place(
	    buffer,
	    &(struct shale_whole_buffer){
		.box = box,
		.source = source,
		.corners = shale_toplevel_content_corners(ctx->toplevel, ctx->radius)},
	    &opaque, &clip, ctx->limited ? &limits : NULL);
	pixman_region32_fini(&opaque);
	content->placed = (struct shale_ipoint){buffer->node.x, buffer->node.y};
}

/* The iterators of wlroots skip a hidden window, which has a card in the Overview, and a subsurface
 * that is not mapped yet, whose first commit needs the listener. Popups have root surfaces of their
 * own and stay outside. */
static void apply_content_node(struct content_transform_ctx *ctx, struct wlr_scene_node *node) {
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			apply_content_node(ctx, child);
		}
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		ctx->buffer = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *scene = wlr_scene_surface_try_from_buffer(ctx->buffer);
		if (scene != NULL && wlr_surface_get_root_surface(scene->surface) == ctx->surface) {
			content_surface_get(ctx->toplevel, ctx->buffer, scene->surface);
		}
		wlr_surface_for_each_surface(ctx->surface, apply_content_surface, ctx);
	}
}

/* A fullscreen client that draws less than its box shows nothing of what is behind it. The black
 * comes when the client has answered, so one that is about to fill the box does not flash. Returns
 * whether the next commit has to look again. */
static bool backdrop_update(struct shale_toplevel *toplevel, struct wlr_surface *surface,
			    struct shale_isize box) {
	if (toplevel->resize.waits) {
		return false; /* the picture stands, and this with it */
	}
	struct wlr_box geo = shale_toplevel_content_geometry(toplevel, surface);
	bool small = shale_toplevel_is_fullscreen(toplevel) &&
		     !shale_toplevel_scale_animating(toplevel) &&
		     (geo.width < box.width || geo.height < box.height);
	bool waits = small && shale_toplevel_awaits_size(toplevel, surface);
	if (small && !waits && toplevel->backdrop == NULL) {
		toplevel->backdrop =
		    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, (float[4]){0});
		wlr_scene_node_lower_to_bottom(&toplevel->backdrop->node);
		if (toplevel->content_tree != NULL) { /* over the blur and the shadow */
			wlr_scene_node_place_below(&toplevel->backdrop->node,
						   &toplevel->content_tree->node);
		}
		shale_toplevel_fade_backdrop(toplevel);
	}
	if (toplevel->backdrop != NULL) {
		struct wlr_scene_node *node = &toplevel->backdrop->node;
		fx_rect_place(toplevel->backdrop, (struct wlr_box){0, 0, box.width, box.height});
		wlr_scene_node_set_enabled(node, small && (!waits || node->enabled));
	}
	return waits;
}

/* The size of the picture that is there. A browser has its new geometry before the picture of that
 * size, which can be in a subsurface. Less than the last picture is a new one with its shadow. */
static struct shale_isize picture_size(struct wlr_surface *surface, struct wlr_box geo,
				       struct shale_isize last) {
	struct wlr_box all;
	wlr_surface_get_extents(surface, &all);
	const bool is_last = all.width >= last.width && all.height >= last.height;
	return (struct shale_isize){max_int(geo.width, is_last ? last.width : 0),
				    max_int(geo.height, is_last ? last.height : 0)};
}

static void apply_content(struct shale_toplevel *toplevel, struct shale_ipoint position, int dest_w,
			  int dest_h, bool keep_pad) {
	apply_limits(toplevel, position);
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL) {
		return;
	}
	struct wlr_box geo = shale_toplevel_content_geometry(toplevel, surface);
	if (geo.width <= 0 || geo.height <= 0) {
		return;
	}
	/* A client that has another size than its box is centered when smaller and cut when larger,
	 * never stretched. Only a window that comes or goes is a smaller picture of itself, and one
	 * that gets smaller can start as a larger one: it covers the box, from the middle. */
	bool animating = shale_toplevel_scale_animating(toplevel);
	struct shale_isize full = {dest_w, dest_h};
	bool zooms = animating && toplevel->anim.full.width > 0;
	if (zooms) {
		const int borders = 2 * shale_toplevel_border_width(toplevel);
		full.width = positive_or_one(toplevel->anim.full.width - borders);
		full.height = positive_or_one(toplevel->anim.full.height - borders);
	}
	double scale_x = (double)dest_w / full.width, scale_y = (double)dest_h / full.height;
	const bool covers = animating && !zooms && toplevel->anim.covers;
	struct shale_ipoint over = {0, 0};
	struct shale_isize picture = {geo.width, geo.height};
	bool waits_for_new = false;
	if (covers) { /* a picture that has not its new size yet is larger, and is cut */
		picture = picture_size(surface, geo, toplevel->anim.last);
		const int borders = 2 * shale_toplevel_border_width(toplevel);
		const struct shale_isize to = {toplevel->anim.box_to.width - borders,
					       toplevel->anim.box_to.height - borders};
		full.width = max_int(to.width, picture.width);
		full.height = max_int(to.height, picture.height);
		waits_for_new = (full.width > to.width || full.height > to.height) &&
				full.width == toplevel->anim.last.width &&
				full.height == toplevel->anim.last.height;
		const double x = fmax(1, (double)dest_w / full.width);
		const double y = fmax(1, (double)dest_h / full.height);
		scale_x = scale_y = fmax(x, y);
		over.x = (int)lround(full.width * (scale_x - x) / 2);
		over.y = (int)lround(full.height * (scale_y - y) / 2);
	}
	struct content_transform_ctx ctx = {
	    .toplevel = toplevel,
	    .surface = surface,
	    .offset_x = geo.x,
	    .offset_y = geo.y,
	    .dest_w = dest_w,
	    .dest_h = dest_h,
	    .pad_x = (int)lround(rest_pad(picture.width, full.width) * scale_x),
	    .pad_y = (int)lround(rest_pad(picture.height, full.height) * scale_y),
	    .scale_x = scale_x,
	    .scale_y = scale_y,
	    .radius = clamp_corner_radius(shale_toplevel_effective_corner_radius(toplevel),
					  (struct shale_isize){dest_w, dest_h}),
	};
	ctx.limited = fx_tree_get_limits(toplevel->scene_tree, &ctx.limits);
	bool held = false;
	keep_pad |= animating && !zooms && !covers;
	if (keep_pad && ctx.pad_x > toplevel->content_pad_x) {
		ctx.pad_x = toplevel->content_pad_x;
		held = true;
	}
	if (keep_pad && ctx.pad_y > toplevel->content_pad_y) {
		ctx.pad_y = toplevel->content_pad_y;
		held = true;
	}
	bool waits = backdrop_update(toplevel, surface, (struct shale_isize){dest_w, dest_h});
	toplevel->placed.geometry = geo;
	toplevel->placed.box = animating || held || waits ? (struct shale_isize){0}
							  : (struct shale_isize){dest_w, dest_h};
	toplevel->content_pad_x = ctx.pad_x;
	toplevel->content_pad_y = ctx.pad_y;
	ctx.pad_x -= over.x;
	ctx.pad_y -= over.y;
	wlr_scene_node_coords(&toplevel->scene_tree->node, &ctx.origin_x, &ctx.origin_y);
	/* At each commit wlroots puts the buffer of the window at 0,0 of its tree, and that tree at
	 * the negative offset of the geometry. So the padding is up here, and the buffer stays
	 * there. */
	if (toplevel->content_tree != NULL) {
		int x = ctx.pad_x - (int)lround(geo.x * ctx.scale_x);
		int y = ctx.pad_y - (int)lround(geo.y * ctx.scale_y);
		wlr_scene_node_set_position(&toplevel->content_tree->node, geo.x + (x > 0 ? x : 0),
					    geo.y + (y > 0 ? y : 0));
	}
	apply_content_node(&ctx, &toplevel->scene_tree->node);
	if (animating && !zooms && !covers) {
		shale_toplevel_place_picture(
		    toplevel, (struct shale_isize){dest_w, dest_h},
		    (struct shale_isize){ctx.pad_x + geo.width, ctx.pad_y + geo.height},
		    ctx.limited ? &ctx.limits : NULL, ctx.radius);
	} else if (covers) {
		shale_toplevel_place_cover(toplevel, (struct shale_isize){dest_w, dest_h},
					   !waits_for_new, ctx.limited ? &ctx.limits : NULL,
					   ctx.radius);
	} else {
		shale_toplevel_drop_picture(toplevel);
	}
	shale_popups_update(toplevel->server);
	shale_input_method_update_popups(toplevel->server);
}

/* keep_pad: old content that waits for the client does not jump to the middle of a larger box. */
void shale_toplevel_apply_content(struct shale_toplevel *toplevel, int dest_w, int dest_h,
				  bool keep_pad) {
	if (toplevel != NULL && toplevel->scene_tree != NULL) {
		apply_content(toplevel, position_of(toplevel), dest_w, dest_h, keep_pad);
	}
}

void shale_toplevel_apply_content_for(struct shale_toplevel *toplevel, struct shale_ipoint position,
				      int dest_w, int dest_h) {
	position.x += toplevel->slide.x;
	position.y += toplevel->slide.y;
	apply_content(toplevel, position, dest_w, dest_h, false);
}

/* Clips the content to its new box at once: the client can take a while to draw the new size. */
void shale_toplevel_place_content(struct shale_toplevel *toplevel, struct wlr_box content) {
	shale_toplevel_set_position(toplevel, content.x, content.y);
	if (!shale_toplevel_scale_animating(toplevel)) {
		shale_toplevel_apply_content(toplevel, content.width, content.height, true);
	}
}

static int clamp_corner_radius(int radius, struct shale_isize size) {
	if (radius < 0) {
		return 0;
	}
	if (radius > size.width / 2) {
		radius = size.width / 2;
	}
	if (radius > size.height / 2) {
		radius = size.height / 2;
	}
	return radius;
}
