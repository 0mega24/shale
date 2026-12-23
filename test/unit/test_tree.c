// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/xwayland.h>

#include "ipc/ipc.h"
#include "lines.h"
#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)
#define REQUIRE(cond)                                                                              \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
			return;                                                                    \
		}                                                                                  \
	} while (0)

struct close_test_buffer {
	struct wlr_buffer base;
};

static void close_test_buffer_destroy(struct wlr_buffer *buffer) {
	struct close_test_buffer *test = wl_container_of(buffer, test, base);
	wlr_buffer_finish(buffer);
	free(test);
}

static const struct wlr_buffer_impl close_test_buffer_impl = {
    .destroy = close_test_buffer_destroy,
};

static struct wlr_buffer *close_test_buffer_create(int width, int height) {
	struct close_test_buffer *test = calloc(1, sizeof(*test));
	wlr_buffer_init(&test->base, &close_test_buffer_impl, width, height);
	return &test->base;
}

static void setup_server(struct shale_server *server, int w, int h);
static void teardown_server(struct shale_server *server);

/* A leaf of the tree of d, in the order of the tree. */
static struct shale_part leaf(struct shale_server *server, struct shale_subspace *d, int number) {
	shale_for_each_part(part, server, d) {
		if (number-- == 0) {
			return part;
		}
	}
	return (struct shale_part){0};
}

static struct wlr_box leaf_box(struct shale_server *server, struct shale_subspace *d, int number) {
	return shale_part_rect(server, leaf(server, d, number));
}

static struct shale_feedback *find_feedback(struct shale_server *server, shale_id id) {
	struct shale_feedback *feedback;
	wl_list_for_each(feedback, &server->feedbacks, link) {
		if (feedback->id == id) {
			return feedback;
		}
	}
	return NULL;
}

static void set_monocle(struct shale_server *server, bool monocle) {
	shale_core_subspace_set_layout(&server->model, server->mon->subspace->id,
				       monocle ? SHALE_LAYOUT_MONOCLE : SHALE_LAYOUT_TREE);
}

/* A server with a scene, effect layers and animation profiles. */
static void setup_anim_server(struct shale_server *server, int w, int h) {
	setup_server(server, w, h);
	wl_list_init(&server->rules.rules);
	server->scene = wlr_scene_create();
	CHECK(server->scene != NULL);
	CHECK(shale_fx_scene_init(server));
}

static void teardown_anim_server(struct shale_server *server) {
	teardown_server(server); /* first: it checks what is drawn */
	wlr_scene_node_destroy(&server->scene->tree.node);
}

/* A tiled window on d. It is on the stack of the test, which ends before the server. */
static struct shale_toplevel *add_tiled(struct shale_server *server, struct shale_toplevel *top,
					struct shale_subspace *d) {
	*top = (struct shale_toplevel){.server = server};
	top->scene_tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_TILED_NORMAL));
	top->content_tree = wlr_scene_tree_create(top->scene_tree);
	shale_tree_insert_toplevel_on_subspace(server, top, d);
	CHECK(top->state == NODE_TILED); /* else it had no room */
	return top;
}

static void add_floating_at(struct shale_server *server, struct shale_toplevel *top,
			    struct shale_subspace *d, struct wlr_box box) {
	*top = (struct shale_toplevel){.server = server};
	top->scene_tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_TILED_NORMAL));
	top->content_tree = wlr_scene_tree_create(top->scene_tree);
	CHECK(shale_tree_add_floating_toplevel_on_subspace(server, top, d, box, false));
}

static struct shale_toplevel *add_floating(struct shale_server *server, struct shale_toplevel *top,
					   struct shale_subspace *d) {
	add_tiled(server, top, d);
	CHECK(shale_tree_float_toplevel(server, top));
	return top;
}

static void test_swap_clients_animates_from_previous_locations(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);
	struct shale_toplevel a, b;
	add_tiled(&server, &a, server.mon->subspace);
	add_tiled(&server, &b, server.mon->subspace);
	struct wlr_box left = a.box, right = b.box;
	a.anim = b.anim = (struct shale_animation_state){0};
	a.last_outer_box = left;
	b.last_outer_box = right;

	shale_tree_swap(&server, shale_toplevel_part(&a), shale_toplevel_part(&b));

	CHECK(leaf(&server, server.mon->subspace, 1).id == a.id);
	CHECK(wlr_box_equal(&a.box, &right));
	CHECK(wlr_box_equal(&b.box, &left));
	CHECK(a.anim.active && b.anim.active);
	CHECK(a.anim.box_from.x == left.x && a.anim.box_to.x == right.x);
	CHECK(b.anim.box_from.x == right.x && b.anim.box_to.x == left.x);
	teardown_anim_server(&server);
}

/* shale-2jy: a show with no animation cancels a hide that is still running. */
static void test_instant_show_cancels_running_hide(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);

	struct shale_toplevel t;
	add_tiled(&server, &t, server.mon->subspace);
	t.last_outer_box = t.box;
	t.has_outer_box = true;
	t.anim = (struct shale_animation_state){0};

	struct wlr_scene_buffer *buffer = wlr_scene_buffer_create(t.scene_tree, NULL);
	CHECK(buffer != NULL);

	shale_toplevel_set_visible(&t, false);
	CHECK(shale_toplevel_hiding(&t) && t.scene_tree->node.enabled);
	wlr_scene_buffer_set_opacity(buffer, 0.4f); /* a hide tick in mid-fade */
	shale_config_set(&server, "animation.profile", "none");
	shale_toplevel_set_visible(&t, true);
	CHECK(t.scene_tree->node.enabled);
	CHECK(!t.anim.active);
	CHECK(t.anim.on_complete == NULL);
	CHECK(buffer->opacity == (float)shale_toplevel_effective_opacity(&t));

	teardown_anim_server(&server);
}

static void test_tiled_drop_box_uses_five_sway_zones(void) {
	struct wlr_box target = {10, 20, 100, 100};
	struct wlr_box preview;

	CHECK(shale_tiled_drop_box(target, 60, 70, &preview) == SHALE_DROP_CENTER);
	CHECK(preview.x == 40 && preview.y == 50);
	CHECK(preview.width == 40 && preview.height == 40);

	CHECK(shale_tiled_drop_box(target, 60, 25, &preview) == SHALE_DROP_NORTH);
	CHECK(preview.x == 10 && preview.y == 20);
	CHECK(preview.width == 100 && preview.height == 30);

	CHECK(shale_tiled_drop_box(target, 105, 70, &preview) == SHALE_DROP_EAST);
	CHECK(preview.x == 80 && preview.width == 30);
	CHECK(shale_tiled_drop_box(target, 60, 115, &preview) == SHALE_DROP_SOUTH);
	CHECK(preview.y == 90 && preview.height == 30);
	CHECK(shale_tiled_drop_box(target, 15, 70, &preview) == SHALE_DROP_WEST);
	CHECK(preview.x == 10 && preview.width == 30);
}

static void test_edge_drop_animates_to_the_new_side(void) {
	struct shale_server server;
	setup_anim_server(&server, 400, 300);
	struct shale_toplevel a, target, moving;
	add_tiled(&server, &a, server.mon->subspace);
	add_tiled(&server, &target, server.mon->subspace);
	add_tiled(&server, &moving, server.mon->subspace);
	struct wlr_box from = moving.box;
	moving.anim = (struct shale_animation_state){0};
	moving.last_outer_box = from;

	CHECK(shale_tree_can_move_toplevel_to_edge(&server, &moving, &a, SHALE_DROP_NORTH));
	CHECK(shale_tree_drop_toplevel(&server, &moving, &a, SHALE_DROP_NORTH));
	CHECK(leaf(&server, server.mon->subspace, 0).id == moving.id);
	CHECK(leaf(&server, server.mon->subspace, 1).id == a.id);
	CHECK(moving.box.x == a.box.x && moving.box.y < a.box.y);
	CHECK(moving.anim.active && wlr_box_equal(&moving.anim.box_from, &from));
	CHECK(wlr_box_equal(&moving.anim.box_to, &moving.box));
	/* It is there already. */
	CHECK(!shale_tree_can_move_toplevel_to_edge(&server, &moving, &a, SHALE_DROP_NORTH));
	CHECK(!shale_tree_drop_toplevel(&server, &moving, &a, SHALE_DROP_NORTH));
	teardown_anim_server(&server);
}

static void test_tiled_move_preview_fades_and_moves_independently(void) {
	struct shale_server server = {0};
	server.scene = wlr_scene_create();
	float transparent[4] = {0};
	server.tiled_move_preview = wlr_scene_rect_create(&server.scene->tree, 1, 1, transparent);
	memcpy(server.tiled_move_preview_color, (float[4]){0.2f, 0.4f, 0.6f, 0.8f},
	       sizeof(server.tiled_move_preview_color));
	server.tiled_move_preview_fade_anim = (struct shale_animation_state){
	    .active = true,
	    .start_ms = 100,
	    .duration_ms = 100,
	    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
	    .tracks = SHALE_ANIM_TRACK_OPACITY,
	    .opacity_from = 0.0,
	    .opacity_to = 1.0,
	};
	server.tiled_move_preview_box = (struct wlr_box){0, 10, 10, 20};

	CHECK(shale_tiled_move_preview_tick(&server, 150));
	CHECK(server.tiled_move_preview->node.x == 0);
	CHECK(server.tiled_move_preview->node.y == 10);
	CHECK(server.tiled_move_preview->width == 10);
	CHECK(server.tiled_move_preview->height == 20);
	CHECK(server.tiled_move_preview->color[3] > 0.39f &&
	      server.tiled_move_preview->color[3] < 0.41f);
	CHECK(!shale_tiled_move_preview_tick(&server, 200));
	CHECK(!server.tiled_move_preview_fade_anim.active);

	server.tiled_move_preview_anim = (struct shale_animation_state){
	    .active = true,
	    .start_ms = 200,
	    .duration_ms = 100,
	    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
	    .tracks = SHALE_ANIM_TRACK_SCALE,
	    .box_from = {0, 10, 10, 20},
	    .box_to = {100, 30, 30, 40},
	};
	CHECK(shale_tiled_move_preview_tick(&server, 250));
	CHECK(server.tiled_move_preview->node.x == 50);
	CHECK(server.tiled_move_preview->node.y == 20);
	CHECK(server.tiled_move_preview->width == 20);
	CHECK(server.tiled_move_preview->height == 30);
	CHECK(server.tiled_move_preview->color[3] > 0.79f &&
	      server.tiled_move_preview->color[3] < 0.81f);
	CHECK(!shale_tiled_move_preview_tick(&server, 300));
	CHECK(!server.tiled_move_preview_anim.active);
	CHECK(server.tiled_move_preview->node.x == 100);
	CHECK(server.tiled_move_preview->color[3] > 0.79f &&
	      server.tiled_move_preview->color[3] < 0.81f);
	server.grabbed_toplevel = (struct shale_toplevel *)(uintptr_t)1;
	server.cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	shale_reset_cursor_mode(&server);
	CHECK(server.grabbed_toplevel == NULL);
	CHECK(server.tiled_move_preview == NULL);
	wlr_scene_node_destroy(&server.scene->tree.node);
}

static void test_empty_subspace_preview_is_centered_and_scaled(void) {
	struct wlr_box preview =
	    shale_tiled_empty_drop_box((struct wlr_box){100, 50, 1000, 500}, 0.72);
	CHECK(preview.x == 240);
	CHECK(preview.y == 120);
	CHECK(preview.width == 720);
	CHECK(preview.height == 360);

	preview = shale_tiled_empty_drop_box((struct wlr_box){0, 0, 100, 100}, 2.0);
	CHECK(preview.x == 0 && preview.y == 0);
	CHECK(preview.width == 100 && preview.height == 100);
}

static void teardown_server(struct shale_server *server) {
	CHECK(shale_model_check(server));
	shale_anim_profile_store_finish(server);
	shale_placement_finish(server);
	shale_config_finish(server);
}

static void setup_no_monitor(struct shale_server *server) {
	*server = (struct shale_server){0};
	shale_config_init(server);
	shale_monitor_profile_store_init(server);
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->popups);
	wl_list_init(&server->outputs);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
	shale_scratchpad_init(server);
	shale_anim_profile_store_init(server);
	shale_placement_init(server);
	set_lines(server, "1 A,any; 2 B,any; 3 C,any; other A,any");
}

/* With the monitor A. */
static void setup_server(struct shale_server *server, int w, int h) {
	static struct shale_output output;
	output = (struct shale_output){0};
	setup_no_monitor(server);
	shale_monitor_bind_output(server, &output, "A", (struct wlr_box){0, 0, w, h});
}

/* The border-rect helper skips empty slots and clears the ones it destroys. */
static void test_border_rects_apply(void) {
	struct wlr_scene *scene = wlr_scene_create();
	const float color[4] = {0};
	struct wlr_scene_rect *edges[4] = {0};
	struct wlr_scene_rect *corners[4] = {0};
	edges[0] = wlr_scene_rect_create(&scene->tree, 1, 1, color);
	edges[1] = wlr_scene_rect_create(&scene->tree, 1, 1, color);
	corners[3] = wlr_scene_rect_create(&scene->tree, 1, 1, color);

	shale_border_rects_apply(edges, corners, SHALE_RECTS_HIDE);
	CHECK(!edges[0]->node.enabled && !edges[1]->node.enabled && !corners[3]->node.enabled);
	shale_border_rects_apply(edges, corners, SHALE_RECTS_SHOW);
	CHECK(edges[0]->node.enabled && edges[1]->node.enabled && corners[3]->node.enabled);
	shale_border_rects_apply(edges, corners, SHALE_RECTS_DESTROY);
	CHECK(edges[0] == NULL && edges[1] == NULL && corners[3] == NULL);
	CHECK(wl_list_empty(&scene->tree.children));
	wlr_scene_node_destroy(&scene->tree.node);
}

static void test_fx_scene_layer_order(void) {
	struct shale_server server = {0};
	server.scene = wlr_scene_create();
	CHECK(server.scene != NULL);
	CHECK(shale_fx_scene_init(&server));

	int layer = 0;
	struct wlr_scene_node *node;
	wl_list_for_each(node, &server.scene->tree.children, link) {
		CHECK(layer < SHALE_FX_LAYER_COUNT);
		if (layer < SHALE_FX_LAYER_COUNT) {
			CHECK(node == &server.fx_layers[layer]->node);
		}
		layer++;
	}
	CHECK(layer == SHALE_FX_LAYER_COUNT);
	wlr_scene_node_destroy(&server.scene->tree.node);
}

static void test_fx_blur_precedes_window_content(void) {
	struct shale_server server = {0};
	server.scene = wlr_scene_create();
	CHECK(server.scene != NULL);
	CHECK(shale_fx_scene_init(&server));

	struct shale_toplevel toplevel = {.server = &server};
	toplevel.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	CHECK(toplevel.scene_tree != NULL);
	CHECK(shale_fx_blur_toplevel_create(&toplevel));
	toplevel.content_tree = wlr_scene_tree_create(toplevel.scene_tree);
	CHECK(toplevel.content_tree != NULL);

	struct wlr_scene_node *first =
	    wl_container_of(toplevel.scene_tree->children.next, first, link);
	struct wlr_scene_node *second = wl_container_of(first->link.next, second, link);
	CHECK(first == &toplevel.blur->node);
	CHECK(second == &toplevel.content_tree->node);
	CHECK(second->link.next == &toplevel.scene_tree->children);

	shale_config_init(&server);
	shale_config_set(&server, "blur.enabled", "true");
	shale_config_set(&server, "blur.xray", "true");
	toplevel.rule_effects =
	    (struct shale_rule_effects){.blur = true, .opacity_set = true, .opacity = .5};
	toplevel.scratchpad_box = (struct wlr_box){0, 0, 100, 100};
	shale_fx_blur_toplevel_update(&toplevel);
	CHECK(toplevel.blur->node.enabled);
	CHECK(toplevel.blur->should_only_blur_bottom_layer);
	CHECK(toplevel.blur->strength == 1.0f);
	CHECK(toplevel.blur->alpha == .5f);
	shale_config_set(&server, "blur.strength", "7");
	shale_fx_blur_configure(&server);
	shale_fx_blur_toplevel_update(&toplevel);
	/* Strength is folded into the global kernel (SceneFX's own reduction
	 * of 3 passes x radius 5 at 0.7) so the node stays on the cached
	 * full-strength path. */
	CHECK(toplevel.blur->strength == 1.0f);
	CHECK(toplevel.blur->alpha == .5f);
	struct blur_data *kernel = &server.scene->WLR_PRIVATE.blur_data;
	CHECK(kernel->num_passes == 3);
	CHECK(fabs(kernel->radius - 3.5f) < 1e-6);
	CHECK(fabs(kernel->brightness - .93f) < 1e-5);
	CHECK(fabs(kernel->saturation - 1.07f) < 1e-5);
	CHECK(fabs(kernel->noise - .014f) < 1e-5);
	shale_config_set(&server, "blur.strength", "-1");
	shale_fx_blur_configure(&server);
	CHECK(kernel->num_passes == 3);
	CHECK(kernel->radius == 5.0f);
	CHECK(fabs(kernel->brightness - .9f) < 1e-5);
	wlr_scene_node_destroy(&server.scene->tree.node);
	shale_config_finish(&server);
}

static void test_blur_cache_preserves_live_backdrops(void) {
	struct shale_server server;
	setup_server(&server, 1280, 800);
	wl_list_init(&server.layer_surfaces);
	shale_config_set(&server, "blur.enabled", "true");
	shale_config_set(&server, "border_width", "0");
	shale_config_set(&server, "blur.tiled_backdrop", "exact");
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	shale_fx_blur_configure(&server);
	struct wl_display *display = wl_display_create();
	struct wlr_backend *backend =
	    wlr_headless_backend_create(wl_display_get_event_loop(display));
	struct wlr_output *wo = wlr_headless_add_output(backend, 1280, 800);
	wo->enabled = true;
	struct shale_output output = {.server = &server, .monitor = server.mon, .wlr_output = wo};
	shale_fx_blur_output_create(&output);
	struct wlr_scene_output *scene_output = wlr_scene_output_create(server.scene, wo);
	struct shale_toplevel top = {.server = &server,
				     .subspace = server.mon->subspace,
				     .box = {40, 40, 200, 160},
				     .rule_effects = {.blur = true}};
	top.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	wlr_scene_node_set_position(&top.scene_tree->node, 40, 40);
	CHECK(shale_fx_blur_toplevel_create(&top));
	wl_list_insert(&server.capture_toplevels, &top.capture_link);
	shale_fx_blur_toplevel_update(&top);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	CHECK(top.blur->should_only_blur_bottom_layer);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	CHECK(top.blur_stats.blocker == NULL);
	CHECK(output.blur_frames == 1);
	/* Commits must not toggle the cache off and back on, damaging a window.
	 */
	pixman_region32_clear(&scene_output->damage_ring.current);
	shale_fx_blur_toplevel_update(&top);
	shale_fx_blur_prepare_output(&output);
	CHECK(!pixman_region32_not_empty(&scene_output->damage_ring.current));
	const float color[] = {1, 0, 0, 1};
	struct wlr_scene_rect *back =
	    wlr_scene_rect_create(shale_fx_layer(&server, SHALE_FX_TILED_BELOW), 20, 20, color);
	wlr_scene_node_set_position(&back->node, 60, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	CHECK(!top.blur->should_only_blur_bottom_layer);
	/* The report names the reason and the node that kept it live. */
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	CHECK(shale_blur_path_is_live(top.blur_stats.path));
	CHECK(top.blur_stats.blocker == &back->node);
	CHECK(top.blur_stats.blocker_layer == SHALE_FX_TILED_BELOW);
	CHECK(strcmp(shale_blur_path_name(top.blur_stats.path), "live:backdrop-in-reach") == 0);
	char *report = ipc_json_blur(&server);
	CHECK(strstr(report, "\"path\":\"live:backdrop-in-reach\"") != NULL);
	CHECK(strstr(report, "\"blocked_by\":\"tiled-below node\"") != NULL);
	CHECK(strstr(report, "\"radius\":5.000") != NULL);
	free(report);
	/* The default wallpaper mode ignores the neighbour within reach. */
	shale_config_set(&server, "blur.tiled_backdrop", "wallpaper");
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	CHECK(top.blur->should_only_blur_bottom_layer);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	CHECK(top.blur_stats.blocker == NULL);
	/* Monocle stacks full-size tiles: content beneath is real backdrop,
	 * so even wallpaper mode takes the exact path there. */
	set_monocle(&server, true);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	CHECK(top.blur_stats.blocker == &back->node);
	set_monocle(&server, false);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	shale_config_set(&server, "blur.tiled_backdrop", "exact");
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	/* Disjoint pixels inside the kernel's sampling margin still need live
	 * blur. */
	wlr_scene_node_set_position(&back->node, 250, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	wlr_scene_node_set_position(&back->node, 700, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	/* Sample padding is measured in output pixels, not logical units. */
	wlr_scene_node_set_position(&back->node, 350, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	wo->scale = .5F;
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	wo->scale = 1;
	wlr_scene_node_set_position(&back->node, 60, 60);
	wlr_scene_node_set_enabled(&back->node, false);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	/* Native buffers and shadows below the window also invalidate
	 * eligibility. */
	struct wlr_buffer *pixels = close_test_buffer_create(20, 20);
	struct wlr_scene_buffer *buffer =
	    wlr_scene_buffer_create(shale_fx_layer(&server, SHALE_FX_TILED_BELOW), pixels);
	wlr_buffer_drop(pixels);
	wlr_scene_node_set_position(&buffer->node, 60, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	wlr_scene_buffer_set_opacity(buffer, 0);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	struct wlr_scene_shadow *shadow = wlr_scene_shadow_create(
	    shale_fx_layer(&server, SHALE_FX_TILED_BELOW), 20, 20, 0, 4, color);
	wlr_scene_node_set_position(&shadow->node, 250, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	wlr_scene_node_set_enabled(&shadow->node, false);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	/* A window's own preceding shadow is part of its live backdrop too. */
	wlr_scene_node_reparent(&shadow->node, top.scene_tree);
	wlr_scene_node_set_position(&shadow->node, -10, -10);
	wlr_scene_node_place_below(&shadow->node, &top.blur->node);
	wlr_scene_node_set_enabled(&shadow->node, true);
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	wlr_scene_node_set_enabled(&shadow->node, false);
	/* Content above this window is not part of its backdrop. */
	wlr_scene_node_set_enabled(&back->node, true);
	wlr_scene_node_reparent(&back->node, shale_fx_layer(&server, SHALE_FX_FLOATING_NORMAL));
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_automatic_cache);
	top.anim.active = true;
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur->should_only_blur_bottom_layer);
	/* The cached picture covers the output, so a tile keeps it while it moves. */
	shale_config_set(&server, "blur.tiled_backdrop", "wallpaper");
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	top.anim.active = false;
	/* A floating window blurs what is below it, in both modes. */
	top.state = NODE_FLOATING;
	wlr_scene_node_reparent(&top.scene_tree->node,
				shale_fx_layer(&server, SHALE_FX_FLOATING_NORMAL));
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	CHECK(top.blur_stats.blocker == &back->node);
	wlr_scene_node_set_position(&back->node, 700, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	top.anim.active = true;
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_ANIMATING);
	top.anim.active = false;
	/* A window in the scratchpad is in no subspace. */
	top.subspace = NULL;
	wlr_scene_node_set_position(&back->node, 60, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	wlr_scene_node_set_position(&back->node, 700, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	top.subspace = server.mon->subspace;
	shale_config_set(&server, "blur.tiled_backdrop", "exact");
	top.rule_effects.blur_xray_set = true;
	top.rule_effects.blur_xray = true;
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur->should_only_blur_bottom_layer);
	CHECK(!top.blur_automatic_cache);
	top.rule_effects.blur_xray = false;
	top.state = NODE_TILED;
	/* A part outside the monitor does not count, unless another monitor shows it. */
	wlr_scene_node_set_position(&top.scene_tree->node, 1200, 40);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	struct shale_monitor right = {.rectangle = {1280, 0, 1280, 800}};
	struct shale_output other = {.server = &server, .monitor = &right};
	wl_list_insert(&server.outputs, &other.link);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT);
	CHECK(!top.blur->should_only_blur_bottom_layer);
	wl_list_init(&server.outputs);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
	teardown_server(&server);
}

static void test_close_snapshot_uses_relative_buffer_coordinates(void) {
	struct shale_server server = {0};
	server.scene = wlr_scene_create();
	CHECK(server.scene != NULL);
	CHECK(shale_fx_scene_init(&server));
	wl_list_init(&server.close_snapshots);
	wl_list_init(&server.outputs);

	struct wlr_scene_tree *source =
	    wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	wlr_scene_node_set_position(&source->node, 100, 50);
	struct wlr_buffer *buffer = close_test_buffer_create(20, 10);
	struct wlr_scene_buffer *source_buffer = wlr_scene_buffer_create(source, buffer);
	wlr_buffer_drop(buffer);
	wlr_scene_node_set_position(&source_buffer->node, 5, 7);
	wlr_scene_buffer_set_corner_radii(source_buffer, corner_radii_all(3));
	shale_scene_buffer_set_corner_clip(source_buffer, &(struct wlr_box){-5, -7, 20, 10},
					   source_buffer->corners);

	CHECK(shale_scene_start_close_snapshot(&server, shale_fx_layer(&server, SHALE_FX_FADE),
					       &source->node, (struct wlr_box){100, 50, 20, 10},
					       (struct wlr_box){100, 50, 10, 5},
					       SHALE_ANIM_TRACK_OPACITY, 1.0, 0.0, 200,
					       (struct shale_curve){.kind = SHALE_CURVE_LINEAR}));
	struct wlr_scene_tree *fade = shale_fx_layer(&server, SHALE_FX_FADE);
	struct wlr_scene_node *snapshot_node =
	    wl_container_of(fade->children.next, snapshot_node, link);
	CHECK(snapshot_node->x == 100);
	CHECK(snapshot_node->y == 50);
	struct wlr_scene_tree *snapshot = wlr_scene_tree_from_node(snapshot_node);
	struct wlr_scene_node *copy_node =
	    wl_container_of(snapshot->children.next, copy_node, link);
	CHECK(copy_node->x == 5);
	CHECK(copy_node->y == 7);
	struct wlr_scene_buffer *copy = wlr_scene_buffer_from_node(copy_node);
	/* Snapshots capture the already-cropped buffer, not a renderer clip. */
	CHECK(copy->dst_width == 15 && copy->dst_height == 3);
	CHECK(wlr_box_empty(&(struct wlr_box){shale_scene_buffer_get_corner_clip(copy).x,
					      shale_scene_buffer_get_corner_clip(copy).y,
					      shale_scene_buffer_get_corner_clip(copy).width,
					      shale_scene_buffer_get_corner_clip(copy).height}));
	/* A partial shared corner stays square with upstream SceneFX. */
	CHECK(copy->corners.top_left == 0);
	shale_scene_close_snapshots_finish(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
}

/* A root with CSD margins and nested, independently committing HiDPI content.
 * Scene helpers run for real, including their commit-time destination resets.
 */
static void init_content_test_surface(struct wlr_surface *surface, int width, int height) {
	*surface = (struct wlr_surface){0};
	surface->mapped = true;
	surface->current.width = width;
	surface->current.height = height;
	surface->current.buffer_width = width * 2;
	surface->current.buffer_height = height * 2;
	surface->current.scale = 2;
	wl_list_init(&surface->current.subsurfaces_above);
	wl_list_init(&surface->current.subsurfaces_below);
	wl_list_init(&surface->current.frame_callback_list);
	wl_list_init(&surface->current_outputs);
	wlr_addon_set_init(&surface->addons);
	wl_signal_init(&surface->events.commit);
	wl_signal_init(&surface->events.destroy);
	pixman_region32_init(&surface->opaque_region);
	pixman_region32_init_rect(&surface->input_region, 0, 0, width, height);
}

static void content_test_toplevel_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, commit);
	shale_effects_apply_toplevel(top);
}

static void test_subsurface_content_transform(void) {
	struct shale_server server;
	setup_server(&server, 100, 100);
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	shale_config_set(&server, "border_width", "0");
	shale_config_set(&server, "corner.radius", "12");
	struct wlr_surface root, child, nested, popup;
	init_content_test_surface(&root, 120, 140);
	init_content_test_surface(&child, 100, 100);
	child.current.viewport.has_src = true;
	child.current.viewport.src = (struct wlr_fbox){5, 7, 80, 60};
	init_content_test_surface(&nested, 40, 30);
	init_content_test_surface(&popup, 20, 20);
	struct wlr_subsurface sub = {.surface = &child};
	sub.current.x = 10;
	sub.current.y = 20;
	wl_list_insert(&root.current.subsurfaces_above, &sub.current.link);
	struct wlr_subsurface sub2 = {.surface = &nested};
	sub2.current.x = 25;
	sub2.current.y = 30;
	wl_list_insert(&child.current.subsurfaces_above, &sub2.current.link);
	struct wlr_xdg_surface xdg = {
	    .surface = &root,
	    .geometry = {10, 20, 100, 100},
	};
	struct wlr_xdg_toplevel xdg_top = {.base = &xdg};
	struct shale_toplevel top = {
	    .server = &server,
	    .subspace = server.mon->subspace,
	    .box = {100, 50, 100, 100},
	    .xdg_toplevel = &xdg_top,
	};
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	wlr_scene_node_set_position(&top.scene_tree->node, 100, 50);
	struct wlr_scene_tree *root_tree = wlr_scene_tree_create(top.scene_tree);
	wlr_scene_node_set_position(&root_tree->node, -10, -20);
	struct wlr_scene_surface *rs = wlr_scene_surface_create(root_tree, &root);
	struct wlr_scene_tree *child_tree = wlr_scene_tree_create(root_tree);
	wlr_scene_node_set_position(&child_tree->node, 10, 20);
	struct wlr_scene_surface *cs = wlr_scene_surface_create(child_tree, &child);
	struct wlr_scene_tree *nested_tree = wlr_scene_tree_create(child_tree);
	wlr_scene_node_set_position(&nested_tree->node, 25, 30);
	struct wlr_scene_surface *ns = wlr_scene_surface_create(nested_tree, &nested);
	struct wlr_scene_surface *ps = wlr_scene_surface_create(top.scene_tree, &popup);
	/* Match the real compositor listener: it applies effects after scene
	 * helpers, before the per-buffer effect/content commit listeners. */
	top.commit.notify = content_test_toplevel_committed;
	wl_signal_add(&root.events.commit, &top.commit);
	/* A scale animation can initialize content before opacity effects. */
	top.anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = SHALE_ANIM_TRACK_SCALE,
	    .duration_ms = 1,
	    .box_from = top.box,
	    .box_to = top.box,
	};
	wl_list_init(&server.layer_surfaces);
	wl_list_init(&server.close_snapshots);
	wl_list_insert(&server.capture_toplevels, &top.capture_link);
	shale_animation_tick(&server);
	shale_effects_apply_toplevel(&top);
	CHECK(cs->buffer->dst_width == 100); /* not the 200 physical pixels */
	CHECK(ns->buffer->dst_width == 40);
	CHECK(cs->buffer->src_box.x == 10 && cs->buffer->src_box.y == 14);
	CHECK(cs->buffer->src_box.width == 160 && cs->buffer->src_box.height == 120);
	CHECK(cs->buffer->corners.top_left == 12);
	CHECK(shale_scene_buffer_get_corner_clip(ns->buffer).x == -25);
	CHECK(shale_scene_buffer_get_corner_clip(ns->buffer).y == -30);
	CHECK(ps->buffer->corners.top_left == 0); /* separate popup root */
	CHECK(rs->buffer->src_box.width == 240);  /* native source is untouched */
	/* An unchanged effects refresh must not damage cropped CSD content.
	 * Observe actual scene damage without requiring a renderer. */
	/* These synthetic surfaces have no Wayland resources for enter/leave
	 * notifications. Keep the real commit helpers, omit output notices. */
	struct wlr_scene_surface *helpers[] = {rs, cs, ns, ps};
	for (size_t i = 0; i < 4; i++) {
		struct wl_list *listeners =
		    &helpers[i]->buffer->events.outputs_update.listener_list;
		while (!wl_list_empty(listeners)) {
			struct wl_list *link = listeners->next;
			wl_list_remove(link);
			wl_list_init(link);
		}
	}
	struct wl_display *display = wl_display_create();
	struct wlr_backend *backend =
	    wlr_headless_backend_create(wl_display_get_event_loop(display));
	struct wlr_output *output = wlr_headless_add_output(backend, 400, 300);
	output->enabled = true;
	struct wlr_scene_output *scene_output = wlr_scene_output_create(server.scene, output);
	/* Repeated client commits and focus/effect updates must not compound
	 * the crop and enlarge a progressively smaller part of the buffer. */
	root.buffer = calloc(1, sizeof(*root.buffer));
	wlr_buffer_init(&root.buffer->base, &close_test_buffer_impl, 240, 280);
	for (int repeat = 0; repeat < 3; repeat++) {
		wl_signal_emit_mutable(&root.events.commit, &root);
		shale_effects_apply_toplevel(&top);
		CHECK(rs->buffer->src_box.x == 20 && rs->buffer->src_box.y == 40);
		CHECK(rs->buffer->src_box.width == 200 && rs->buffer->src_box.height == 200);
		pixman_region32_clear(&scene_output->damage_ring.current);
		shale_effects_apply_toplevel(&top);
		CHECK(!pixman_region32_not_empty(&scene_output->damage_ring.current));
	}
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
	wlr_scene_buffer_set_buffer(rs->buffer, NULL);
	wlr_buffer_drop(&root.buffer->base);
	root.buffer = NULL;
	shale_scene_buffer_restore_clip(rs->buffer);
	double x = 0, y = 0;
	CHECK(!cs->buffer->point_accepts_input(cs->buffer, &x, &y));
	x = 50;
	y = 50;
	CHECK(cs->buffer->point_accepts_input(cs->buffer, &x, &y));
	CHECK(x == 50 && y == 50);

	/* A visual resize scales descendants around the same geometry origin.
	 * Only a scale animation scales content; at rest it keeps its native size (shale-pnd).
	 */
	top.anim.active = true;
	top.anim.tracks = SHALE_ANIM_TRACK_SCALE;
	top.box.width = 50;
	top.box.height = 50;
	top.anim.box_from = top.anim.box_to = top.box;
	shale_effects_apply_toplevel(&top);
	CHECK(cs->buffer->dst_width == 50);
	CHECK(ns->buffer->dst_width == 20);
	int nx, ny;
	wlr_scene_node_coords(&ns->buffer->node, &nx, &ny);
	CHECK(nx == 113 && ny == 65);
	x = 25;
	y = 25;
	CHECK(cs->buffer->point_accepts_input(cs->buffer, &x, &y));
	CHECK(x == 50 && y == 50);
	x = 30;
	y = 35;
	CHECK(rs->buffer->point_accepts_input(rs->buffer, &x, &y));
	CHECK(x == 60 && y == 70); /* CSD offset is already in node position. */
	/* A child commit must not undo the compositor's transform. */
	wl_signal_emit_mutable(&child.events.commit, &child);
	CHECK(cs->buffer->dst_width == 50);
	CHECK(cs->buffer->src_box.width == 160);
	wlr_scene_node_set_position(&ns->buffer->node, 0, 0);
	wl_signal_emit_mutable(&nested.events.commit, &nested);
	CHECK(ns->buffer->dst_width == 20);
	wlr_scene_node_coords(&ns->buffer->node, &nx, &ny);
	CHECK(nx == 113 && ny == 65);
	top.box.width = 100;
	top.box.height = 100;
	top.anim.box_from = top.anim.box_to = top.box;
	shale_effects_apply_toplevel(&top);
	CHECK(cs->buffer->dst_width == 100);
	CHECK(ns->buffer->node.x == 0 && ns->buffer->node.y == 0);
	top.anim = (struct shale_animation_state){0};
	wlr_scene_node_destroy(&server.scene->tree.node);
	struct wlr_surface *surfaces[] = {&root, &child, &nested, &popup};
	for (size_t i = 0; i < 4; i++) {
		pixman_region32_fini(&surfaces[i]->opaque_region);
		pixman_region32_fini(&surfaces[i]->input_region);
	}
	teardown_server(&server);
}

static void test_remove_toplevels_empties_subspace(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 100);
	struct shale_subspace *d = server.mon->subspace;
	struct shale_toplevel a, b, c;
	add_tiled(&server, &a, d);
	add_floating(&server, &b, d);
	add_tiled(&server, &c, d);

	shale_tree_remove_toplevel(&server, &b);
	CHECK(b.id == 0 && b.subspace == NULL);
	shale_placement_focus_subspace(&server, shale_placement_find(&server, "other"));
	shale_tree_remove_toplevel(&server, &c);
	CHECK(shale_core_subspace_find_chosen(&server.model, d->id).id == a.id);
	CHECK(shale_core_subspace_find_root(&server.model, d->id).id == a.id);
	shale_tree_remove_toplevel(&server, &a);
	CHECK(!shale_subspace_shows_tiles(&server, d));
	teardown_anim_server(&server);
}

static struct shale_toplevel *focused_window(struct shale_server *server) {
	return shale_placement_window(server, server->model.now.focus);
}

/* shale-7s4: a subspace switch returns focus to the subspace's last focused window. */
static void test_subspace_switch_skips_closed_and_moved_window(void) {
	struct shale_server server;
	setup_anim_server(&server, 1200, 600);
	struct shale_subspace *d = server.mon->subspace;
	struct shale_subspace *other = shale_placement_find(&server, "other");
	struct shale_toplevel a, b, c;
	add_tiled(&server, &a, d);
	add_tiled(&server, &b, d);
	add_tiled(&server, &c, d);

	shale_placement_focus_window(&a);
	shale_placement_focus_window(&b);
	shale_placement_focus_window(&c);
	shale_placement_focus_subspace(&server, other);
	CHECK(focused_window(&server) == NULL);
	shale_tree_remove_toplevel(&server, &c);
	shale_placement_focus_subspace(&server, d);
	CHECK(focused_window(&server) == &b);

	CHECK(shale_tree_move_toplevel_to_subspace(&server, &b, other));
	CHECK(focused_window(&server) == &a);
	shale_placement_focus_subspace(&server, other);
	CHECK(focused_window(&server) == &b);
	teardown_anim_server(&server);
}

static void test_subspace_switch_prefers_last_focused_floating(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 100);
	struct shale_subspace *d = server.mon->subspace;
	struct shale_subspace *other = shale_placement_find(&server, "other");
	struct shale_toplevel f, g, a;
	add_floating(&server, &f, d);
	add_floating(&server, &g, d);
	add_tiled(&server, &a, d);
	shale_placement_focus_window(&g);
	shale_placement_focus_window(&a);
	shale_placement_focus_window(&f);
	shale_placement_focus_subspace(&server, other);
	shale_placement_focus_subspace(&server, d);
	CHECK(focused_window(&server) == &f);
	shale_tree_set_fullscreen(&server, &g, true); /* it is in front of f */
	CHECK(focused_window(&server) == &g);
	shale_tree_set_fullscreen(&server, &g, false);
	shale_placement_focus_window(&a);
	shale_placement_focus_window(&f);
	shale_tree_remove_toplevel(&server, &f);
	CHECK(focused_window(&server) == &a);
	shale_tree_remove_toplevel(&server, &g);
	CHECK(focused_window(&server) == &a);
	teardown_anim_server(&server);
}

static void test_monocle_borderless_suppresses_corner_radius(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	shale_config_set(&server, "corner.radius", "11");

	struct shale_toplevel top = {
	    .server = &server,
	    .subspace = server.mon->subspace,
	    .rule_effects = {.corner_radius_set = true, .corner_radius = 7}};

	set_monocle(&server, true);
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);

	shale_config_set(&server, "borderless_monocle", "false");
	CHECK(shale_toplevel_effective_corner_radius(&top) == 7);

	top.rule_effects.corner_radius_set = false;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 11);
	teardown_server(&server);
}

static void test_split_leaf_even_builds_nested_slots(void) {
	struct shale_server server;
	setup_anim_server(&server, 400, 300);
	struct shale_subspace *d = server.mon->subspace;
	struct shale_toplevel window, filled[3];
	add_tiled(&server, &window, d);
	CHECK(shale_tree_split_leaf_even(&server, DIR_EAST, shale_toplevel_part(&window), 2));
	CHECK(shale_tree_split_leaf_even(&server, DIR_SOUTH, leaf(&server, d, 1), 3));

	CHECK(leaf(&server, d, 0).id == window.id && leaf(&server, d, 4).id == 0);
	CHECK(wlr_box_equal(&window.box, &(struct wlr_box){0, 0, 200, 300}));
	for (int i = 0; i < 3; i++) {
		struct shale_part cell = leaf(&server, d, i + 1);
		struct wlr_box box = shale_part_rect(&server, cell);
		CHECK(cell.kind == SHALE_PART_EMPTY);
		CHECK(wlr_box_equal(&box, &(struct wlr_box){200, i * 100, 200, 100}));
		struct shale_feedback *feedback = find_feedback(&server, cell.id);
		REQUIRE(feedback != NULL);
		CHECK(feedback->fill != NULL && feedback->edge[3] != NULL);
	}
	for (int i = 0; i < 3; i++) {
		shale_id cell = leaf(&server, d, i + 1).id;
		add_tiled(&server, &filled[i], d);
		CHECK(leaf(&server, d, i + 1).id == filled[i].id);
		CHECK(find_feedback(&server, cell) == NULL);
	}
	CHECK(leaf(&server, d, 4).id == 0);
	CHECK(!shale_tree_split_leaf_even(&server, DIR_SOUTH, shale_toplevel_part(&window), 20));
	teardown_anim_server(&server);
}

static void test_scoped_config_drives_layout(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_subspace *d = server.mon->subspace;
	CHECK(leaf_box(&server, d, 0).x == 0);
	CHECK(leaf_box(&server, d, 0).width == 200);

	shale_config_set_for_monitor(&server, server.mon,
				     (struct shale_config_kv){"window_gap", "10"}, false);
	shale_tree_relayout(&server);
	CHECK(leaf_box(&server, d, 0).x == 10);
	CHECK(leaf_box(&server, d, 0).width == 180);

	shale_config_set_for_subspace(&server, server.mon->subspace,
				      (struct shale_config_kv){"window_gap", "20"}, false);
	shale_tree_relayout(&server);
	CHECK(leaf_box(&server, d, 0).x == 20);
	CHECK(leaf_box(&server, d, 0).width == 160);
	teardown_server(&server);
}

/* shale-k8s: a floating window on an unfocused subspace uses that subspace's scoped config. */
static void test_floating_node_uses_own_subspace_config(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_subspace *other = shale_placement_find(&server, "other");
	shale_config_set_for_subspace(&server, server.mon->subspace,
				      (struct shale_config_kv){"border_width", "3"}, false);
	shale_config_set_for_subspace(&server, other, (struct shale_config_kv){"border_width", "9"},
				      false);
	struct shale_toplevel top = {.server = &server, .subspace = other, .state = NODE_FLOATING};

	CHECK(shale_focused_subspace(&server) != other);
	CHECK(shale_toplevel_border_width(&top) == 9);
	CHECK(shale_toplevel_config_subspace(&top) == other);

	teardown_server(&server);
}

/* Each scope setter writes its scoped key; only the Lua ones are cleared on reload. */
static void test_scoped_config_setters_key_and_owner(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	struct shale_monitor *m = server.mon;
	struct shale_subspace *d = m->subspace;
	struct shale_config_kv ipc = {"window_gap", "7"};
	struct shale_config_kv lua = {"window_gap_inner", "9"};

	CHECK(shale_config_set_for_monitor(&server, m, ipc, false));
	CHECK(shale_config_set_for_monitor(&server, m, lua, true));
	CHECK(shale_config_set_for_subspace(&server, d, ipc, false));
	CHECK(shale_config_set_for_subspace(&server, d, lua, true));
	CHECK(!shale_config_set_for_monitor(&server, NULL, ipc, false));
	CHECK(!shale_config_set_for_subspace(&server, NULL, lua, true));

	char key[SHALE_SCOPED_KEY_SIZE];
	snprintf(key, sizeof(key), "monitor:%u:window_gap_inner", m->id);
	CHECK(strcmp(shale_config_get(&server, key), "9") == 0);
	snprintf(key, sizeof(key), "workspace:%s:window_gap", d->name);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);

	CHECK(shale_config_clear_lua_owned(&server, NULL, 0));
	snprintf(key, sizeof(key), "monitor:%u:window_gap_inner", m->id);
	CHECK(shale_config_get(&server, key) == NULL);
	snprintf(key, sizeof(key), "workspace:%s:window_gap_inner", d->name);
	CHECK(shale_config_get(&server, key) == NULL);
	snprintf(key, sizeof(key), "monitor:%u:window_gap", m->id);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);
	snprintf(key, sizeof(key), "workspace:%s:window_gap", d->name);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);
	teardown_server(&server);
}

/* shale-tzy.1.19: the model check passes a sound model and names a broken subspace ring. */
static void test_model_check_rejects_broken_ring(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_monitor *m = server.mon;
	struct shale_subspace *second = shale_placement_find(&server, "other");
	CHECK(shale_model_check(&server));

	second->prev = NULL;
	CHECK(!shale_model_check(&server));
	second->prev = m->subspace_head;
	CHECK(shale_model_check(&server));

	second->monitor = NULL;
	CHECK(!shale_model_check(&server));
	second->monitor = m;
	teardown_server(&server);
}

static void test_monitor_rect_independence(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_monitor *a = server.mon;

	struct shale_output out_b = {0};
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 400, 100});
	struct shale_subspace *bd = b->subspace;

	shale_tree_insert_receptacle(&server);

	shale_monitor_focus(&server, b);
	shale_tree_insert_receptacle(&server);
	shale_monitor_focus(&server, a);

	shale_tree_relayout_monitor(&server, a);
	shale_tree_relayout_monitor(&server, b);
	CHECK(leaf_box(&server, a->subspace, 0).width == 300);
	CHECK(leaf_box(&server, a->subspace, 0).height == 200);
	CHECK(leaf_box(&server, bd, 0).x == 300);
	CHECK(leaf_box(&server, bd, 0).width == 400);
	CHECK(leaf_box(&server, bd, 0).height == 100);

	a->rectangle = (struct wlr_box){0, 0, 150, 100};
	shale_tree_relayout_monitor(&server, a);
	CHECK(leaf_box(&server, a->subspace, 0).width == 150);
	CHECK(leaf_box(&server, a->subspace, 0).height == 100);
	CHECK(leaf_box(&server, bd, 0).width == 400);
	CHECK(leaf_box(&server, bd, 0).height == 100);
	teardown_server(&server);
}

static void test_monitor_bind_output_ordering(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_output out_c = {0};

	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 1920, 1080});
	CHECK(server.mon == a);
	CHECK(server.mon_head == a && server.mon_tail == a);

	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){1920, 0, 1920, 1080});
	CHECK(server.mon_head == a);
	CHECK(server.mon_tail == b);
	CHECK(a->next == b);
	CHECK(b->prev == a);

	struct shale_monitor *c =
	    shale_monitor_bind_output(&server, &out_c, "C", (struct wlr_box){0, -1080, 1920, 1080});
	CHECK(server.mon_head == c);
	CHECK(c->next == a);
	CHECK(a->prev == c);
	CHECK(server.mon_tail == b);
	CHECK(out_a.monitor == a && out_b.monitor == b && out_c.monitor == c);
	teardown_server(&server);
}

static void test_monitor_resume_rebinds_by_cached_identity(void) {
	struct shale_server server;
	setup_no_monitor(&server);
	struct wlr_output wlr_laptop = {
	    .name = "eDP-1",
	    .make = "BOE",
	    .model = "NE160QDM",
	    .serial = "LAPTOP123",
	};
	struct wlr_output wlr_external = {
	    .name = "DP-2",
	    .make = "DEL",
	    .model = "U2720Q",
	    .serial = "EXTERNAL456",
	};
	struct shale_output old_laptop = {.wlr_output = &wlr_laptop};
	struct shale_output old_external = {.wlr_output = &wlr_external};
	set_lines(&server, "1 eDP-1,any; 2 DP-2,any");
	struct shale_monitor *laptop = shale_monitor_bind_output(&server, &old_laptop, "eDP-1",
								 (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *external = shale_monitor_bind_output(
	    &server, &old_external, "DP-2", (struct wlr_box){300, 0, 300, 200});
	struct shale_subspace *laptop_subspace = laptop->subspace;
	struct shale_subspace *external_subspace = external->subspace;
	uint32_t laptop_id = laptop->id;
	uint32_t external_id = external->id;

	/* Match what output_destroy does while the DRM session is inactive. */
	laptop->output = NULL;
	external->output = NULL;
	laptop->session_suspended = true;
	external->session_suspended = true;
	old_laptop.monitor = NULL;
	old_external.monitor = NULL;
	char identity[256];
	shale_monitor_identity_string(external, identity, sizeof(identity));
	CHECK(strcmp(identity, "DEL:U2720Q:EXTERNAL456") == 0);

	/* Resume in the opposite connector enumeration order. */
	struct shale_output new_external = {.wlr_output = &wlr_external};
	struct shale_output new_laptop = {.wlr_output = &wlr_laptop};
	struct shale_monitor *rebound_external = shale_monitor_bind_output(
	    &server, &new_external, "DP-2", (struct wlr_box){300, 0, 300, 200});
	struct shale_monitor *rebound_laptop = shale_monitor_bind_output(
	    &server, &new_laptop, "eDP-1", (struct wlr_box){0, 0, 300, 200});

	CHECK(rebound_external == external);
	CHECK(rebound_laptop == laptop);
	CHECK(new_external.monitor_resumed);
	CHECK(new_laptop.monitor_resumed);
	CHECK(rebound_external->id == external_id);
	CHECK(rebound_laptop->id == laptop_id);
	CHECK(rebound_external->subspace == external_subspace);
	CHECK(rebound_laptop->subspace == laptop_subspace);
	CHECK(!rebound_external->session_suspended);
	CHECK(!rebound_laptop->session_suspended);
	shale_output_reconcile_session_resume(&server);
	CHECK(server.mon_head == laptop);
	CHECK(server.mon_tail == external);
	CHECK(laptop->subspace == laptop_subspace);
	CHECK(external->subspace == external_subspace);
	teardown_server(&server);
}

static void test_monitor_resume_applies_unplug_to_missing_identity(void) {
	struct shale_server server;
	setup_no_monitor(&server);
	struct wlr_output wlr_laptop = {
	    .name = "eDP-1",
	    .make = "BOE",
	    .model = "NE160QDM",
	    .serial = "LAPTOP123",
	};
	struct wlr_output wlr_external = {
	    .name = "DP-2",
	    .make = "DEL",
	    .model = "U2720Q",
	    .serial = "EXTERNAL456",
	};
	struct shale_output old_laptop = {.wlr_output = &wlr_laptop};
	struct shale_output old_external = {.wlr_output = &wlr_external};
	set_lines(&server, "1 eDP-1,any; 2 DP-2,any");
	struct shale_monitor *laptop = shale_monitor_bind_output(&server, &old_laptop, "eDP-1",
								 (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *external = shale_monitor_bind_output(
	    &server, &old_external, "DP-2", (struct wlr_box){300, 0, 300, 200});
	laptop->output = NULL;
	external->output = NULL;
	laptop->session_suspended = true;
	external->session_suspended = true;
	old_laptop.monitor = NULL;
	old_external.monitor = NULL;

	/* Only the laptop returns. The absent external is now a real unplug. */
	struct shale_output new_laptop = {.wlr_output = &wlr_laptop};
	CHECK(shale_monitor_bind_output(&server, &new_laptop, "eDP-1",
					(struct wlr_box){0, 0, 300, 200}) == laptop);
	shale_output_reconcile_session_resume(&server);
	CHECK(server.mon_head == laptop && server.mon_tail == laptop);
	CHECK(laptop->output == &new_laptop);
	teardown_server(&server);
}

static void test_monitor_at_uses_global_rectangles(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_output out_c = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_monitor *c =
	    shale_monitor_bind_output(&server, &out_c, "C", (struct wlr_box){0, 200, 300, 200});

	CHECK(shale_monitor_at(&server, 10, 10) == a);
	CHECK(shale_monitor_at(&server, 300, 10) == b);
	CHECK(shale_monitor_at(&server, 299, 199) == a);
	CHECK(shale_monitor_at(&server, 10, 200) == c);
	CHECK(shale_monitor_at(&server, 700, 10) == NULL);
	teardown_server(&server);
}

static void test_unplug_focused_monitor_merges_subspaces(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	set_lines(&server, "1 A,any; 2 B,any");

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_subspace *a_subspace = a->subspace;

	shale_monitor_focus(&server, a);
	shale_tree_insert_receptacle(&server);
	shale_id a_leaf = leaf(&server, a_subspace, 0).id;
	shale_monitor_focus(&server, b);
	shale_tree_insert_receptacle(&server);
	struct shale_subspace *b_subspace = b->subspace;
	shale_id b_leaf = leaf(&server, b_subspace, 0).id;

	shale_monitor_focus(&server, b);
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));

	CHECK(server.mon == a);
	CHECK(shale_focused_subspace(&server) == a_subspace);
	CHECK(server.mon_head == a && server.mon_tail == a);
	CHECK(a->prev == NULL && a->next == NULL);
	/* shale-y9w.1.1: b's ring follows a's as guests; nothing merges. */
	CHECK(a->subspace_head == a_subspace);
	CHECK(a->subspace_tail == b_subspace);
	CHECK(a_subspace->monitor == a && b_subspace->monitor == a);
	CHECK(a_leaf != 0 && leaf(&server, a_subspace, 0).id == a_leaf);
	CHECK(b_leaf != 0 && leaf(&server, b_subspace, 0).id == b_leaf);
	CHECK(a_subspace->home == a && b_subspace->home == b);
	teardown_server(&server);
}

static void test_unplug_background_monitor_keeps_focus(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	set_lines(&server, "1 A,any; 2 B,any");

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_subspace *a_subspace = a->subspace;

	shale_monitor_focus(&server, a);
	shale_tree_insert_receptacle(&server);
	shale_id a_leaf = leaf(&server, a_subspace, 0).id;
	shale_monitor_focus(&server, b);
	shale_tree_insert_receptacle(&server);
	struct shale_subspace *b_subspace = b->subspace;
	shale_id b_leaf = leaf(&server, b_subspace, 0).id;

	shale_monitor_focus(&server, a);
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));

	CHECK(server.mon == a);
	CHECK(a->subspace == a_subspace);
	CHECK(a->subspace_head == a_subspace);
	CHECK(a->subspace_tail == b_subspace);
	CHECK(a_leaf != 0 && leaf(&server, a_subspace, 0).id == a_leaf);
	CHECK(b_leaf != 0 && leaf(&server, b_subspace, 0).id == b_leaf);
	teardown_server(&server);
}

static void test_floating_move_changes_subspace_at_monitor_center(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_toplevel window;
	add_floating(&server, &window, a->subspace);
	shale_placement_focus_window(&window);
	CHECK(server.mon == a);

	window.box = (struct wlr_box){350, 40, 100, 100};
	shale_floating_update_subspace(&window);
	CHECK(window.subspace == b->subspace);
	CHECK(server.mon == b);
	shale_tree_remove_toplevel(&server, &window);
	teardown_anim_server(&server);
}

static bool box_inside(struct wlr_box r, struct wlr_box m) {
	return r.x >= m.x && r.y >= m.y && r.x + r.width <= m.x + m.width &&
	       r.y + r.height <= m.y + m.height;
}

static void test_unplug_monitor_migrates_floating_toplevel(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_toplevel window;
	add_floating_at(&server, &window, b->subspace, (struct wlr_box){360, 40, 100, 100});

	CHECK(shale_toplevel_monitor(&server, &window) == b);
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(server.mon_head == a && server.mon_tail == a);
	/* shale-bf9.22: it keeps its subspace, now a guest on a. */
	CHECK(window.subspace->monitor == a);
	CHECK(box_inside(window.box, a->rectangle));
	shale_tree_remove_toplevel(&server, &window);
	teardown_anim_server(&server);
}

/* shale-6tm review: only windows that sit on another monitor move. */
static void test_subspace_ownership_keeps_placed_floating_windows(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 200);
	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 0, 0});
	struct shale_toplevel overhang, unsized;
	add_floating_at(&server, &overhang, a->subspace, (struct wlr_box){220, 40, 100, 100});
	add_floating_at(&server, &unsized, b->subspace, (struct wlr_box){360, 40, 100, 100});
	overhang.box.x = 220; /* dragged half off its own monitor */
	unsized.box.x = 360;

	shale_monitor_place(&server, a);
	shale_monitor_place(&server, b);
	CHECK(overhang.box.x == 220);
	CHECK(unsized.box.x == 360); /* the monitor has no size yet */

	shale_tree_remove_toplevel(&server, &overhang);
	shale_tree_remove_toplevel(&server, &unsized);
	teardown_anim_server(&server);
}

/* shale-6tm: a floating window follows its subspace back to the monitor. */
static void test_replug_moves_floating_window(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_toplevel f;
	add_floating_at(&server, &f, b->subspace, (struct wlr_box){360, 40, 100, 100});

	shale_monitor_focus(&server, a);
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(box_inside(f.box, a->rectangle));

	struct shale_output out_c = {0};
	struct shale_monitor *c =
	    shale_monitor_bind_output(&server, &out_c, "B", (struct wlr_box){300, 0, 300, 200});
	CHECK(shale_model_check(&server));
	CHECK(shale_toplevel_monitor(&server, &f) == c);
	CHECK(box_inside(f.box, c->rectangle));

	shale_tree_remove_toplevel(&server, &f);
	teardown_anim_server(&server);
}

static void test_presel_live_retile(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);
	struct shale_subspace *d = server.mon->subspace;
	struct shale_toplevel a, b, third;
	add_tiled(&server, &a, d);
	add_tiled(&server, &b, d);
	struct wlr_box before = a.box, beside = b.box;
	struct shale_part cell = shale_toplevel_part(&a);

	enum shale_dir side = DIR_EAST;
	shale_tree_preselect(&server, cell, &side, NULL);
	struct shale_part space = leaf(&server, d, 1);
	CHECK(space.kind == SHALE_PART_SPACE && space.node == cell.node);
	CHECK(leaf(&server, d, 0).id == a.id && leaf(&server, d, 2).id == b.id);
	CHECK(a.box.width < before.width && shale_part_rect(&server, space).width > 0);
	CHECK(wlr_box_equal(&b.box, &beside));

	side = DIR_WEST;
	double ratio = 0.75;
	shale_tree_preselect(&server, cell, &side, NULL);
	shale_tree_preselect(&server, cell, NULL, &ratio);
	CHECK(leaf(&server, d, 0).id == space.id && leaf(&server, d, 1).id == a.id);
	CHECK(shale_core_node_find(&server.model, cell.node)->preselect_ratio == 0.75);

	/* The end of it frees its feedback. */
	CHECK(!wl_list_empty(&shale_fx_layer(&server, SHALE_FX_UI)->children));
	shale_core_node_cancel_preselect(&server.model, a.id);
	shale_tree_relayout(&server);
	CHECK(wl_list_empty(&shale_fx_layer(&server, SHALE_FX_UI)->children));
	CHECK(leaf(&server, d, 0).id == a.id && leaf(&server, d, 1).id == b.id);
	CHECK(wlr_box_equal(&a.box, &before));

	/* The next window takes the space. */
	shale_tree_preselect(&server, cell, &side, NULL);
	shale_core_node_choose(&server.model, a.id);
	add_tiled(&server, &third, d);
	CHECK(leaf(&server, d, 0).id == third.id && leaf(&server, d, 1).id == a.id);
	CHECK(find_feedback(&server, space.id) == NULL);
	teardown_anim_server(&server);
}

/* An empty leaf, a void, a split or a window of another subspace at the preselected space takes it.
 */
static void test_presel_space_is_taken(void) {
	for (int way = 0; way < 4; way++) {
		struct shale_server server;
		setup_anim_server(&server, 1200, 600);
		struct shale_subspace *d = server.mon->subspace;
		struct shale_toplevel owner, window;
		add_tiled(&server, &owner, d);
		enum shale_dir side = DIR_WEST;
		double ratio = 0.25;

		/* On a subspace that is not shown, the feedback is not shown either. */
		struct shale_subspace *other = shale_placement_find(&server, "other");
		shale_placement_focus_subspace(&server, other);
		shale_tree_preselect(&server, shale_toplevel_part(&owner), &side, &ratio);
		struct shale_part space = leaf(&server, d, 0);
		CHECK(space.kind == SHALE_PART_SPACE && find_feedback(&server, space.id) == NULL);
		shale_placement_focus_subspace(&server, d);
		CHECK(find_feedback(&server, space.id) != NULL);
		shale_placement_focus_subspace(&server, other);
		CHECK(find_feedback(&server, space.id) == NULL);
		shale_placement_focus_subspace(&server, d);

		if (way == 0) {
			CHECK(shale_core_node_choose(&server.model, space.id));
			CHECK(shale_tree_insert_receptacle(&server));
		} else if (way == 1) {
			CHECK(shale_tree_insert_void(&server, NULL, space));
		} else if (way == 2) {
			CHECK(shale_tree_split_leaf_even(&server, DIR_EAST, space, 2));
		} else {
			/* A hidden window stays hidden. */
			add_tiled(&server, &window, other);
			shale_toplevel_set_enabled(&window, false);
			shale_tree_set_flag(&window, NODE_FLAG_HIDDEN, true);
			shale_tree_swap(&server, shale_toplevel_part(&window), space);
			CHECK(leaf(&server, d, 0).id == window.id);
			CHECK(!shale_subspace_shows_tiles(&server, other));
			CHECK(!window.scene_tree->node.enabled);
		}
		const struct shale_model *model = &server.model;
		struct shale_part root = shale_core_subspace_find_root(model, d->id);
		CHECK(!shale_core_node_find(model, shale_toplevel_part(&owner).node)->preselected);
		/* The space had a quarter. Two cells in it are children of the same split. */
		double share = 0;
		struct shale_part last =
		    shale_part_find_child(model, root, way == 2 ? 2 : 1, &share);
		CHECK(last.id == owner.id && share == 0.75);
		teardown_anim_server(&server);
	}
}

static void test_move_toplevel_clears_presel_receptacle(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);
	struct shale_output second = {0};
	struct shale_subspace *from = server.mon->subspace;
	struct shale_subspace *dest =
	    shale_monitor_bind_output(&server, &second, "B", (struct wlr_box){200, 0, 200, 100})
		->subspace;
	struct shale_toplevel top;
	add_tiled(&server, &top, from);
	enum shale_dir side = DIR_EAST;
	shale_tree_preselect(&server, shale_toplevel_part(&top), &side, NULL);
	CHECK(leaf(&server, from, 1).kind == SHALE_PART_SPACE);
	CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, dest));
	shale_refocus_monitor(&server);
	CHECK(shale_model_check(&server));
	CHECK(!shale_subspace_shows_tiles(&server, from) && top.subspace == dest);
	CHECK(leaf(&server, dest, 0).id == top.id && leaf(&server, dest, 1).id == 0);
	teardown_anim_server(&server);
}

static void test_hidden_tiled_move_stays_hidden(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);
	struct shale_output second = {0};
	struct shale_subspace *from = server.mon->subspace;
	struct shale_subspace *dest =
	    shale_monitor_bind_output(&server, &second, "B", (struct wlr_box){200, 0, 200, 100})
		->subspace;
	struct shale_toplevel top;
	add_tiled(&server, &top, from);
	top.flags |= NODE_FLAG_HIDDEN;
	CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, dest));
	shale_refocus_monitor(&server);
	CHECK(shale_model_check(&server));
	CHECK(top.subspace == dest);
	CHECK(!top.scene_tree->node.enabled);
	teardown_anim_server(&server);
}

static void test_new_scratchpad_starts_hidden(void) {
	struct shale_server server;
	setup_server(&server, 400, 300);
	shale_rule_init(&server);
	wl_list_init(&server.outputs);
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	struct shale_toplevel top = {.server = &server};
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	top.content_tree = wlr_scene_tree_create(top.scene_tree);
	shale_scratchpad_add(&server, &top);
	CHECK(top.scratchpad_entry != NULL);
	CHECK(!top.scene_tree->node.enabled);
	CHECK(!top.anim.active);
	shale_scratchpad_remove(&top);
	shale_rule_remove_all(&server);
	teardown_server(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
}

/* Blur fills the box inside the drawn border, so a window with no border gets the whole box. */
struct blur_box_fixture {
	struct shale_server server;
	struct wlr_xwayland_surface x11;
	struct shale_toplevel top;
};

static void blur_box_setup(struct blur_box_fixture *f) {
	setup_server(&f->server, 400, 300);
	shale_rule_init(&f->server);
	wl_list_init(&f->server.outputs);
	f->server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&f->server));
	shale_config_set(&f->server, "blur.enabled", "true");
	shale_config_set(&f->server, "border_width", "3");
	f->x11 = (struct wlr_xwayland_surface){.class = "Steam"};
	f->top = (struct shale_toplevel){.server = &f->server,
					 .subspace = f->server.mon->subspace,
					 .box = {0, 0, 100, 80},
					 .rule_effects = {.blur = true}};
	f->top.scene_tree = wlr_scene_tree_create(&f->server.scene->tree);
	f->top.content_tree = wlr_scene_tree_create(f->top.scene_tree);
	CHECK(shale_fx_blur_toplevel_create(&f->top));
}

static int blur_box_width(struct blur_box_fixture *f) {
	shale_fx_blur_toplevel_update_box(&f->top, f->top.box);
	return f->top.blur->width;
}

static void blur_box_teardown(struct blur_box_fixture *f) {
	shale_rule_remove_all(&f->server);
	teardown_server(&f->server);
	wlr_scene_node_destroy(&f->server.scene->tree.node);
}

static void test_blur_box_no_border_on_undecorated_x11(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	CHECK(blur_box_width(&f) == 94);
	f.top.xwayland_surface = &f.x11;
	f.x11.decorations = WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER;
	CHECK(blur_box_width(&f) == 100);
	f.x11.decorations = 0;
	CHECK(blur_box_width(&f) == 94);
	shale_rule_add(&f.server, "Steam", "border=off");
	CHECK(blur_box_width(&f) == 100);
	blur_box_teardown(&f);
}

/* Monocle hides tiled borders only; a floating window there keeps its border. */
static void test_blur_box_floating_over_monocle(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	set_monocle(&f.server, true);
	CHECK(blur_box_width(&f) == 100);
	shale_border_update(&f.top, true);
	CHECK(!f.top.border[0]->node.enabled);
	f.top.state = NODE_FLOATING;
	CHECK(shale_toplevel_border_width(&f.top) == 3);
	CHECK(blur_box_width(&f) == 94);
	shale_border_update(&f.top, true);
	CHECK(f.top.border[0]->node.enabled);
	blur_box_teardown(&f);
}

/* A floating window is outside the tree; its blur and border use one subspace's width. */
static void test_blur_box_floating_scoped_width(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.state = NODE_FLOATING;
	shale_config_set_for_subspace(&f.server, f.server.mon->subspace,
				      (struct shale_config_kv){"border_width", "5"}, false);
	CHECK(shale_toplevel_border_width(&f.top) == 5);
	CHECK(blur_box_width(&f) == 90);
	blur_box_teardown(&f);
}

/* A scratchpad window that asks for no border gets none drawn. */
static void test_scratchpad_border_on_undecorated_x11(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.subspace = NULL;
	struct wlr_box box = {0, 0, 100, 80};
	shale_border_update_box(&f.top, box, false, false, false);
	CHECK(f.top.border[0]->node.enabled);
	f.top.xwayland_surface = &f.x11;
	f.x11.decorations = WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER;
	shale_border_update_box(&f.top, box, false, false, false);
	CHECK(!f.top.border[0]->node.enabled && !f.top.border_corner[0]->node.enabled);
	CHECK(blur_box_width(&f) == 100);
	blur_box_teardown(&f);
}

/* border_width 0 means no border: a scratchpad window is neither moved nor framed. */
static void test_scratchpad_zero_border_width(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.subspace = NULL;
	shale_config_set(&f.server, "border_width", "0");
	shale_scratchpad_add(&f.server, &f.top);
	CHECK(f.top.scene_tree->node.x == f.top.scratchpad_box.x);
	CHECK(f.top.scene_tree->node.y == f.top.scratchpad_box.y);
	shale_border_update_box(&f.top, f.top.scratchpad_box, false, false, false);
	CHECK(!f.top.border[0]->node.enabled);
	shale_scratchpad_remove(&f.top);
	blur_box_teardown(&f);
}

/* The corners of a border clip the inner arc: radius 8, border 3. */
static void test_corner_clip_regions(void) {
	static const struct {
		struct wlr_box area;
		struct fx_corner_radii radii;
	} want[4] = {
	    {{3, 3, 5, 5}, {5, 0, 0, 0}},
	    {{0, 3, 5, 5}, {0, 5, 0, 0}},
	    {{0, 0, 5, 5}, {0, 0, 5, 0}},
	    {{3, 0, 5, 5}, {0, 0, 0, 5}},
	};
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.rule_effects.corner_radius = 5;
	f.top.rule_effects.corner_radius_set = true;
	shale_border_update_box(&f.top, (struct wlr_box){0, 0, 100, 80}, false, false, false);
	for (int i = 0; i < 4; i++) {
		struct wlr_scene_rect *corner = f.top.border_corner[i];
		CHECK(wlr_box_equal(&corner->clipped_region.area, &want[i].area));
		CHECK(memcmp(&corner->clipped_region.corners, &want[i].radii,
			     sizeof(want[i].radii)) == 0);
		CHECK(corner->width == 8 && corner->height == 8);
	}
	blur_box_teardown(&f);
}

static bool any_border_enabled(struct shale_toplevel *t) {
	for (int i = 0; i < 4; i++) {
		if (t->border[i]->node.enabled || t->border_corner[i]->node.enabled) {
			return true;
		}
	}
	return false;
}

/* Showing a subspace again restarts no animation on its visible windows and brings back no
 * border that the border rule hides. */
static void test_subspace_reshow_keeps_window_state(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	struct shale_subspace *home = f.server.mon->subspace;
	set_monocle(&f.server, true);
	f.top.subspace = NULL;
	shale_tree_insert_toplevel_on_subspace(&f.server, &f.top, home);
	f.top.anim = (struct shale_animation_state){0};
	shale_border_update(&f.top, false);
	CHECK(!any_border_enabled(&f.top));

	shale_placement_focus_subspace(&f.server, home);
	CHECK(!f.top.anim.active);

	shale_config_set(&f.server, "animation.profile", "none");
	shale_placement_focus_subspace(&f.server, shale_placement_find(&f.server, "other"));
	CHECK(!f.top.scene_tree->node.enabled);
	shale_placement_focus_subspace(&f.server, home);
	CHECK(f.top.scene_tree->node.enabled);
	CHECK(!any_border_enabled(&f.top));
	blur_box_teardown(&f);
}

/* A shown scratchpad window keeps the border its border rule gives it. */
static void test_scratchpad_show_keeps_hidden_border(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.subspace = NULL;
	shale_config_set(&f.server, "border_width", "0");
	shale_config_set(&f.server, "animation.profile", "none");
	f.server.wl_display = wl_display_create();
	f.server.seat = wlr_seat_create(f.server.wl_display, "scratch-unit");
	shale_scratchpad_add(&f.server, &f.top);
	shale_scratchpad_toggle(&f.server, NULL);
	CHECK(f.top.scene_tree->node.enabled);
	CHECK(!any_border_enabled(&f.top));
	shale_scratchpad_remove(&f.top);
	wlr_seat_destroy(f.server.seat);
	f.server.seat = NULL;
	wl_display_destroy(f.server.wl_display);
	f.server.wl_display = NULL;
	blur_box_teardown(&f);
}

static void test_borderless_x11_effects(void) {
	struct shale_server server;
	setup_server(&server, 400, 300);
	shale_rule_init(&server);
	wl_list_init(&server.outputs);
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	struct wlr_surface surface;
	init_content_test_surface(&surface, 400, 300);
	shale_config_set(&server, "corner.radius", "12");
	shale_config_set(&server, "shadow.enabled", "true");
	struct wlr_xwayland_surface x11 = {
	    .decorations = WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER,
	    .class = "Steam",
	    .surface = &surface,
	};
	struct shale_toplevel top = {.server = &server,
				     .subspace = server.mon->subspace,
				     .box = {0, 0, 400, 300},
				     .xwayland_surface = &x11};
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	top.content_tree = wlr_scene_tree_create(top.scene_tree);
	struct wlr_scene_surface *content = wlr_scene_surface_create(top.content_tree, &surface);
	CHECK(!shale_toplevel_server_decorations(&top));
	CHECK(shale_toplevel_border_width(&top) == 0);
	CHECK(shale_toplevel_effective_corner_radius(&top) == 12);
	CHECK(shale_toplevel_effective_shadow(&top));
	shale_border_update(&top, false);
	shale_effects_apply_toplevel(&top);
	CHECK(content->buffer->corners.top_left == 12);
	CHECK(shale_scene_buffer_get_corner_clip(content->buffer).width == 400);
	CHECK(shale_scene_buffer_get_corner_clip(content->buffer).height == 300);
	CHECK(top.shadow != NULL && top.shadow->node.enabled);
	top.state = NODE_FULLSCREEN;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);
	CHECK(!shale_toplevel_effective_shadow(&top));
	top.state = NODE_FLOATING;
	top.rule_effects.corner_radius_set = true;
	top.rule_effects.corner_radius = 0;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);
	shale_rule_remove_all(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
	pixman_region32_fini(&surface.opaque_region);
	pixman_region32_fini(&surface.input_region);
	teardown_server(&server);
}

static void test_floating_workspace_transfer(void) {
	struct shale_server server;
	setup_anim_server(&server, 400, 300);
	struct shale_subspace *src = server.mon->subspace;
	struct shale_toplevel top;
	add_floating(&server, &top, src);
	struct wlr_box box = top.box;
	struct shale_subspace *dest = shale_placement_find(&server, "other");
	CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, dest));
	shale_refocus_monitor(&server);
	CHECK(shale_model_check(&server));
	CHECK(top.subspace == dest);
	CHECK(top.state == NODE_FLOATING);
	CHECK(!shale_subspace_shows_tiles(&server, dest) &&
	      !shale_subspace_shows_tiles(&server, src));
	CHECK(top.box.x == box.x && top.box.y == box.y);
	CHECK(top.box.width == box.width && top.box.height == box.height);
	CHECK(!top.scene_tree->node.enabled);
	CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, src));
	CHECK(shale_model_check(&server));
	CHECK(top.scene_tree->node.enabled);
	struct shale_output output2 = {0};
	struct shale_monitor *other =
	    shale_monitor_bind_output(&server, &output2, "B", (struct wlr_box){400, 0, 200, 150});
	CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, other->subspace));
	shale_refocus_monitor(&server);
	CHECK(shale_model_check(&server));
	CHECK(top.subspace == other->subspace);
	CHECK(top.state == NODE_FLOATING && !shale_subspace_shows_tiles(&server, other->subspace));
	CHECK(top.box.x >= 400 && top.box.x + top.box.width <= 600);
	CHECK(top.box.y >= 0 && top.box.y + top.box.height <= 150);
	CHECK(top.scene_tree->node.enabled);

	/* Fullscreen or maximized, it moves as it is, and so does the place it returns to. */
	for (int maximized = 0; maximized <= 1; maximized++) {
		CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, src));
		struct wlr_box at_home = {250, 180, 120, 90}, on_other = {480, 60, 120, 90};
		shale_toplevel_apply_outer_box_immediate(&top, at_home);
		if (maximized) {
			shale_toplevel_set_maximized(&top, true);
		} else {
			shale_tree_set_fullscreen(&server, &top, true);
		}
		struct shale_subspace *path[] = {other->subspace, src, other->subspace};
		for (int i = 0; i < 3; i++) {
			CHECK(shale_tree_move_toplevel_to_subspace(&server, &top, path[i]));
			CHECK(wlr_box_equal(&top.box, &path[i]->monitor->rectangle));
		}
		shale_toplevel_set_maximized(&top, false);
		shale_tree_set_fullscreen(&server, &top, false);
		CHECK(wlr_box_equal(&top.box, &on_other));
	}
	shale_tree_remove_toplevel(&server, &top);
	shale_refocus_monitor(&server);
	teardown_anim_server(&server);
}

/* Public API crop math must work for rotated client buffers and repeated
 * animation updates, without accumulating source-box crops. */
static void test_upstream_buffer_effects(void) {
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_buffer *pixels = close_test_buffer_create(100, 80);
	struct wlr_scene_buffer *buffer = wlr_scene_buffer_create(&scene->tree, pixels);
	wlr_buffer_drop(pixels);
	const double expected[8][4] = {
	    {10, 10, 60, 40}, {12.5, 24, 50, 48}, {30, 30, 60, 40}, {37.5, 8, 50, 48},
	    {30, 10, 60, 40}, {12.5, 8, 50, 48},  {10, 30, 60, 40}, {37.5, 24, 50, 48},
	};
	for (int transform = 0; transform < 8; transform++) {
		for (int repeat = 0; repeat < 3; repeat++) {
			shale_scene_buffer_restore_clip(buffer);
			wlr_scene_node_set_position(&buffer->node, 100, 200);
			wlr_scene_buffer_set_dest_size(buffer, 100, 80);
			wlr_scene_buffer_set_transform(buffer, transform);
			shale_scene_buffer_set_corner_clip(
			    buffer, &(struct wlr_box){10, 10, 60, 40}, buffer->corners);
			CHECK(buffer->node.x == 110 && buffer->node.y == 210);
			CHECK(buffer->dst_width == 60 && buffer->dst_height == 40);
			CHECK(fabs(buffer->src_box.x - expected[transform][0]) < 1e-6);
			CHECK(fabs(buffer->src_box.y - expected[transform][1]) < 1e-6);
			CHECK(fabs(buffer->src_box.width - expected[transform][2]) < 1e-6);
			CHECK(fabs(buffer->src_box.height - expected[transform][3]) < 1e-6);
			struct shale_dpoint point = {5, 6};
			shale_scene_buffer_unclip_point(buffer, &point);
			CHECK(point.x == 15 && point.y == 16);
		}
	}
	shale_scene_buffer_restore_clip(buffer);
	CHECK(buffer->node.x == 100 && buffer->node.y == 200);
	CHECK(buffer->dst_width == 100 && buffer->dst_height == 80);
	CHECK(wlr_fbox_empty(&buffer->src_box));
	wlr_scene_buffer_set_transform(buffer, WL_OUTPUT_TRANSFORM_NORMAL);
	shale_scene_buffer_set_corner_clip(buffer, &(struct wlr_box){0, 0, 100, 80},
					   buffer->corners);
	CHECK(wlr_fbox_empty(&buffer->src_box));
	shale_scene_buffer_restore_clip(buffer);
	CHECK(wlr_fbox_empty(&buffer->src_box));
	shale_scene_buffer_set_opacity(buffer, .5f);
	CHECK(buffer->opacity == .5f);
	shale_scene_buffer_set_opacity(buffer, .8f);
	CHECK(buffer->opacity == .8f);
	shale_scene_buffer_set_corner_clip(buffer, &(struct wlr_box){200, 200, 10, 10},
					   buffer->corners);
	CHECK(!buffer->node.enabled);
	shale_scene_buffer_restore_clip(buffer);
	CHECK(buffer->node.enabled);
	wlr_scene_node_destroy(&scene->tree.node);
}

int main(void) {
	test_corner_clip_regions();
	test_upstream_buffer_effects();
	test_borderless_x11_effects();
	test_new_scratchpad_starts_hidden();
	test_floating_workspace_transfer();
	test_subsurface_content_transform();
	test_fx_scene_layer_order();
	test_fx_blur_precedes_window_content();
	test_blur_cache_preserves_live_backdrops();
	test_close_snapshot_uses_relative_buffer_coordinates();
	test_swap_clients_animates_from_previous_locations();
	test_instant_show_cancels_running_hide();
	test_tiled_drop_box_uses_five_sway_zones();
	test_edge_drop_animates_to_the_new_side();
	test_tiled_move_preview_fades_and_moves_independently();
	test_empty_subspace_preview_is_centered_and_scaled();
	test_remove_toplevels_empties_subspace();
	test_subspace_switch_skips_closed_and_moved_window();
	test_subspace_switch_prefers_last_focused_floating();
	test_monocle_borderless_suppresses_corner_radius();
	test_split_leaf_even_builds_nested_slots();
	test_scoped_config_drives_layout();
	test_floating_node_uses_own_subspace_config();
	test_scoped_config_setters_key_and_owner();
	test_border_rects_apply();
	test_blur_box_no_border_on_undecorated_x11();
	test_blur_box_floating_over_monocle();
	test_blur_box_floating_scoped_width();
	test_scratchpad_border_on_undecorated_x11();
	test_scratchpad_zero_border_width();
	test_subspace_reshow_keeps_window_state();
	test_scratchpad_show_keeps_hidden_border();
	test_model_check_rejects_broken_ring();
	test_monitor_rect_independence();
	test_monitor_bind_output_ordering();
	test_monitor_resume_rebinds_by_cached_identity();
	test_monitor_resume_applies_unplug_to_missing_identity();
	test_monitor_at_uses_global_rectangles();
	test_unplug_focused_monitor_merges_subspaces();
	test_unplug_background_monitor_keeps_focus();
	test_floating_move_changes_subspace_at_monitor_center();
	test_unplug_monitor_migrates_floating_toplevel();
	test_replug_moves_floating_window();
	test_subspace_ownership_keeps_placed_floating_windows();
	test_presel_live_retile();
	test_presel_space_is_taken();
	test_move_toplevel_clears_presel_receptacle();
	test_hidden_tiled_move_stays_hidden();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_tree: all tests passed\n");
	return 0;
}
