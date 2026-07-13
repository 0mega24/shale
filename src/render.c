#include <pixman.h>
#include <time.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

#include "shale.h"

static void count_scene_buffer(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	uint64_t *count = data;
	(void)buffer;
	(void)sx;
	(void)sy;
	(*count)++;
}

struct effect_regions {
	pixman_region32_t corner;
	pixman_region32_t blur;
	pixman_region32_t shadow;
	pixman_region32_t animation;
	struct wlr_box output_box;
};

static bool animation_enabled(struct shale_animation_effect animation) {
	return animation.window_open > 0 ||
		animation.window_close > 0 ||
		animation.move > 0 ||
		animation.resize > 0 ||
		animation.workspace > 0;
}

static void add_box_region(pixman_region32_t *region,
		struct wlr_box output_box, struct wlr_box box) {
	int x1 = box.x - output_box.x;
	int y1 = box.y - output_box.y;
	int x2 = x1 + box.width;
	int y2 = y1 + box.height;
	if (x1 < 0) {
		x1 = 0;
	}
	if (y1 < 0) {
		y1 = 0;
	}
	if (x2 > output_box.width) {
		x2 = output_box.width;
	}
	if (y2 > output_box.height) {
		y2 = output_box.height;
	}
	if (x2 <= x1 || y2 <= y1) {
		return;
	}
	pixman_region32_union_rect(region, region, x1, y1, x2 - x1, y2 - y1);
}

static bool toplevel_visible_on_output(struct shale_toplevel *toplevel,
		struct effect_regions *regions) {
	return toplevel != NULL &&
		toplevel->node != NULL &&
		toplevel->scene_tree != NULL &&
		toplevel->scene_tree->node.enabled &&
		(toplevel->node->flags & NODE_FLAG_HIDDEN) == 0 &&
		toplevel->node->rectangle.width > 0 &&
		toplevel->node->rectangle.height > 0 &&
		toplevel->node->rectangle.x < regions->output_box.x + regions->output_box.width &&
		toplevel->node->rectangle.x + toplevel->node->rectangle.width > regions->output_box.x &&
		toplevel->node->rectangle.y < regions->output_box.y + regions->output_box.height &&
		toplevel->node->rectangle.y + toplevel->node->rectangle.height > regions->output_box.y;
}

static void collect_toplevel_regions(struct shale_server *server,
		struct shale_toplevel *toplevel, struct effect_regions *regions) {
	if (!toplevel_visible_on_output(toplevel, regions)) {
		return;
	}
	struct shale_node *n = toplevel->node;
	if (n->state == NODE_FULLSCREEN) {
		return;
	}
	struct wlr_box box = n->rectangle;
	if (shale_node_effective_corner_radius(server, n) > 0) {
		add_box_region(&regions->corner, regions->output_box, box);
	}
	if (shale_node_effective_blur(server, n)) {
		add_box_region(&regions->blur, regions->output_box, box);
	}
	struct shale_shadow_effect shadow = shale_node_effective_shadow(server, n);
	if (shadow.enabled) {
		struct wlr_box shadow_box = {
			.x = box.x + shadow.offset_x - shadow.radius,
			.y = box.y + shadow.offset_y - shadow.radius,
			.width = box.width + shadow.radius * 2,
			.height = box.height + shadow.radius * 2,
		};
		add_box_region(&regions->shadow, regions->output_box, shadow_box);
	}
	if (animation_enabled(shale_node_effective_animation(server, n))) {
		add_box_region(&regions->animation, regions->output_box, box);
	}
}

static void collect_node_regions(struct shale_server *server,
		struct shale_node *n, struct effect_regions *regions) {
	if (n == NULL) {
		return;
	}
	if (shale_is_leaf(n)) {
		collect_toplevel_regions(server, n->client, regions);
		return;
	}
	collect_node_regions(server, n->first_child, regions);
	collect_node_regions(server, n->second_child, regions);
}

static void collect_effect_regions(struct shale_server *server,
		struct shale_output *output, struct effect_regions *regions) {
	regions->output_box = output->monitor != NULL ?
		output->monitor->rectangle :
		(struct wlr_box){0, 0, output->wlr_output->width, output->wlr_output->height};

	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			collect_node_regions(server, d->root, regions);
		}
	}

	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		collect_toplevel_regions(server, entry->toplevel, regions);
	}

	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		collect_toplevel_regions(server, scratch->toplevel, regions);
	}
}

static bool region_damaged(pixman_region32_t *effect,
		pixman_region32_t *damage) {
	if (!pixman_region32_not_empty(effect) || !pixman_region32_not_empty(damage)) {
		return false;
	}
	pixman_region32_t intersection;
	pixman_region32_init(&intersection);
	pixman_region32_intersect(&intersection, effect, damage);
	bool damaged = pixman_region32_not_empty(&intersection);
	pixman_region32_fini(&intersection);
	return damaged;
}

static void account_effect_damage(struct shale_server *server,
		pixman_region32_t *damage, struct effect_regions *regions) {
	if (region_damaged(&regions->corner, damage)) {
		server->render_corner_damage_runs++;
	} else {
		server->render_corner_damage_skips++;
	}
	if (region_damaged(&regions->blur, damage)) {
		server->render_blur_damage_runs++;
	} else {
		server->render_blur_damage_skips++;
	}
	if (region_damaged(&regions->shadow, damage)) {
		server->render_shadow_damage_runs++;
	} else {
		server->render_shadow_damage_skips++;
	}
	if (region_damaged(&regions->animation, damage)) {
		server->render_animation_damage_runs++;
	} else {
		server->render_animation_damage_skips++;
	}
}

void shale_render_output_frame(struct shale_output *output) {
	struct shale_server *server = output->server;
	struct wlr_scene_output *scene_output = wlr_scene_get_scene_output(
		server->scene, output->wlr_output);

	uint64_t buffer_count = 0;
	wlr_scene_output_for_each_buffer(scene_output, count_scene_buffer, &buffer_count);
	server->render_scene_last_buffers = buffer_count;
	server->render_scene_total_buffers += buffer_count;
	if (buffer_count > server->render_scene_max_buffers) {
		server->render_scene_max_buffers = buffer_count;
	}

	uint64_t damage_rects = pixman_region32_n_rects(&scene_output->damage_ring.current);
	server->render_scene_last_damage_rects = damage_rects;
	if (damage_rects > 0) {
		server->render_scene_damage_frames++;
		if (damage_rects > server->render_scene_max_damage_rects) {
			server->render_scene_max_damage_rects = damage_rects;
		}
	} else {
		server->render_scene_empty_damage_frames++;
	}

	struct effect_regions regions;
	pixman_region32_init(&regions.corner);
	pixman_region32_init(&regions.blur);
	pixman_region32_init(&regions.shadow);
	pixman_region32_init(&regions.animation);
	collect_effect_regions(server, output, &regions);
	account_effect_damage(server, &scene_output->damage_ring.current, &regions);
	pixman_region32_fini(&regions.corner);
	pixman_region32_fini(&regions.blur);
	pixman_region32_fini(&regions.shadow);
	pixman_region32_fini(&regions.animation);

	server->render_frames++;
	struct wlr_scene_timer timer = {0};
	struct wlr_scene_output_state_options options = {0};
	struct wlr_scene_output_state_options *options_ptr = NULL;
	if (server->render_timer != NULL) {
		timer.render_timer = server->render_timer;
		options.timer = &timer;
		options_ptr = &options;
	}

	if (wlr_scene_output_commit(scene_output, options_ptr)) {
		server->render_scene_commits++;
	} else {
		server->render_scene_commit_failures++;
	}

	if (server->render_timer != NULL) {
		int64_t duration = wlr_scene_timer_get_duration_ns(&timer);
		if (duration >= 0) {
			server->render_scene_last_duration_ns = (uint64_t)duration;
			server->render_scene_total_duration_ns += (uint64_t)duration;
			server->render_scene_timer_samples++;
		}
		wlr_scene_timer_finish(&timer);
	}

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
}
