// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>

#include "ipc.h"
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

static struct shale_node *leaf(uint32_t id) {
	struct shale_node *n = calloc(1, sizeof(*n));
	n->id = id;
	n->split_ratio = 0.5;
	n->state = NODE_TILED;
	return n;
}

static struct shale_node *container(enum shale_split_type type, struct shale_node *a,
				    struct shale_node *b, double ratio) {
	struct shale_node *n = calloc(1, sizeof(*n));
	n->first_child = a;
	n->second_child = b;
	n->split_type = type;
	n->split_ratio = ratio;
	a->parent = n;
	b->parent = n;
	return n;
}

static struct shale_node *fixture(void) {
	struct shale_node *a = leaf(1);
	struct shale_node *b = leaf(2);
	struct shale_node *c = leaf(3);
	struct shale_node *d = leaf(4);
	struct shale_node *left = container(TYPE_HORIZONTAL, a, b, 0.25);
	struct shale_node *right = container(TYPE_HORIZONTAL, c, d, 0.75);
	return container(TYPE_VERTICAL, left, right, 0.60);
}

static void setup_server(struct shale_server *server, int w, int h);
static void teardown_server(struct shale_server *server);
static void free_tree(struct shale_node *n);

static void test_leaf_order(void) {
	struct shale_node *root = fixture();
	struct shale_node *a = shale_first_extrema(root);
	struct shale_node *b = shale_next_leaf(a, root);
	struct shale_node *c = shale_next_leaf(b, root);
	struct shale_node *d = shale_next_leaf(c, root);

	CHECK(a != NULL && a->id == 1);
	CHECK(b != NULL && b->id == 2);
	CHECK(c != NULL && c->id == 3);
	CHECK(d != NULL && d->id == 4);
	CHECK(shale_next_leaf(d, root) == NULL);
	CHECK(shale_prev_leaf(a, root) == NULL);
	CHECK(shale_prev_leaf(d, root)->id == 3);
	free_tree(root);
}

static void test_rotate_and_flip(void) {
	struct shale_node *root = fixture();
	shale_rotate_tree(root, 90);

	CHECK(root->split_type == TYPE_HORIZONTAL);
	CHECK(shale_first_extrema(root)->id == 2);

	shale_flip_tree(root, FLIP_HORIZONTAL);
	CHECK(shale_first_extrema(root)->id == 4);
	free_tree(root);
}

static void test_equalize_and_balance(void) {
	struct shale_node *root = fixture();
	shale_equalize_tree(root);
	CHECK(root->split_ratio == 0.5);
	CHECK(root->first_child->split_ratio == 0.5);
	CHECK(root->second_child->split_ratio == 0.5);

	root->split_ratio = 0.10;
	root->first_child->split_ratio = 0.10;
	root->second_child->split_ratio = 0.10;
	CHECK(shale_balance_tree(root) == 4);
	CHECK(root->split_ratio == 0.5);
	CHECK(root->first_child->split_ratio == 0.5);
	CHECK(root->second_child->split_ratio == 0.5);
	free_tree(root);
}

static void test_circulate(void) {
	struct shale_server server = {0};
	struct shale_node *root = fixture();
	struct shale_toplevel clients[4] = {0};
	struct shale_desktop desktop = {.root = root};
	int i = 0;

	for (struct shale_node *n = shale_first_extrema(root); n != NULL;
	     n = shale_next_leaf(n, root)) {
		clients[i].server = &server;
		n->client = &clients[i];
		clients[i].node = n;
		i++;
	}

	shale_circulate_leaves(&desktop, CIRCULATE_FORWARD);
	CHECK(shale_first_extrema(root)->client == &clients[3]);
	CHECK(clients[3].node == shale_first_extrema(root));

	shale_circulate_leaves(&desktop, CIRCULATE_BACKWARD);
	CHECK(shale_first_extrema(root)->client == &clients[0]);
	CHECK(clients[0].node == shale_first_extrema(root));
	free_tree(root);
}

/* A server with a scene, effect layers and animation profiles. */
static void setup_anim_server(struct shale_server *server, int w, int h) {
	setup_server(server, w, h);
	server->scene = wlr_scene_create();
	CHECK(server->scene != NULL);
	CHECK(shale_fx_scene_init(server));
	shale_anim_profile_store_init(server);
	wl_list_init(&server->outputs);
}

static void teardown_anim_server(struct shale_server *server) {
	wlr_scene_node_destroy(&server->scene->tree.node);
	shale_anim_profile_store_finish(server);
	teardown_server(server);
}

static void test_swap_clients_animates_from_previous_locations(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	shale_tree_insert_receptacle(&server);
	struct shale_node *left = shale_first_extrema(server.mon->desk->root);
	struct shale_node *right = shale_next_leaf(left, server.mon->desk->root);
	struct shale_toplevel a = {.server = &server, .node = left};
	struct shale_toplevel b = {.server = &server, .node = right};
	a.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	b.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	CHECK(a.scene_tree != NULL && b.scene_tree != NULL);
	left->client = &a;
	right->client = &b;
	a.last_outer_box = left->rectangle;
	b.last_outer_box = right->rectangle;
	a.has_outer_box = true;
	b.has_outer_box = true;
	struct wlr_box a_from = a.last_outer_box;
	struct wlr_box b_from = b.last_outer_box;

	shale_tree_swap_clients(&server, left, right);

	CHECK(a.node == right && b.node == left);
	CHECK(a.anim.active && b.anim.active);
	CHECK(a.anim.box_from.x == a_from.x);
	CHECK(a.anim.box_to.x == right->rectangle.x);
	CHECK(b.anim.box_from.x == b_from.x);
	CHECK(b.anim.box_to.x == left->rectangle.x);
	teardown_anim_server(&server);
}

/* shale-2jy: a show with no animation cancels a hide that is still running. */
static void test_instant_show_cancels_running_hide(void) {
	struct shale_server server;
	setup_anim_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *n = server.mon->desk->root;
	struct shale_toplevel t = {.server = &server, .node = n};
	t.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	CHECK(t.scene_tree != NULL);
	n->client = &t;
	t.last_outer_box = n->rectangle;
	t.has_outer_box = true;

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

static void test_edge_drop_changes_split_orientation(void) {
	struct shale_server server;
	setup_anim_server(&server, 400, 300);
	struct shale_node *a = leaf(1);
	struct shale_node *moving = leaf(2);
	struct shale_node *target = leaf(3);
	struct shale_node *stack = container(TYPE_HORIZONTAL, a, moving, 0.5);
	server.mon->desk->root = container(TYPE_VERTICAL, stack, target, 0.5);
	shale_apply_layout(&server, server.mon->desk->root, (struct wlr_box){0, 0, 400, 300});

	struct shale_toplevel toplevel = {
	    .server = &server,
	    .node = moving,
	};
	toplevel.scene_tree = wlr_scene_tree_create(shale_fx_layer(&server, SHALE_FX_TILED_NORMAL));
	moving->client = &toplevel;
	toplevel.last_outer_box = moving->rectangle;
	toplevel.has_outer_box = true;
	struct wlr_box moving_from = moving->rectangle;
	CHECK(shale_tree_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_EAST));
	CHECK(target->parent == moving->parent);
	CHECK(target->parent->split_type == TYPE_VERTICAL);
	CHECK(target->parent->first_child == target);
	CHECK(target->parent->second_child == moving);
	CHECK(shale_node_owning_desktop(&server, moving) == server.mon->desk);
	CHECK(toplevel.anim.active);
	CHECK(toplevel.anim.box_from.x == moving_from.x);
	CHECK(toplevel.anim.box_from.y == moving_from.y);
	CHECK(toplevel.anim.box_to.x == moving->rectangle.x);
	CHECK(toplevel.anim.box_to.y == moving->rectangle.y);
	teardown_anim_server(&server);
}

static void test_edge_drop_rejects_invalid_split_locations(void) {
	struct shale_server server;
	setup_server(&server, 150, 100);
	struct shale_node *moving = leaf(1);
	struct shale_node *target = leaf(2);
	server.mon->desk->root = container(TYPE_VERTICAL, moving, target, 0.5);
	shale_apply_layout(&server, server.mon->desk->root, (struct wlr_box){0, 0, 150, 100});
	struct shale_toplevel toplevel = {
	    .server = &server,
	    .node = moving,
	};
	moving->client = &toplevel;
	target->client = &(struct shale_toplevel){.server = &server, .node = target};

	/* Each half would be narrower than layout.min_window_width=80. */
	CHECK(!shale_tree_can_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_EAST));
	CHECK(!shale_tree_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_EAST));
	CHECK(server.mon->desk->root->first_child == moving);
	CHECK(server.mon->desk->root->second_child == target);

	/* Monocle has no visible edge insertion locations. */
	server.mon->desk->layout = DESKTOP_MONOCLE;
	CHECK(!shale_tree_can_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_SOUTH));
	teardown_server(&server);
}

static void test_edge_drop_rejects_existing_sibling_position(void) {
	struct shale_server server;
	setup_server(&server, 400, 300);
	struct shale_node *moving = leaf(1);
	struct shale_node *target = leaf(2);
	server.mon->desk->root = container(TYPE_HORIZONTAL, moving, target, 0.5);
	shale_apply_layout(&server, server.mon->desk->root, (struct wlr_box){0, 0, 400, 300});
	struct shale_toplevel toplevel = {
	    .server = &server,
	    .node = moving,
	};
	moving->client = &toplevel;
	target->client = &(struct shale_toplevel){.server = &server, .node = target};

	/* The top window is already north of its lower sibling. */
	CHECK(!shale_tree_can_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_NORTH));
	CHECK(!shale_tree_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_NORTH));
	CHECK(server.mon->desk->root->first_child == moving);
	CHECK(server.mon->desk->root->second_child == target);

	/* South reverses their order; west changes the split axis. */
	CHECK(shale_tree_can_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_SOUTH));
	CHECK(shale_tree_can_move_toplevel_to_edge(&server, &toplevel, target, SHALE_DROP_WEST));
	teardown_server(&server);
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

static void test_empty_desktop_preview_is_centered_and_scaled(void) {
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

static void free_tree(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	free_tree(n->first_child);
	free_tree(n->second_child);
	free(n->presel);
	free(n);
}

static void teardown_server(struct shale_server *server) {
	CHECK(shale_model_check(server));
	struct shale_monitor *m = server->mon_head;
	while (m != NULL) {
		struct shale_monitor *next = m->next;
		struct shale_desktop *d = m->desk_head;
		while (d != NULL) {
			struct shale_desktop *dnext = d->next;
			free_tree(d->root);
			free(d);
			d = dnext;
		}
		free(m);
		m = next;
	}
	shale_config_finish(server);
}

static void setup_server(struct shale_server *server, int w, int h) {
	*server = (struct shale_server){0};
	shale_config_init(server);
	shale_monitor_profile_store_init(server);
	shale_workspace_group_store_init(server);
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->popups);
	wl_list_init(&server->outputs);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
	shale_scratchpad_init(server);
	shale_monitor_init_single(server);
	server->mon->rectangle = (struct wlr_box){0, 0, w, h};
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
	wlr_scene_node_lower_to_bottom(&corners[3]->node);
	shale_border_rects_apply(edges, corners, SHALE_RECTS_RAISE);
	struct wlr_scene_node *top = wl_container_of(scene->tree.children.prev, top, link);
	CHECK(top == &corners[3]->node);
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
	struct shale_server server = {0};
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.popups);
	wl_list_init(&server.layer_surfaces);
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	shale_config_init(&server);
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
	struct shale_monitor monitor = {.rectangle = {0, 0, 1280, 800}};
	struct shale_output output = {.server = &server, .monitor = &monitor, .wlr_output = wo};
	shale_fx_blur_output_create(&output);
	struct wlr_scene_output *scene_output = wlr_scene_output_create(server.scene, wo);
	struct shale_node node = {.state = NODE_TILED, .rectangle = {40, 40, 200, 160}};
	struct shale_toplevel top = {
	    .server = &server, .node = &node, .rule_effects = {.blur = true}};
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
	struct shale_desktop monocle_desktop = {.layout = DESKTOP_MONOCLE, .root = &node};
	monitor.desk_head = &monocle_desktop;
	server.mon_head = &monitor;
	shale_fx_blur_prepare_output(&output);
	CHECK(!top.blur_automatic_cache);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	CHECK(top.blur_stats.blocker == &back->node);
	monocle_desktop.layout = DESKTOP_TILED;
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	server.mon_head = NULL;
	monitor.desk_head = NULL;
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
	node.state = NODE_FLOATING;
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
	/* A window in the scratchpad has no node. */
	top.node = NULL;
	wlr_scene_node_set_position(&back->node, 60, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_LIVE_BACKDROP);
	wlr_scene_node_set_position(&back->node, 700, 60);
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur_stats.path == SHALE_BLUR_PATH_CACHED);
	top.node = &node;
	shale_config_set(&server, "blur.tiled_backdrop", "exact");
	top.rule_effects.blur_xray_set = true;
	top.rule_effects.blur_xray = true;
	shale_fx_blur_prepare_output(&output);
	CHECK(top.blur->should_only_blur_bottom_layer);
	CHECK(!top.blur_automatic_cache);
	top.rule_effects.blur_xray = false;
	node.state = NODE_TILED;
	/* A part outside the screen does not count, unless another screen shows it. */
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
	struct shale_config_entry *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &server.config.entries, link) {
		wl_list_remove(&entry->link);
		free(entry);
	}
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
	shale_tree_insert_receptacle(&server);
	struct shale_node *node = server.mon->desk->root;
	node->rectangle = (struct wlr_box){100, 50, 100, 100};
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
	    .node = node,
	    .xdg_toplevel = &xdg_top,
	};
	node->client = &top;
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
	    .box_from = node->rectangle,
	    .box_to = node->rectangle,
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
	node->rectangle.width = 50;
	node->rectangle.height = 50;
	top.anim.box_from = top.anim.box_to = node->rectangle;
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
	node->rectangle.width = 100;
	node->rectangle.height = 100;
	top.anim.box_from = top.anim.box_to = node->rectangle;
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

static void test_automatic_insertion_policy(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	CHECK(server.mon->desk->root != NULL);
	CHECK(server.mon->desk->root->rectangle.width == 200);
	CHECK(server.mon->desk->root->rectangle.height == 100);

	struct shale_node *first = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	CHECK(server.mon->desk->root->split_type == TYPE_VERTICAL);
	CHECK(server.mon->desk->root->first_child == first);
	CHECK(server.mon->desk->focus == server.mon->desk->root->second_child);
	teardown_server(&server);
}

static void test_preselection_insertion(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *first = server.mon->desk->root;
	first->presel = calloc(1, sizeof(*first->presel));
	first->presel->split_dir = DIR_WEST;
	first->presel->split_ratio = 0.25;

	shale_tree_insert_receptacle(&server);
	CHECK(server.mon->desk->root->split_type == TYPE_VERTICAL);
	CHECK(server.mon->desk->root->split_ratio == 0.25);
	CHECK(server.mon->desk->root->second_child == first);
	CHECK(server.mon->desk->focus == server.mon->desk->root->first_child);
	CHECK(first->presel == NULL);
	teardown_server(&server);
}

static void test_third_insert_keeps_grandparent_intact(void) {
	struct shale_server server;
	setup_server(&server, 300, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *c1 = server.mon->desk->root;
	CHECK(c1->first_child == a);
	shale_tree_insert_receptacle(&server);

	CHECK(server.mon->desk->root == c1);
	CHECK(c1->first_child == a);
	CHECK(a->parent == c1);

	int leaves = 0;
	struct shale_node *n = shale_first_extrema(server.mon->desk->root);
	while (n != NULL && leaves < 10) {
		leaves++;
		n = shale_next_leaf(n, server.mon->desk->root);
	}
	CHECK(leaves == 3);
	teardown_server(&server);
}

static void test_receptacle_insertion(void) {
	struct shale_server server;
	setup_server(&server, 100, 100);

	shale_tree_insert_receptacle(&server);
	shale_tree_insert_receptacle(&server);

	int leaves = 0;
	for (struct shale_node *n = shale_first_extrema(server.mon->desk->root); n != NULL;
	     n = shale_next_leaf(n, server.mon->desk->root)) {
		CHECK(n->client == NULL);
		leaves++;
	}
	CHECK(leaves == 2);
	teardown_server(&server);
}

static void test_remove_prefers_sibling_before_focus_history(void) {
	struct shale_server server;
	setup_server(&server, 300, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b = server.mon->desk->focus;
	shale_tree_insert_receptacle(&server);
	struct shale_node *c = server.mon->desk->focus;

	shale_history_add(&server, b);
	shale_history_add(&server, a);
	shale_history_add(&server, c);

	struct shale_toplevel fake = {.server = &server, .node = c};
	shale_tree_remove_toplevel(&server, &fake);

	CHECK(fake.node == NULL);
	CHECK(server.mon->desk->focus == b);
	CHECK(shale_history_last_node(&server, c) == a);

	shale_history_remove(&server, a);
	shale_history_remove(&server, b);
	shale_history_remove(&server, c);
	teardown_server(&server);
}

static void test_detach_and_reattach_receptacle(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b = server.mon->desk->focus;
	struct shale_toplevel fake = {.server = &server, .node = b};

	CHECK(shale_tree_detach_toplevel(&server, &fake));
	CHECK(b->parent == NULL);
	CHECK(server.mon->desk->root == a);
	CHECK(server.mon->desk->focus == a);

	CHECK(shale_tree_reattach_toplevel(&server, &fake));
	CHECK(server.mon->desk->root != NULL && !shale_is_leaf(server.mon->desk->root));
	CHECK(fake.node == b);
	CHECK(server.mon->desk->focus == b);
	teardown_server(&server);
}

static void test_reattach_targets_explicit_desktop(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	struct shale_desktop *source = server.mon->desk;
	struct shale_desktop *dest = shale_monitor_add_desktop(&server, server.mon, "other");
	shale_tree_insert_receptacle(&server);
	struct shale_node *node = source->root;
	struct shale_toplevel fake = {.server = &server, .node = node};

	CHECK(shale_tree_detach_toplevel(&server, &fake));
	CHECK(shale_tree_reattach_toplevel_on_desktop(&server, &fake, dest));
	CHECK(source->root == NULL);
	CHECK(dest->root == node);
	CHECK(shale_node_owning_desktop(&server, node) == dest);
	teardown_server(&server);
}

static void test_detach_toplevel_keeps_history_entry(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b = server.mon->desk->focus;
	struct shale_toplevel fake = {.server = &server, .node = b};

	shale_history_add(&server, a);
	shale_history_add(&server, b);

	CHECK(shale_tree_detach_toplevel(&server, &fake));
	CHECK(shale_history_last_node(&server, a) == b);
	struct shale_server other; /* shale-1h2: each server has its own history */
	setup_server(&other, 200, 100);
	CHECK(shale_history_last_node(&other, NULL) == NULL);
	teardown_server(&other);

	shale_history_remove(&server, a);
	shale_history_remove(&server, b);
	free(b);
	teardown_server(&server);
}

static void test_remove_floating_toplevel_purges_history(void) {
	struct shale_server server;
	setup_server(&server, 300, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b = server.mon->desk->focus;
	shale_tree_insert_receptacle(&server);
	struct shale_node *c = server.mon->desk->focus;
	struct shale_toplevel floating = {.server = &server, .node = b};
	struct shale_floating_entry *entry = calloc(1, sizeof(*entry));
	entry->toplevel = &floating;
	wl_list_insert(&server.floating.entries, &entry->link);
	floating.floating_entry = entry;

	shale_history_add(&server, a);
	shale_history_add(&server, b);
	shale_history_add(&server, c);

	CHECK(shale_tree_detach_toplevel(&server, &floating));
	CHECK(shale_history_last_node(&server, c) == b);
	shale_tree_remove_floating_toplevel(&server, &floating);
	CHECK(shale_history_last_node(&server, c) == a);

	struct shale_toplevel close_c = {.server = &server, .node = c};
	shale_tree_remove_toplevel(&server, &close_c);
	CHECK(server.mon->desk->focus == a);
	struct shale_toplevel close_a = {.server = &server, .node = a};
	shale_tree_remove_toplevel(&server, &close_a);
	CHECK(server.mon->desk->root == NULL);
	teardown_server(&server);
}

/* shale-7s4: a desktop switch returns focus to the desktop's last focused window. */
static void init_focus_toplevel(struct shale_server *server, struct shale_toplevel *top) {
	top->server = server;
	top->scene_tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_TILED_NORMAL));
}

static struct shale_toplevel *add_tiled(struct shale_server *server, struct shale_toplevel *top) {
	init_focus_toplevel(server, top);
	shale_tree_insert_receptacle(server);
	top->node = server->mon->desk->focus;
	top->node->client = top;
	return top;
}

static struct shale_toplevel *add_floating(struct shale_server *server,
					   struct shale_toplevel *top) {
	init_focus_toplevel(server, top);
	top->node = shale_make_node(server);
	top->node->state = NODE_FLOATING;
	top->node->client = top;
	top->floating_entry = calloc(1, sizeof(*top->floating_entry));
	top->floating_entry->toplevel = top;
	top->floating_entry->desktop = server->mon->desk;
	wl_list_insert(server->floating.entries.prev, &top->floating_entry->link);
	return top;
}

static void test_desktop_focus_target_skips_closed_and_moved_window(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 100);
	struct shale_desktop *d = server.mon->desk;
	struct shale_desktop *other = shale_monitor_add_desktop(&server, server.mon, "other");
	struct shale_toplevel a = {.server = &server}, b = a, c = a;
	add_tiled(&server, &a);
	add_tiled(&server, &b);
	add_tiled(&server, &c);

	shale_desktop_note_focus(&server, &c);
	server.mon->desk = other; /* switched away: removal does not refocus through the seat */
	shale_tree_remove_toplevel(&server, &c);
	CHECK(shale_desktop_focus_target(&server, d) == &b);

	shale_desktop_note_focus(&server, &b);
	CHECK(shale_tree_detach_toplevel(&server, &b));
	CHECK(shale_tree_reattach_toplevel_on_desktop(&server, &b, other));
	CHECK(shale_desktop_focus_target(&server, d) == &a);
	CHECK(shale_desktop_focus_target(&server, other) == &b);
	server.mon->desk = d;
	shale_history_remove(&server, a.node);
	shale_history_remove(&server, b.node);
	teardown_anim_server(&server);
}

static void test_desktop_focus_target_prefers_last_focused_floating(void) {
	struct shale_server server;
	setup_anim_server(&server, 300, 100);
	struct shale_desktop *d = server.mon->desk;
	struct shale_toplevel f = {.server = &server}, g = f, a = f;
	add_floating(&server, &f);
	add_floating(&server, &g);
	CHECK(shale_desktop_focus_target(&server, d) == &g);

	add_tiled(&server, &a);
	shale_desktop_note_focus(&server, &a);
	shale_desktop_note_focus(&server, &f);
	CHECK(shale_desktop_focus_target(&server, d) == &f);
	g.node->state = NODE_FULLSCREEN; /* it is in front of f */
	CHECK(shale_desktop_focus_target(&server, d) == &g);
	g.node->state = NODE_FLOATING;
	shale_desktop_note_focus(&server, &a);
	CHECK(shale_desktop_focus_target(&server, d) == &a);

	shale_desktop_note_focus(&server, &f);
	shale_tree_remove_floating_toplevel(&server, &f);
	struct shale_toplevel *next = shale_desktop_focus_target(&server, d);
	CHECK(next == &g || next == &a);
	shale_tree_remove_floating_toplevel(&server, &g);
	CHECK(shale_desktop_focus_target(&server, d) == &a);
	shale_history_remove(&server, a.node);
	teardown_anim_server(&server);
}

static void test_monocle_layout_receptacles(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b = server.mon->desk->focus;

	server.mon->desk->layout = DESKTOP_MONOCLE;
	shale_tree_relayout(&server);

	CHECK(a->rectangle.x == 0);
	CHECK(a->rectangle.y == 0);
	CHECK(a->rectangle.width == 200);
	CHECK(a->rectangle.height == 100);
	CHECK(b->rectangle.x == 0);
	CHECK(b->rectangle.y == 0);
	CHECK(b->rectangle.width == 200);
	CHECK(b->rectangle.height == 100);
	teardown_server(&server);
}

static void test_monocle_borderless_suppresses_corner_radius(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	shale_config_set(&server, "corner.radius", "11");

	shale_tree_insert_receptacle(&server);
	struct shale_node *n = server.mon->desk->root;
	struct shale_toplevel top = {
	    .server = &server,
	    .node = n,
	    .rule_effects = {.corner_radius_set = true, .corner_radius = 7}};

	server.mon->desk->layout = DESKTOP_MONOCLE;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);

	shale_config_set(&server, "borderless_monocle", "false");
	CHECK(shale_toplevel_effective_corner_radius(&top) == 7);

	top.rule_effects.corner_radius_set = false;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 11);
	teardown_server(&server);
}

static void test_layout_minimum_size_clamps_split(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	shale_config_set(&server, "layout.min_window_width", "100");
	shale_config_set(&server, "layout.min_window_height", "80");

	struct shale_node *a = leaf(1);
	struct shale_node *b = leaf(2);
	server.mon->desk->root = container(TYPE_VERTICAL, a, b, 0.01);
	shale_tree_relayout(&server);
	CHECK(a->rectangle.width == 100);
	CHECK(b->rectangle.width == 200);

	server.mon->desk->root->split_type = TYPE_HORIZONTAL;
	server.mon->desk->root->split_ratio = 0.99;
	shale_tree_relayout(&server);
	CHECK(a->rectangle.height == 120);
	CHECK(b->rectangle.height == 80);

	shale_config_set(&server, "layout.min_window_width", "0");
	shale_config_set(&server, "layout.min_window_height", "0");
	shale_config_set(&server, "layout.min_window_width_ratio", "0.10");
	shale_config_set(&server, "layout.min_window_height_ratio", "0.10");
	server.mon->desk->root->split_type = TYPE_VERTICAL;
	server.mon->desk->root->split_ratio = 0.01;
	shale_tree_relayout(&server);
	CHECK(a->rectangle.width == 30);
	CHECK(b->rectangle.width == 270);

	server.mon->desk->root->split_type = TYPE_HORIZONTAL;
	server.mon->desk->root->split_ratio = 0.99;
	shale_tree_relayout(&server);
	CHECK(a->rectangle.height == 180);
	CHECK(b->rectangle.height == 20);
	teardown_server(&server);
}

static void test_split_leaf_even_builds_nested_slots(void) {
	struct shale_server server;
	setup_server(&server, 400, 300);
	server.scene = wlr_scene_create();

	shale_tree_insert_receptacle(&server);
	struct shale_node *left = server.mon->desk->root;
	CHECK(shale_tree_split_leaf_even(&server, DIR_EAST, left, 2));
	struct shale_node *right = shale_second_extrema(server.mon->desk->root);
	CHECK(right != NULL && right != left);
	CHECK(shale_tree_split_leaf_even(&server, DIR_SOUTH, right, 3));

	int count = 0;
	struct shale_node *leaves[4] = {0};
	for (struct shale_node *n = shale_first_extrema(server.mon->desk->root); n != NULL;
	     n = shale_next_leaf(n, server.mon->desk->root)) {
		leaves[count++] = n;
	}
	REQUIRE(count == 4);
	REQUIRE(leaves[0] != NULL);
	CHECK(leaves[0] == left);
	CHECK(leaves[0]->rectangle.x == 0);
	CHECK(leaves[0]->rectangle.y == 0);
	CHECK(leaves[0]->rectangle.width == 200);
	CHECK(leaves[0]->rectangle.height == 300);
	for (int i = 1; i < 4; i++) {
		REQUIRE(leaves[i] != NULL);
		CHECK(leaves[i]->accepts_next_client);
		CHECK(leaves[i]->queued.fill != NULL);
		for (int j = 0; j < 4; j++) {
			CHECK(leaves[i]->queued.edge[j] != NULL);
		}
		CHECK(leaves[i]->rectangle.x == 200);
		CHECK(leaves[i]->rectangle.width == 200);
		CHECK(leaves[i]->rectangle.height == 100);
	}
	CHECK(leaves[1]->rectangle.y == 0);
	CHECK(leaves[2]->rectangle.y == 100);
	CHECK(leaves[3]->rectangle.y == 200);

	struct shale_toplevel filled[3] = {0};
	for (int i = 0; i < 3; i++) {
		filled[i].server = &server;
		filled[i].scene_tree = wlr_scene_tree_create(&server.scene->tree);
		shale_tree_insert_toplevel_on_desktop(&server, &filled[i], server.mon->desk);
		CHECK(filled[i].node == leaves[i + 1]);
		CHECK(leaves[i + 1]->client == &filled[i]);
		CHECK(!leaves[i + 1]->accepts_next_client);
		CHECK(leaves[i + 1]->queued.fill == NULL);
		for (int j = 0; j < 4; j++) {
			CHECK(leaves[i + 1]->queued.edge[j] == NULL);
		}
	}
	count = 0;
	for (struct shale_node *n = shale_first_extrema(server.mon->desk->root); n != NULL;
	     n = shale_next_leaf(n, server.mon->desk->root)) {
		count++;
	}
	CHECK(count == 4);
	CHECK(!shale_tree_split_leaf_even(&server, DIR_SOUTH, left, 20));
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
}

static void test_scoped_config_drives_layout(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);

	shale_tree_insert_receptacle(&server);
	struct shale_node *n = server.mon->desk->root;
	CHECK(n->rectangle.x == 0);
	CHECK(n->rectangle.width == 200);

	shale_config_set_for_monitor(&server, server.mon,
				     (struct shale_config_kv){"window_gap", "10"}, false);
	shale_tree_relayout(&server);
	CHECK(n->rectangle.x == 10);
	CHECK(n->rectangle.width == 180);

	shale_config_set_for_desktop(&server, server.mon->desk,
				     (struct shale_config_kv){"window_gap", "20"}, false);
	shale_tree_relayout(&server);
	CHECK(n->rectangle.x == 20);
	CHECK(n->rectangle.width == 160);
	teardown_server(&server);
}

/* shale-k8s: a floating window on an unfocused desktop uses that desktop's scoped config. */
static void test_floating_node_uses_own_desktop_config(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_desktop *other = shale_monitor_add_desktop(&server, server.mon, "other");
	shale_config_set_for_desktop(&server, server.mon->desk,
				     (struct shale_config_kv){"border_width", "3"}, false);
	shale_config_set_for_desktop(&server, other, (struct shale_config_kv){"border_width", "9"},
				     false);
	struct shale_node *n = leaf(1);
	n->state = NODE_FLOATING;
	struct shale_toplevel top = {.server = &server, .node = n};
	struct shale_floating_entry entry = {.toplevel = &top, .desktop = other};
	n->client = &top;
	top.floating_entry = &entry;

	CHECK(shale_focused_desktop(&server) != other);
	CHECK(shale_toplevel_border_width(&top) == 9);
	CHECK(shale_toplevel_config_desktop(&top) == other);

	free(n);
	teardown_server(&server);
}

/* Each scope setter writes its scoped key; only the Lua ones are cleared on reload. */
static void test_scoped_config_setters_key_and_owner(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	struct shale_monitor *m = server.mon;
	struct shale_desktop *d = m->desk;
	struct shale_config_kv ipc = {"window_gap", "7"};
	struct shale_config_kv lua = {"window_gap_inner", "9"};

	CHECK(shale_config_set_for_monitor(&server, m, ipc, false));
	CHECK(shale_config_set_for_monitor(&server, m, lua, true));
	CHECK(shale_config_set_for_desktop(&server, d, ipc, false));
	CHECK(shale_config_set_for_desktop(&server, d, lua, true));
	CHECK(shale_config_set_for_role(&server, "dock", ipc, false));
	CHECK(shale_config_set_for_role(&server, "dock", lua, true));
	CHECK(!shale_config_set_for_monitor(&server, NULL, ipc, false));
	CHECK(!shale_config_set_for_desktop(&server, NULL, lua, true));
	CHECK(!shale_config_set_for_role(&server, "", ipc, false));
	CHECK(!shale_config_set_for_role(&server, NULL, lua, true));

	char key[64];
	snprintf(key, sizeof(key), "monitor:%u:window_gap_inner", m->id);
	CHECK(strcmp(shale_config_get(&server, key), "9") == 0);
	snprintf(key, sizeof(key), "desktop:%u:window_gap", d->id);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);
	CHECK(strcmp(shale_config_get(&server, "role:dock:window_gap_inner"), "9") == 0);

	CHECK(shale_config_clear_lua_owned(&server, NULL, 0));
	snprintf(key, sizeof(key), "monitor:%u:window_gap_inner", m->id);
	CHECK(shale_config_get(&server, key) == NULL);
	snprintf(key, sizeof(key), "desktop:%u:window_gap_inner", d->id);
	CHECK(shale_config_get(&server, key) == NULL);
	CHECK(shale_config_get(&server, "role:dock:window_gap_inner") == NULL);
	snprintf(key, sizeof(key), "monitor:%u:window_gap", m->id);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);
	snprintf(key, sizeof(key), "desktop:%u:window_gap", d->id);
	CHECK(strcmp(shale_config_get(&server, key), "7") == 0);
	CHECK(strcmp(shale_config_get(&server, "role:dock:window_gap"), "7") == 0);
	teardown_server(&server);
}

/* shale-tzy.1.19: the model check passes a sound model and names a broken desktop ring. */
static void test_model_check_rejects_broken_ring(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_monitor *m = server.mon;
	struct shale_desktop *second = shale_monitor_add_desktop(&server, m, "two");
	CHECK(shale_model_check(&server));

	second->prev = NULL;
	CHECK(!shale_model_check(&server));
	second->prev = m->desk_head;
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

	struct shale_monitor *b = calloc(1, sizeof(*b));
	b->id = 99;
	b->rectangle = (struct wlr_box){300, 0, 400, 100};
	a->next = b;
	b->prev = a;
	server.mon_tail = b;
	struct shale_desktop *bd = calloc(1, sizeof(*bd));
	bd->layout = DESKTOP_TILED;
	bd->monitor = b;
	b->desk = bd;
	b->desk_head = bd;
	b->desk_tail = bd;

	shale_tree_insert_receptacle(&server);
	struct shale_node *a_leaf = a->desk->root;

	server.mon = b;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b_leaf = bd->root;
	server.mon = a;

	shale_tree_relayout_monitor(&server, a);
	shale_tree_relayout_monitor(&server, b);
	CHECK(a_leaf->rectangle.width == 300);
	CHECK(a_leaf->rectangle.height == 200);
	CHECK(b_leaf->rectangle.x == 300);
	CHECK(b_leaf->rectangle.width == 400);
	CHECK(b_leaf->rectangle.height == 100);

	a->rectangle = (struct wlr_box){0, 0, 150, 100};
	shale_tree_relayout_monitor(&server, a);
	CHECK(a_leaf->rectangle.width == 150);
	CHECK(a_leaf->rectangle.height == 100);
	CHECK(b_leaf->rectangle.width == 400);
	CHECK(b_leaf->rectangle.height == 100);
	teardown_server(&server);
}

static void test_monitor_bind_output_ordering(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_monitor *bootstrap = server.mon_head;

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_output out_c = {0};

	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 1920, 1080});
	CHECK(a == bootstrap);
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
	setup_server(&server, 300, 200);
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
	struct shale_monitor *laptop = shale_monitor_bind_output(&server, &old_laptop, "eDP-1",
								 (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *external = shale_monitor_bind_output(
	    &server, &old_external, "DP-2", (struct wlr_box){300, 0, 300, 200});
	struct shale_desktop *laptop_desktop = laptop->desk;
	struct shale_desktop *external_desktop = external->desk;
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
	CHECK(rebound_external->desk == external_desktop);
	CHECK(rebound_laptop->desk == laptop_desktop);
	CHECK(!rebound_external->session_suspended);
	CHECK(!rebound_laptop->session_suspended);
	shale_output_reconcile_session_resume(&server);
	CHECK(server.mon_head == laptop);
	CHECK(server.mon_tail == external);
	CHECK(laptop->desk == laptop_desktop);
	CHECK(external->desk == external_desktop);
	teardown_server(&server);
}

static void test_monitor_resume_applies_unplug_to_missing_identity(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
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

static void test_unplug_focused_monitor_merges_desktops(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_desktop *a_desk = a->desk;

	server.mon = a;
	shale_tree_insert_receptacle(&server);
	struct shale_node *a_leaf = a_desk->root;
	server.mon = b;
	shale_tree_insert_receptacle(&server);
	struct shale_desktop *b_desk = b->desk;
	struct shale_node *b_leaf = b_desk->root;

	server.mon = b;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));

	CHECK(server.mon == a);
	CHECK(shale_focused_desktop(&server) == a_desk);
	CHECK(server.mon_head == a && server.mon_tail == a);
	CHECK(a->prev == NULL && a->next == NULL);
	/* shale-y9w.1.1: b's ring follows a's as guests; nothing merges. */
	CHECK(a->desk_head == a_desk);
	CHECK(a->desk_tail == b_desk);
	CHECK(a_desk->monitor == a && b_desk->monitor == a);
	CHECK(a_desk->root == a_leaf && b_desk->root == b_leaf);
	CHECK(shale_node_owning_desktop(&server, b_leaf) == b_desk);
	CHECK(a_desk->home[0] == '\0');
	CHECK(b_desk->home[0] != '\0' && b_desk->home_visible);
	teardown_server(&server);
}

static void test_unplug_background_monitor_keeps_focus(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_desktop *a_desk = a->desk;

	server.mon = a;
	shale_tree_insert_receptacle(&server);
	struct shale_node *a_leaf = a_desk->root;
	server.mon = b;
	shale_tree_insert_receptacle(&server);
	struct shale_desktop *b_desk = b->desk;
	struct shale_node *b_leaf = b_desk->root;

	server.mon = a;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));

	CHECK(server.mon == a);
	CHECK(a->desk == a_desk);
	CHECK(a->desk_head == a_desk);
	CHECK(a->desk_tail == b_desk);
	CHECK(shale_node_owning_desktop(&server, a_leaf) == a_desk);
	CHECK(shale_node_owning_desktop(&server, b_leaf) == b_desk);
	teardown_server(&server);
}

/* shale-y9w.1.1: a monitor with no desktops shows the unplugged visible desktop, and a guest
 * that the user moves loses its home tag. */
static void test_unplug_onto_empty_monitor_shows_visible_desktop(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_desktop *a_only = a->desk;
	a->desk = NULL;
	a->desk_head = NULL;
	a->desk_tail = NULL;
	struct shale_desktop *b_second = shale_monitor_add_desktop(&server, b, "2");
	b->desk = b_second;

	server.mon = a;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(a->desk == b_second);
	CHECK(b_second->home[0] != '\0');

	struct shale_output out_c = {0};
	struct shale_monitor *c =
	    shale_monitor_bind_output(&server, &out_c, "C", (struct wlr_box){300, 0, 300, 200});
	char err[64];
	CHECK(shale_desktop_move_to_monitor(&server, b_second, c, err, sizeof(err)));
	CHECK(b_second->home[0] == '\0' && !b_second->home_visible);

	/* A swap with a desktop of another monitor is such a move too. */
	server.mon = a;
	shale_monitor_unbind_output(&server, c);
	CHECK(b_second->monitor == a && b_second->home[0] != '\0');
	struct shale_output out_d = {0};
	struct shale_monitor *d =
	    shale_monitor_bind_output(&server, &out_d, "D", (struct wlr_box){300, 0, 300, 200});
	CHECK(shale_desktop_swap(&server, b_second, d->desk, err, sizeof(err)));
	CHECK(b_second->monitor == d && b_second->home[0] == '\0' && !b_second->home_visible);
	free(a_only);
	teardown_server(&server);
}

static void test_floating_toplevel_monitor_uses_geometry(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});

	struct shale_node n = {0};
	struct shale_toplevel toplevel = {0};
	struct shale_floating_entry entry = {0};
	n.state = NODE_FLOATING;
	n.rectangle = (struct wlr_box){360, 40, 100, 100};
	toplevel.node = &n;
	toplevel.floating_entry = &entry;

	CHECK(shale_toplevel_monitor(&server, &toplevel) == b);
	n.rectangle = (struct wlr_box){40, 40, 100, 100};
	CHECK(shale_toplevel_monitor(&server, &toplevel) == a);
	teardown_server(&server);
}

static void test_floating_move_changes_desktop_at_monitor_center(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_node node = {
	    .state = NODE_FLOATING,
	    .rectangle = {350, 40, 100, 100},
	};
	struct shale_toplevel toplevel = {
	    .server = &server,
	    .node = &node,
	};
	struct shale_floating_entry entry = {
	    .toplevel = &toplevel,
	    .desktop = a->desk,
	};
	toplevel.floating_entry = &entry;
	server.focused_toplevel = &toplevel;
	server.mon = a;

	shale_floating_update_desktop(&toplevel);
	CHECK(entry.desktop == b->desk);
	CHECK(server.mon == b);
	teardown_server(&server);
}

static void test_unplug_monitor_migrates_floating_toplevel(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});

	struct shale_node n = {0};
	struct shale_toplevel toplevel = {0};
	struct shale_floating_entry entry = {0};
	n.state = NODE_FLOATING;
	n.rectangle = (struct wlr_box){360, 40, 100, 100};
	toplevel.node = &n;
	toplevel.floating_entry = &entry;
	entry.toplevel = &toplevel;
	entry.desktop = b->desk;
	wl_list_insert(&server.floating.entries, &entry.link);

	CHECK(shale_toplevel_monitor(&server, &toplevel) == b);
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(server.mon_head == a && server.mon_tail == a);
	/* shale-bf9.22: the entry keeps a live desktop, now a guest on a. */
	CHECK(entry.desktop->monitor == a);
	CHECK(shale_toplevel_monitor(&server, &toplevel) == a);
	CHECK(n.rectangle.x >= a->rectangle.x);
	CHECK(n.rectangle.x + n.rectangle.width <= a->rectangle.x + a->rectangle.width);
	CHECK(n.rectangle.y >= a->rectangle.y);
	CHECK(n.rectangle.y + n.rectangle.height <= a->rectangle.y + a->rectangle.height);

	wl_list_remove(&entry.link);
	teardown_server(&server);
}

/* A floating window on desktop d; the caller removes f->entry.link before teardown. */
struct floating_window {
	struct shale_node node;
	struct shale_toplevel toplevel;
	struct shale_floating_entry entry;
};

static void add_floating_window(struct shale_server *server, struct floating_window *f,
				struct shale_desktop *d, struct wlr_box box) {
	*f = (struct floating_window){0};
	f->node.state = NODE_FLOATING;
	f->node.rectangle = box;
	f->toplevel.node = &f->node;
	f->toplevel.floating_entry = &f->entry;
	f->entry.toplevel = &f->toplevel;
	f->entry.desktop = d;
	wl_list_insert(&server->floating.entries, &f->entry.link);
}

static bool box_inside(struct wlr_box r, struct wlr_box m) {
	return r.x >= m.x && r.y >= m.y && r.x + r.width <= m.x + m.width &&
	       r.y + r.height <= m.y + m.height;
}

/* shale-bf9.23: 'group -m' on a parked role moves its desktops; they must point at the
 * destination, not at the parked monitor that reclaim frees. */
static void test_reclaim_parked_role_moves_desktops(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	shale_monitor_role_declare(&server, (struct shale_identity_name){"x:y:B", "side"},
				   ROLE_POLICY_PARK, NULL, false);
	snprintf(b->role, sizeof(b->role), "%s", "side");
	struct shale_desktop *b_desk = b->desk;
	server.mon = b;
	shale_tree_insert_receptacle(&server);
	struct shale_node *b_leaf = b_desk->root;
	struct floating_window f;
	add_floating_window(&server, &f, b_desk, (struct wlr_box){450, 40, 100, 100});

	server.mon = a;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(b->output == NULL);
	char err[128] = "";
	CHECK(shale_workspace_role_reclaim(&server, "side", a, err, sizeof(err)));
	CHECK(shale_model_check(&server));

	CHECK(server.mon_head == a && server.mon_tail == a);
	CHECK(a->desk != NULL && a->desk_tail == b_desk);
	CHECK(strcmp(b_desk->role, "side") == 0);
	for (struct shale_desktop *d = a->desk_head; d != NULL; d = d->next) {
		CHECK(d->monitor == a);
	}
	CHECK(shale_node_owning_desktop(&server, b_leaf) == b_desk);
	/* shale-6tm: the reclaimed floating window must be on screen, not at x=450. */
	CHECK(box_inside(f.node.rectangle, a->rectangle));
	wl_list_remove(&f.entry.link);
	teardown_server(&server);
	shale_workspace_group_store_clear(&server);
}

/* shale-6tm review: the ownership pass moves only windows that sit on another monitor. */
static void test_desktop_ownership_keeps_placed_floating_windows(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 0, 0});
	struct floating_window overhang;
	struct floating_window unsized;
	add_floating_window(&server, &overhang, a->desk, (struct wlr_box){220, 40, 100, 100});
	add_floating_window(&server, &unsized, b->desk, (struct wlr_box){360, 40, 100, 100});

	shale_monitor_update_desktop_ownership(&server, a);
	shale_monitor_update_desktop_ownership(&server, b);
	CHECK(overhang.node.rectangle.x == 220); /* dragged half off its own monitor */
	CHECK(unsized.node.rectangle.x == 360);	 /* the monitor has no size yet */

	wl_list_remove(&overhang.entry.link);
	wl_list_remove(&unsized.entry.link);
	teardown_server(&server);
}

/* y9w.9 review: a monitor that holds guests of its own identity (two identical panels) keeps
 * its empty desktop on restore; the guests are not on another monitor. */
static void test_restore_home_ignores_own_guests(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "B", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	struct shale_desktop *a_desk = a->desk;
	server.mon = a;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(a->desk_tail->home[0] != '\0');

	shale_monitor_restore_home(&server, a);
	CHECK(shale_model_check(&server));
	CHECK(a->desk_head == a_desk);
	CHECK(a->desk == a_desk);
	teardown_server(&server);
}

/* shale-6tm: a floating window follows its collapsed role back to the reconnected monitor. */
static void test_restore_role_moves_floating_window(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 300, 200});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){300, 0, 300, 200});
	shale_monitor_role_declare(&server, (struct shale_identity_name){"x:y:B", "side"},
				   ROLE_POLICY_COLLAPSE, NULL, false);
	snprintf(b->role, sizeof(b->role), "%s", "side");
	struct floating_window f;
	add_floating_window(&server, &f, b->desk, (struct wlr_box){360, 40, 100, 100});

	server.mon = a;
	shale_monitor_unbind_output(&server, b);
	CHECK(shale_model_check(&server));
	CHECK(box_inside(f.node.rectangle, a->rectangle));

	struct shale_output out_c = {0};
	struct shale_monitor *c =
	    shale_monitor_bind_output(&server, &out_c, "B", (struct wlr_box){300, 0, 300, 200});
	shale_monitor_restore_home(&server, c);
	CHECK(shale_model_check(&server));
	CHECK(shale_toplevel_monitor(&server, &f.toplevel) == c);
	CHECK(box_inside(f.node.rectangle, c->rectangle));

	wl_list_remove(&f.entry.link);
	teardown_server(&server);
	shale_workspace_group_store_clear(&server);
}

/* shale-bf9.42: a floating window keeps its desktop from being removed and freed. */
static void test_desktop_with_floating_window_is_not_empty(void) {
	struct shale_server server;
	setup_server(&server, 300, 200);
	struct shale_desktop *d = shale_monitor_add_desktop(&server, server.mon, "float");
	struct shale_toplevel toplevel = {0};
	struct shale_floating_entry entry = {.toplevel = &toplevel, .desktop = d};
	wl_list_insert(&server.floating.entries, &entry.link);
	char err[128] = "";
	const char names[][64] = {"1"};

	CHECK(!shale_desktop_remove(&server, d, err, sizeof(err)));
	CHECK(strstr(err, "not empty") != NULL);
	CHECK(!shale_monitor_reset_desktops(&server, server.mon, names, 1, err, sizeof(err)));
	CHECK(server.mon->desk_tail == d);

	wl_list_remove(&entry.link);
	teardown_server(&server);
}

static void test_tree_find_fence(void) {
	struct shale_node *a = leaf(1);
	struct shale_node *b = leaf(2);
	struct shale_node *c = leaf(3);
	a->rectangle = (struct wlr_box){0, 0, 100, 50};
	b->rectangle = (struct wlr_box){0, 50, 100, 50};
	c->rectangle = (struct wlr_box){100, 0, 100, 100};

	struct shale_node *left = container(TYPE_HORIZONTAL, a, b, 0.5);
	left->rectangle = (struct wlr_box){0, 0, 100, 100};
	struct shale_node *root = container(TYPE_VERTICAL, left, c, 0.5);
	root->rectangle = (struct wlr_box){0, 0, 200, 100};

	CHECK(shale_tree_find_fence(a, DIR_EAST) == root);
	CHECK(shale_tree_find_fence(a, DIR_SOUTH) == left);
	CHECK(shale_tree_find_fence(a, DIR_WEST) == NULL);
	CHECK(shale_tree_find_fence(a, DIR_NORTH) == NULL);
	CHECK(shale_tree_find_fence(c, DIR_WEST) == root);
	CHECK(shale_tree_find_fence(c, DIR_EAST) == NULL);
}

static void test_tiled_keyboard_resize_adjusts_nearest_fence(void) {
	struct shale_server server;
	setup_server(&server, 400, 200);
	struct shale_node *left = leaf(1);
	struct shale_node *right = leaf(2);
	struct shale_node *root = container(TYPE_VERTICAL, left, right, 0.5);
	server.mon->desk->root = root;
	server.mon->desk->focus = left;
	shale_apply_layout(&server, root, (struct wlr_box){0, 0, 400, 200});

	CHECK(shale_tree_resize_tiled(&server, DIR_EAST, left, 20));
	CHECK(root->split_ratio > 0.549 && root->split_ratio < 0.551);
	CHECK(shale_tree_resize_tiled(&server, DIR_WEST, right, -20));
	CHECK(root->split_ratio > 0.499 && root->split_ratio < 0.501);
	CHECK(!shale_tree_resize_tiled(&server, DIR_WEST, left, -20));
	teardown_server(&server);
}

static void test_presel_live_retile(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	server.scene = wlr_scene_create();

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *outer = server.mon->desk->root;
	struct shale_node *b = shale_brother_tree(a);
	int a_width_before = a->rectangle.width;
	int b_width_before = b->rectangle.width;

	a->presel = calloc(1, sizeof(*a->presel));
	a->presel->split_dir = DIR_EAST;
	a->presel->split_ratio = 0.5;
	shale_presel_update(&server, a);

	CHECK(a->presel->receptacle != NULL);
	CHECK(a->parent->first_child == a);
	CHECK(a->parent->second_child == a->presel->receptacle);
	CHECK(a->rectangle.width < a_width_before);
	CHECK(a->presel->receptacle->rectangle.width > 0);
	CHECK(b->rectangle.width == b_width_before);
	CHECK(server.mon->desk->root == outer);

	a->presel->split_dir = DIR_WEST;
	shale_presel_update(&server, a);
	CHECK(a->presel->receptacle != NULL);
	CHECK(a->parent->first_child == a->presel->receptacle);
	CHECK(a->parent->second_child == a);
	CHECK(a->parent->parent == outer);

	struct shale_node *second_ghost = a->presel->receptacle;
	a->presel->split_ratio = 0.75;
	shale_presel_update(&server, a);
	CHECK(a->presel->receptacle == second_ghost);
	CHECK(a->presel->receptacle->parent->split_ratio == 0.75);

	/* The end frees the space with its feedback, and its split, which a pointer resize can
	 * hold. */
	struct shale_node *split = a->parent;
	second_ghost->accepts_next_client = true;
	shale_tree_relayout(&server);
	CHECK(second_ghost->queued.fill != NULL);
	server.resize_fence_v = split;
	server.resize_fence_h = split;
	shale_presel_free(&server, a);
	CHECK(server.resize_fence_v == NULL && server.resize_fence_h == NULL);
	CHECK(wl_list_empty(&shale_fx_layer(&server, SHALE_FX_UI)->children));
	CHECK(a->presel == NULL);
	CHECK(a->rectangle.width == a_width_before);
	CHECK(a->parent == outer);
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
}

/* An empty leaf, a void, a split or a window of another desktop at the preselected space takes it.
 */
static void test_presel_space_is_taken(void) {
	for (int way = 0; way < 4; way++) {
		struct shale_server server;
		setup_server(&server, 1200, 600);
		server.scene = wlr_scene_create();
		shale_tree_insert_receptacle(&server);
		struct shale_desktop *d = server.mon->desk;
		struct shale_node *a = d->root;
		a->presel = calloc(1, sizeof(*a->presel));
		a->presel->split_dir = DIR_WEST;
		a->presel->split_ratio = 0.25;

		/* On a desktop that is not shown, the feedback is not shown either. */
		struct shale_desktop *other = shale_monitor_add_desktop(&server, server.mon, NULL);
		server.mon->desk = other;
		shale_presel_update(&server, a);
		CHECK(!a->presel->feedback.fill->node.enabled &&
		      !a->presel->feedback.edge[0]->node.enabled);
		server.mon->desk = d;

		struct shale_node *space = a->presel->receptacle;
		if (way == 0) {
			d->focus = space;
			shale_tree_insert_receptacle(&server);
		} else if (way == 1) {
			CHECK(shale_tree_insert_void(&server, NULL, space));
		} else if (way == 2) {
			CHECK(shale_tree_split_leaf_even(&server, DIR_EAST, space, 2));
		} else {
			/* The user moved it: it has no way home. A hidden window stays hidden. */
			struct shale_toplevel window = {.server = &server};
			window.scene_tree = wlr_scene_tree_create(&server.scene->tree);
			shale_tree_insert_toplevel_on_desktop(&server, &window, other);
			struct shale_node *n = window.node;
			n->flags |= NODE_FLAG_HIDDEN;
			n->home.role[0] = 'x';
			shale_tree_swap_clients(&server, n, space);
			CHECK(d->root->first_child == n && n->home.role[0] == '\0');
			CHECK(other->root == NULL && !window.scene_tree->node.enabled);
			n->client = NULL;
		}
		CHECK(a->presel == NULL);
		CHECK(d->root->second_child == a && d->root->split_ratio == 0.25);
		CHECK(shale_is_leaf(d->root->first_child) == (way != 2));
		wlr_scene_node_destroy(&server.scene->tree.node);
		teardown_server(&server);
	}
}

static void test_presel_overlay_mode_skips_retile(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	server.scene = wlr_scene_create();
	shale_config_set(&server, "presel_feedback_mode", "overlay");

	shale_tree_insert_receptacle(&server);
	struct shale_node *a = server.mon->desk->root;
	shale_tree_insert_receptacle(&server);
	struct shale_node *outer = server.mon->desk->root;
	int a_width_before = a->rectangle.width;

	a->presel = calloc(1, sizeof(*a->presel));
	a->presel->split_dir = DIR_EAST;
	a->presel->split_ratio = 0.5;
	shale_presel_update(&server, a);

	CHECK(a->presel->receptacle == NULL);
	CHECK(a->rectangle.width == a_width_before);
	CHECK(a->parent == outer);
	CHECK(shale_is_leaf(a));

	shale_presel_free(&server, a);
	CHECK(a->presel == NULL);
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
}

static void test_move_toplevel_clears_presel_receptacle(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	server.scene = wlr_scene_create();

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 200, 100});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){200, 0, 200, 100});
	struct shale_desktop *dest = b->desk;

	shale_tree_insert_receptacle(&server);
	struct shale_node *n = a->desk->root;
	n->presel = calloc(1, sizeof(*n->presel));
	n->presel->split_dir = DIR_EAST;
	n->presel->split_ratio = 0.5;
	shale_presel_update(&server, n);

	struct shale_toplevel fake = {0};
	fake.server = &server;
	fake.node = n;
	fake.scene_tree = wlr_scene_tree_create(&server.scene->tree);

	REQUIRE(n->presel != NULL);
	REQUIRE(n->presel->receptacle != NULL);
	CHECK(shale_tree_move_toplevel_to_desktop(&server, &fake, dest));
	CHECK(shale_model_check(&server));
	CHECK(n->presel == NULL);
	CHECK(a->desk->root == NULL);
	CHECK(dest->root == n);
	CHECK(shale_node_owning_desktop(&server, n) == dest);
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
}

static void test_hidden_tiled_move_stays_hidden(void) {
	struct shale_server server;
	setup_server(&server, 200, 100);
	server.scene = wlr_scene_create();

	struct shale_output out_a = {0};
	struct shale_output out_b = {0};
	struct shale_monitor *a =
	    shale_monitor_bind_output(&server, &out_a, "A", (struct wlr_box){0, 0, 200, 100});
	struct shale_monitor *b =
	    shale_monitor_bind_output(&server, &out_b, "B", (struct wlr_box){200, 0, 200, 100});
	struct shale_desktop *dest = b->desk;

	shale_tree_insert_receptacle(&server);
	struct shale_node *n = a->desk->root;
	n->flags |= NODE_FLAG_HIDDEN;

	struct shale_toplevel fake = {0};
	fake.server = &server;
	fake.node = n;
	fake.scene_tree = wlr_scene_tree_create(&server.scene->tree);

	CHECK(shale_tree_move_toplevel_to_desktop(&server, &fake, dest));
	CHECK(shale_model_check(&server));
	CHECK(dest->root == n);
	CHECK(!fake.scene_tree->node.enabled);
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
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
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
}

/* Blur fills the box inside the drawn border, so a window with no border gets the whole box. */
struct blur_box_fixture {
	struct shale_server server;
	struct wlr_xwayland_surface x11;
	struct shale_node node;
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
	f->node = (struct shale_node){.state = NODE_TILED, .rectangle = {0, 0, 100, 80}};
	f->top = (struct shale_toplevel){
	    .server = &f->server, .node = &f->node, .rule_effects = {.blur = true}};
	f->node.client = &f->top;
	f->server.mon->desk->root = &f->node;
	f->top.scene_tree = wlr_scene_tree_create(&f->server.scene->tree);
	f->top.content_tree = wlr_scene_tree_create(f->top.scene_tree);
	CHECK(shale_fx_blur_toplevel_create(&f->top));
}

static int blur_box_width(struct blur_box_fixture *f) {
	shale_fx_blur_toplevel_update_box(&f->top, f->node.rectangle);
	return f->top.blur->width;
}

static void blur_box_teardown(struct blur_box_fixture *f) {
	shale_rule_remove_all(&f->server);
	wlr_scene_node_destroy(&f->server.scene->tree.node);
	f->server.mon->desk->root = NULL;
	teardown_server(&f->server);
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
	f.server.mon->desk->layout = DESKTOP_MONOCLE;
	CHECK(blur_box_width(&f) == 100);
	shale_border_update(&f.top, true);
	CHECK(!f.top.border[0]->node.enabled);
	f.node.state = NODE_FLOATING;
	CHECK(shale_toplevel_border_width(&f.top) == 3);
	CHECK(blur_box_width(&f) == 94);
	shale_border_update(&f.top, true);
	CHECK(f.top.border[0]->node.enabled);
	blur_box_teardown(&f);
}

/* A floating node is outside the desktop tree; its blur and border use one desktop's width. */
static void test_blur_box_floating_scoped_width(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.node.state = NODE_FLOATING;
	f.server.mon->desk->root = NULL;
	shale_config_set_for_desktop(&f.server, f.server.mon->desk,
				     (struct shale_config_kv){"border_width", "5"}, false);
	CHECK(shale_toplevel_border_width(&f.top) == 5);
	CHECK(blur_box_width(&f) == 90);
	blur_box_teardown(&f);
}

/* A scratchpad window (no node) that asks for no border gets none drawn. */
static void test_scratchpad_border_on_undecorated_x11(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.node = NULL;
	f.server.mon->desk->root = NULL;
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
	f.top.node = NULL;
	f.server.mon->desk->root = NULL;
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

/* Showing a desktop again restarts no animation on its visible windows and brings back no
 * border that the border rule hides. */
static void test_desktop_reshow_keeps_window_state(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	shale_anim_profile_store_init(&f.server);
	struct shale_monitor *m = f.server.mon;
	struct shale_desktop *home = m->desk;
	home->layout = DESKTOP_MONOCLE;
	shale_border_update(&f.top, false);
	CHECK(!any_border_enabled(&f.top));

	shale_monitor_update_desktop_ownership(&f.server, m);
	CHECK(!f.top.anim.active);

	shale_config_set(&f.server, "animation.profile", "none");
	m->desk = shale_monitor_add_desktop(&f.server, m, "away");
	shale_monitor_update_desktop_ownership(&f.server, m);
	CHECK(!f.top.scene_tree->node.enabled);
	m->desk = home;
	shale_monitor_update_desktop_ownership(&f.server, m);
	CHECK(f.top.scene_tree->node.enabled);
	CHECK(!any_border_enabled(&f.top));
	shale_anim_profile_store_finish(&f.server);
	blur_box_teardown(&f);
}

/* A shown scratchpad window keeps the border its border rule gives it. */
static void test_scratchpad_show_keeps_hidden_border(void) {
	struct blur_box_fixture f;
	blur_box_setup(&f);
	f.top.node = NULL;
	f.server.mon->desk->root = NULL;
	shale_config_set(&f.server, "border_width", "0");
	shale_config_set(&f.server, "animation.profile", "none");
	shale_anim_profile_store_init(&f.server);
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
	shale_anim_profile_store_finish(&f.server);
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
	struct shale_node node = {.state = NODE_TILED, .rectangle = {0, 0, 400, 300}};
	struct shale_toplevel top = {.server = &server, .node = &node, .xwayland_surface = &x11};
	node.client = &top;
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	top.content_tree = wlr_scene_tree_create(top.scene_tree);
	struct wlr_scene_surface *content = wlr_scene_surface_create(top.content_tree, &surface);
	server.mon->desk->root = &node;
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
	node.state = NODE_FULLSCREEN;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);
	CHECK(!shale_toplevel_effective_shadow(&top));
	node.state = NODE_FLOATING;
	top.rule_effects.corner_radius_set = true;
	top.rule_effects.corner_radius = 0;
	CHECK(shale_toplevel_effective_corner_radius(&top) == 0);
	shale_rule_remove_all(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
	pixman_region32_fini(&surface.opaque_region);
	pixman_region32_fini(&surface.input_region);
	server.mon->desk->root = NULL;
	teardown_server(&server);
}

static void test_floating_workspace_transfer(void) {
	struct shale_server server;
	setup_server(&server, 400, 300);
	shale_anim_profile_store_init(&server);
	server.mon->session_suspended = true; /* live without an output */
	server.scene = wlr_scene_create();
	wl_list_init(&server.outputs);
	wl_list_init(&server.rules.rules);
	shale_tree_insert_receptacle(&server);
	struct shale_desktop *src = server.mon->desk;
	struct shale_toplevel top = {.server = &server, .node = src->root};
	top.node->client = &top;
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	CHECK(shale_tree_float_toplevel(&server, &top));
	struct shale_node *node = top.node;
	struct wlr_box box = node->rectangle;
	struct shale_desktop *dest = shale_monitor_add_desktop(&server, server.mon, "other");
	CHECK(shale_tree_move_toplevel_to_desktop(&server, &top, dest));
	CHECK(shale_model_check(&server));
	CHECK(top.floating_entry->desktop == dest);
	CHECK(top.node == node && node->state == NODE_FLOATING);
	CHECK(dest->root == NULL && src->root == NULL);
	CHECK(node->rectangle.x == box.x && node->rectangle.y == box.y);
	CHECK(node->rectangle.width == box.width && node->rectangle.height == box.height);
	CHECK(!top.scene_tree->node.enabled);
	CHECK(shale_tree_move_toplevel_to_desktop(&server, &top, src));
	CHECK(shale_model_check(&server));
	CHECK(top.scene_tree->node.enabled);
	struct shale_output output = {0};
	struct shale_monitor *other =
	    shale_monitor_bind_output(&server, &output, "A", (struct wlr_box){0, 0, 400, 300});
	CHECK(other == server.mon);
	struct shale_output output2 = {0};
	other =
	    shale_monitor_bind_output(&server, &output2, "B", (struct wlr_box){400, 0, 200, 150});
	CHECK(shale_tree_move_toplevel_to_desktop(&server, &top, other->desk));
	CHECK(shale_model_check(&server));
	CHECK(top.floating_entry->desktop == other->desk);
	CHECK(top.node->state == NODE_FLOATING && other->desk->root == NULL);
	CHECK(node->rectangle.x >= 400 && node->rectangle.x + node->rectangle.width <= 600);
	CHECK(node->rectangle.y >= 0 && node->rectangle.y + node->rectangle.height <= 150);
	CHECK(top.scene_tree->node.enabled);

	/* Fullscreen or maximized, it moves as it is, and so does the place it returns to. */
	for (int maximized = 0; maximized <= 1; maximized++) {
		CHECK(shale_tree_move_toplevel_to_desktop(&server, &top, src));
		struct wlr_box at_home = {250, 180, 120, 90}, on_other = {480, 60, 120, 90};
		shale_toplevel_apply_outer_box_immediate(&top, at_home);
		if (maximized) {
			shale_toplevel_set_maximized(&top, true);
		} else {
			shale_tree_set_fullscreen(&server, &top, true);
		}
		struct shale_desktop *path[] = {other->desk, src, other->desk};
		for (int i = 0; i < 3; i++) {
			CHECK(shale_tree_move_toplevel_to_desktop(&server, &top, path[i]));
			CHECK(wlr_box_equal(&node->rectangle, &path[i]->monitor->rectangle));
		}
		shale_toplevel_set_maximized(&top, false);
		shale_tree_set_fullscreen(&server, &top, false);
		CHECK(wlr_box_equal(&node->rectangle, &on_other));
	}
	shale_tree_remove_floating_toplevel(&server, &top);
	shale_anim_profile_store_finish(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
	teardown_server(&server);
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
	test_leaf_order();
	test_rotate_and_flip();
	test_equalize_and_balance();
	test_circulate();
	test_swap_clients_animates_from_previous_locations();
	test_instant_show_cancels_running_hide();
	test_tiled_drop_box_uses_five_sway_zones();
	test_edge_drop_changes_split_orientation();
	test_edge_drop_rejects_invalid_split_locations();
	test_edge_drop_rejects_existing_sibling_position();
	test_tiled_move_preview_fades_and_moves_independently();
	test_empty_desktop_preview_is_centered_and_scaled();
	test_automatic_insertion_policy();
	test_preselection_insertion();
	test_third_insert_keeps_grandparent_intact();
	test_receptacle_insertion();
	test_remove_prefers_sibling_before_focus_history();
	test_detach_and_reattach_receptacle();
	test_reattach_targets_explicit_desktop();
	test_detach_toplevel_keeps_history_entry();
	test_remove_floating_toplevel_purges_history();
	test_desktop_focus_target_skips_closed_and_moved_window();
	test_desktop_focus_target_prefers_last_focused_floating();
	test_monocle_layout_receptacles();
	test_monocle_borderless_suppresses_corner_radius();
	test_layout_minimum_size_clamps_split();
	test_split_leaf_even_builds_nested_slots();
	test_scoped_config_drives_layout();
	test_floating_node_uses_own_desktop_config();
	test_scoped_config_setters_key_and_owner();
	test_border_rects_apply();
	test_blur_box_no_border_on_undecorated_x11();
	test_blur_box_floating_over_monocle();
	test_blur_box_floating_scoped_width();
	test_scratchpad_border_on_undecorated_x11();
	test_scratchpad_zero_border_width();
	test_desktop_reshow_keeps_window_state();
	test_scratchpad_show_keeps_hidden_border();
	test_model_check_rejects_broken_ring();
	test_monitor_rect_independence();
	test_monitor_bind_output_ordering();
	test_monitor_resume_rebinds_by_cached_identity();
	test_monitor_resume_applies_unplug_to_missing_identity();
	test_monitor_at_uses_global_rectangles();
	test_unplug_focused_monitor_merges_desktops();
	test_unplug_background_monitor_keeps_focus();
	test_unplug_onto_empty_monitor_shows_visible_desktop();
	test_floating_toplevel_monitor_uses_geometry();
	test_floating_move_changes_desktop_at_monitor_center();
	test_unplug_monitor_migrates_floating_toplevel();
	test_reclaim_parked_role_moves_desktops();
	test_restore_home_ignores_own_guests();
	test_restore_role_moves_floating_window();
	test_desktop_ownership_keeps_placed_floating_windows();
	test_desktop_with_floating_window_is_not_empty();
	test_tree_find_fence();
	test_tiled_keyboard_resize_adjusts_nearest_fence();
	test_presel_live_retile();
	test_presel_space_is_taken();
	test_presel_overlay_mode_skips_retile();
	test_move_toplevel_clears_presel_receptacle();
	test_hidden_tiled_move_stays_hidden();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_tree: all tests passed\n");
	return 0;
}
