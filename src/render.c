#include <GLES2/gl2.h>
#include <pixman.h>
#include <time.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pass.h>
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

struct corner_draw {
	struct wlr_box box;
	pixman_region32_t visible;
	float mask_color[4];
	float border_color[4];
	size_t stack_index;
	int radius;
	int border_width;
};

struct stack_box {
	struct wlr_box box;
	int radius;
};

struct corner_draws {
	struct corner_draw items[128];
	struct stack_box stack[128];
	size_t len;
	size_t stack_len;
	struct wlr_box output_box;
};

static GLuint corner_program;
static GLint corner_pos_attr;
static GLint corner_output_size_uniform;
static GLint corner_box_uniform;
static GLint corner_radius_uniform;
static GLint corner_border_width_uniform;
static GLint corner_mask_color_uniform;
static GLint corner_border_color_uniform;

static bool corner_sdf_enabled(struct shale_server *server) {
	return shale_config_get_bool(server, "corner.sdf.enabled", false);
}

static bool animation_enabled(struct shale_animation_effect animation) {
	return animation.window_open > 0 ||
		animation.window_close > 0 ||
		animation.move > 0 ||
		animation.resize > 0 ||
		animation.workspace > 0;
}

static bool corner_border_hidden(struct shale_server *server, struct shale_desktop *d,
		struct shale_node *n) {
	return (d != NULL && d->layout == DESKTOP_MONOCLE &&
		 shale_config_get_bool_for_desktop(server, d, "borderless_monocle", true)) ||
		(n != NULL && (n->flags & NODE_FLAG_BORDERLESS) != 0);
}

static int clamp_corner_radius(struct shale_node *n, int radius) {
	struct wlr_box box = n->rectangle;
	if (radius > box.width / 2) {
		radius = box.width / 2;
	}
	if (radius > box.height / 2) {
		radius = box.height / 2;
	}
	return radius > 0 ? radius : 0;
}

static int clamp_box_corner_radius(struct wlr_box box, int radius) {
	if (radius > box.width / 2) {
		radius = box.width / 2;
	}
	if (radius > box.height / 2) {
		radius = box.height / 2;
	}
	return radius > 0 ? radius : 0;
}

static struct wlr_box corner_toplevel_box(struct shale_toplevel *toplevel) {
	if (toplevel->node != NULL) {
		return toplevel->node->rectangle;
	}
	return toplevel->scratchpad_box;
}

static int corner_toplevel_radius(struct shale_server *server,
		struct shale_toplevel *toplevel) {
	if (toplevel->node != NULL) {
		return clamp_corner_radius(toplevel->node,
			shale_node_effective_corner_radius(server, toplevel->node));
	}
	struct shale_desktop *d = shale_focused_desktop(server);
	return clamp_box_corner_radius(toplevel->scratchpad_box,
		shale_config_get_int_for_desktop(server, d, "corner.radius", 0));
}

static void premultiply(float color[4]) {
	color[0] *= color[3];
	color[1] *= color[3];
	color[2] *= color[3];
}

static bool output_local_box(struct wlr_box box, struct corner_draws *draws,
		struct wlr_box *local) {
	int x1 = box.x - draws->output_box.x;
	int y1 = box.y - draws->output_box.y;
	int x2 = x1 + box.width;
	int y2 = y1 + box.height;
	if (x1 < 0) {
		x1 = 0;
	}
	if (y1 < 0) {
		y1 = 0;
	}
	if (x2 > draws->output_box.width) {
		x2 = draws->output_box.width;
	}
	if (y2 > draws->output_box.height) {
		y2 = draws->output_box.height;
	}
	if (x2 <= x1 || y2 <= y1) {
		return false;
	}
	*local = (struct wlr_box){
		.x = x1,
		.y = y1,
		.width = x2 - x1,
		.height = y2 - y1,
	};
	return true;
}

static bool corner_toplevel_visible_on_output(struct shale_toplevel *toplevel,
		struct corner_draws *draws) {
	if (toplevel == NULL ||
			toplevel->scene_tree == NULL || !toplevel->scene_tree->node.enabled) {
		return false;
	}
	if (toplevel->node != NULL && (toplevel->node->flags & NODE_FLAG_HIDDEN) != 0) {
		return false;
	}
	struct wlr_box box = corner_toplevel_box(toplevel);
	if (box.width <= 0 || box.height <= 0) {
		return false;
	}
	return box.x < draws->output_box.x + draws->output_box.width &&
		box.x + box.width > draws->output_box.x &&
		box.y < draws->output_box.y + draws->output_box.height &&
		box.y + box.height > draws->output_box.y;
}

static bool add_stack_box(struct shale_toplevel *toplevel,
		struct corner_draws *draws, size_t *stack_index) {
	if (!corner_toplevel_visible_on_output(toplevel, draws) ||
			draws->stack_len >= sizeof(draws->stack) / sizeof(draws->stack[0])) {
		return false;
	}
	struct wlr_box box = corner_toplevel_box(toplevel);
	struct wlr_box local;
	if (!output_local_box(box, draws, &local)) {
		return false;
	}
	*stack_index = draws->stack_len;
	draws->stack[draws->stack_len].box = local;
	draws->stack[draws->stack_len].radius = corner_toplevel_radius(toplevel->server, toplevel);
	draws->stack_len++;
	return true;
}

static void add_corner_draw(struct shale_server *server,
		struct shale_toplevel *toplevel, struct corner_draws *draws) {
	size_t stack_index = 0;
	if (draws->len >= sizeof(draws->items) / sizeof(draws->items[0]) ||
			!add_stack_box(toplevel, draws, &stack_index)) {
		return;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL && n->state == NODE_FULLSCREEN) {
		return;
	}
	int radius = corner_toplevel_radius(server, toplevel);
	if (radius <= 0) {
		return;
	}
	struct wlr_box box = corner_toplevel_box(toplevel);
	struct wlr_box local;
	if (!output_local_box(box, draws, &local)) {
		return;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	struct corner_draw *draw = &draws->items[draws->len++];
	draw->box = local;
	pixman_region32_init_rect(&draw->visible,
		draw->box.x, draw->box.y, draw->box.width, draw->box.height);
	draw->stack_index = stack_index;
	draw->radius = radius;
	shale_config_get_color_for_desktop(server, d, "corner.mask_color", draw->mask_color);
	premultiply(draw->mask_color);
	const char *color_key = shale_toplevel_is_focused(server, toplevel) ? "focused_border_color" :
		(n->flags & NODE_FLAG_URGENT) != 0 ? "urgent_border_color" : "normal_border_color";
	shale_config_get_color_for_desktop(server, d, color_key, draw->border_color);
	premultiply(draw->border_color);
	draw->border_width = corner_border_hidden(server, d, n) ? 0 :
		shale_config_get_int_for_desktop(server, d, "border_width", 2);
	if (draw->border_width < 0) {
		draw->border_width = 0;
	}
	if (draw->border_width > radius) {
		draw->border_width = radius;
	}
}

static void collect_corner_draw_nodes(struct shale_server *server,
		struct shale_node *n, struct corner_draws *draws, enum shale_layer layer) {
	if (n == NULL) {
		return;
	}
	if (shale_is_leaf(n)) {
		if (n->layer == layer && n->state != NODE_FLOATING) {
			add_corner_draw(server, n->client, draws);
		}
		return;
	}
	collect_corner_draw_nodes(server, n->first_child, draws, layer);
	collect_corner_draw_nodes(server, n->second_child, draws, layer);
}

static void collect_corner_draw_tiled(struct shale_server *server,
		struct corner_draws *draws, enum shale_layer layer) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		struct shale_desktop *d = m->desk;
		if (d != NULL) {
			collect_corner_draw_nodes(server, d->root, draws, layer);
		}
	}
}

static void collect_corner_draw_floating(struct shale_server *server,
		struct corner_draws *draws, enum shale_layer layer) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->node->layer == layer) {
			add_corner_draw(server, toplevel, draws);
		}
	}
}

static void clip_corner_draws(struct corner_draws *draws) {
	pixman_region32_t occluded;
	pixman_region32_init(&occluded);
	for (size_t i = draws->stack_len; i > 0; i--) {
		size_t stack_index = i - 1;
		for (size_t j = 0; j < draws->len; j++) {
			struct corner_draw *draw = &draws->items[j];
			if (draw->stack_index == stack_index) {
				pixman_region32_subtract(&draw->visible,
					&draw->visible, &occluded);
			}
		}
		struct wlr_box box = draws->stack[stack_index].box;
		int radius = draws->stack[stack_index].radius;
		if (radius <= 0) {
			pixman_region32_union_rect(&occluded, &occluded,
				box.x, box.y, box.width, box.height);
		} else {
			int center_w = box.width - radius * 2;
			int center_h = box.height - radius * 2;
			if (center_w > 0) {
				pixman_region32_union_rect(&occluded, &occluded,
					box.x + radius, box.y, center_w, box.height);
			}
			if (center_h > 0) {
				pixman_region32_union_rect(&occluded, &occluded,
					box.x, box.y + radius, box.width, center_h);
			}
			for (int y = 0; y < radius; y++) {
				int dy = radius - y;
				int dx = radius;
				while (dx > 0 && dx * dx + dy * dy > radius * radius) {
					dx--;
				}
				if (dx > 0) {
					pixman_region32_union_rect(&occluded, &occluded,
						box.x + radius - dx, box.y + y, dx, 1);
					pixman_region32_union_rect(&occluded, &occluded,
						box.x + box.width - radius, box.y + y, dx, 1);
					pixman_region32_union_rect(&occluded, &occluded,
						box.x + radius - dx, box.y + box.height - y - 1, dx, 1);
					pixman_region32_union_rect(&occluded, &occluded,
						box.x + box.width - radius, box.y + box.height - y - 1, dx, 1);
				}
			}
		}
	}
	pixman_region32_fini(&occluded);
}

static void collect_corner_draws(struct shale_server *server,
		struct shale_output *output, struct corner_draws *draws) {
	draws->output_box = output->monitor != NULL ?
		output->monitor->rectangle :
		(struct wlr_box){0, 0, output->wlr_output->width, output->wlr_output->height};
	draws->len = 0;
	draws->stack_len = 0;
	collect_corner_draw_tiled(server, draws, LAYER_BELOW);
	collect_corner_draw_tiled(server, draws, LAYER_NORMAL);
	collect_corner_draw_tiled(server, draws, LAYER_ABOVE);
	collect_corner_draw_floating(server, draws, LAYER_BELOW);
	collect_corner_draw_floating(server, draws, LAYER_NORMAL);
	collect_corner_draw_floating(server, draws, LAYER_ABOVE);
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		add_corner_draw(server, scratch->toplevel, draws);
	}
	clip_corner_draws(draws);
}

static void finish_corner_draws(struct corner_draws *draws) {
	for (size_t i = 0; i < draws->len; i++) {
		pixman_region32_fini(&draws->items[i].visible);
	}
	draws->len = 0;
	draws->stack_len = 0;
}

static GLuint compile_shader(GLenum type, const char *source) {
	GLuint shader = glCreateShader(type);
	glShaderSource(shader, 1, &source, NULL);
	glCompileShader(shader);
	GLint ok = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

static bool ensure_corner_program(void) {
	if (corner_program != 0) {
		return true;
	}
	const char *vertex =
		"attribute vec2 pos;\n"
		"uniform vec2 output_size;\n"
		"varying vec2 pixel;\n"
		"void main() {\n"
		"  pixel = pos;\n"
		"  vec2 clip = vec2(pos.x / output_size.x * 2.0 - 1.0,\n"
		"    pos.y / output_size.y * 2.0 - 1.0);\n"
		"  gl_Position = vec4(clip, 0.0, 1.0);\n"
		"}\n";
	const char *fragment =
		"precision mediump float;\n"
		"varying vec2 pixel;\n"
		"uniform vec4 box;\n"
		"uniform float radius;\n"
		"uniform float border_width;\n"
		"uniform vec4 mask_color;\n"
		"uniform vec4 border_color;\n"
		"float rounded_dist(vec2 p, vec2 size, float r) {\n"
		"  vec2 q = abs(p - size * 0.5) - (size * 0.5 - vec2(r));\n"
		"  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
		"}\n"
		"void main() {\n"
		"  vec2 local = pixel - box.xy;\n"
		"  float outer = rounded_dist(local, box.zw, radius);\n"
		"  float outside = smoothstep(-1.0, 1.0, outer);\n"
		"  float inner_radius = max(radius - border_width, 0.0);\n"
		"  float inner = rounded_dist(local - vec2(border_width),\n"
		"    box.zw - vec2(border_width * 2.0), inner_radius);\n"
		"  float border = (1.0 - outside) * smoothstep(-1.0, 1.0, inner);\n"
		"  vec4 color = mask_color * outside + border_color * border;\n"
		"  if (color.a <= 0.001) discard;\n"
		"  gl_FragColor = color;\n"
		"}\n";
	GLuint vs = compile_shader(GL_VERTEX_SHADER, vertex);
	GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fragment);
	if (vs == 0 || fs == 0) {
		if (vs != 0) glDeleteShader(vs);
		if (fs != 0) glDeleteShader(fs);
		return false;
	}
	corner_program = glCreateProgram();
	glAttachShader(corner_program, vs);
	glAttachShader(corner_program, fs);
	glLinkProgram(corner_program);
	glDeleteShader(vs);
	glDeleteShader(fs);
	GLint ok = 0;
	glGetProgramiv(corner_program, GL_LINK_STATUS, &ok);
	if (!ok) {
		glDeleteProgram(corner_program);
		corner_program = 0;
		return false;
	}
	corner_pos_attr = glGetAttribLocation(corner_program, "pos");
	corner_output_size_uniform = glGetUniformLocation(corner_program, "output_size");
	corner_box_uniform = glGetUniformLocation(corner_program, "box");
	corner_radius_uniform = glGetUniformLocation(corner_program, "radius");
	corner_border_width_uniform = glGetUniformLocation(corner_program, "border_width");
	corner_mask_color_uniform = glGetUniformLocation(corner_program, "mask_color");
	corner_border_color_uniform = glGetUniformLocation(corner_program, "border_color");
	return true;
}

static bool render_corner_sdf(struct shale_server *server,
		struct shale_output *output, struct wlr_buffer *buffer,
		struct corner_draws *draws) {
	if (!wlr_renderer_is_gles2(server->renderer) || draws->len == 0) {
		return false;
	}

	struct wlr_render_pass *pass =
		wlr_renderer_begin_buffer_pass(server->renderer, buffer, NULL);
	if (pass == NULL) {
		return false;
	}

	bool ok = ensure_corner_program();
	GLuint fbo = wlr_gles2_renderer_get_buffer_fbo(server->renderer, buffer);
	if (fbo == 0) {
		ok = false;
	}

	if (ok) {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, output->wlr_output->width, output->wlr_output->height);
		glUseProgram(corner_program);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glUniform2f(corner_output_size_uniform,
			(float)output->wlr_output->width, (float)output->wlr_output->height);
		glEnableVertexAttribArray(corner_pos_attr);
		glEnable(GL_SCISSOR_TEST);

		for (size_t i = 0; i < draws->len; i++) {
			struct corner_draw *draw = &draws->items[i];
			if (!pixman_region32_not_empty(&draw->visible)) {
				continue;
			}
			float x1 = (float)draw->box.x;
			float y1 = (float)draw->box.y;
			float x2 = (float)(draw->box.x + draw->box.width);
			float y2 = (float)(draw->box.y + draw->box.height);
			float vertices[] = {
				x1, y1, x2, y1, x1, y2,
				x1, y2, x2, y1, x2, y2,
			};
			glVertexAttribPointer(corner_pos_attr, 2, GL_FLOAT, GL_FALSE, 0, vertices);
			glUniform4f(corner_box_uniform, x1, y1,
				(float)draw->box.width, (float)draw->box.height);
			glUniform1f(corner_radius_uniform, (float)draw->radius);
			glUniform1f(corner_border_width_uniform, (float)draw->border_width);
			glUniform4fv(corner_mask_color_uniform, 1, draw->mask_color);
			glUniform4fv(corner_border_color_uniform, 1, draw->border_color);
			int rect_count = 0;
			pixman_box32_t *rects =
				pixman_region32_rectangles(&draw->visible, &rect_count);
			for (int j = 0; j < rect_count; j++) {
				glScissor(rects[j].x1, rects[j].y1,
					rects[j].x2 - rects[j].x1,
					rects[j].y2 - rects[j].y1);
				glDrawArrays(GL_TRIANGLES, 0, 6);
			}
		}

		glDisable(GL_SCISSOR_TEST);
		glDisableVertexAttribArray(corner_pos_attr);
		glUseProgram(0);
	}

	bool submitted = wlr_render_pass_submit(pass);
	return ok && submitted;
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
	if (toplevel == NULL || toplevel->scene_tree == NULL ||
			!toplevel->scene_tree->node.enabled) {
		return false;
	}
	if (toplevel->node != NULL && (toplevel->node->flags & NODE_FLAG_HIDDEN) != 0) {
		return false;
	}
	struct wlr_box box = toplevel->node != NULL ?
		toplevel->node->rectangle : toplevel->scratchpad_box;
	return box.width > 0 && box.height > 0 &&
		box.x < regions->output_box.x + regions->output_box.width &&
		box.x + box.width > regions->output_box.x &&
		box.y < regions->output_box.y + regions->output_box.height &&
		box.y + box.height > regions->output_box.y;
}

static void collect_toplevel_regions(struct shale_server *server,
		struct shale_toplevel *toplevel, struct effect_regions *regions) {
	if (!toplevel_visible_on_output(toplevel, regions)) {
		return;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL && n->state == NODE_FULLSCREEN) {
		return;
	}
	struct wlr_box box = n != NULL ? n->rectangle : toplevel->scratchpad_box;
	int corner_radius = n != NULL ? shale_node_effective_corner_radius(server, n) :
		shale_config_get_int_for_desktop(server, shale_focused_desktop(server),
			"corner.radius", 0);
	if (corner_radius > 0) {
		add_box_region(&regions->corner, regions->output_box, box);
	}
	if (n != NULL && shale_node_effective_blur(server, n)) {
		add_box_region(&regions->blur, regions->output_box, box);
	}
	struct shale_shadow_effect shadow = n != NULL ?
		shale_node_effective_shadow(server, n) : (struct shale_shadow_effect){0};
	if (shadow.enabled) {
		struct wlr_box shadow_box = {
			.x = box.x + shadow.offset_x - shadow.radius,
			.y = box.y + shadow.offset_y - shadow.radius,
			.width = box.width + shadow.radius * 2,
			.height = box.height + shadow.radius * 2,
		};
		add_box_region(&regions->shadow, regions->output_box, shadow_box);
	}
	if (n != NULL && animation_enabled(shale_node_effective_animation(server, n))) {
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
	struct corner_draws corner_draws;
	collect_corner_draws(server, output, &corner_draws);
	bool use_corner_sdf = corner_sdf_enabled(server) &&
		wlr_renderer_is_gles2(server->renderer);
	if (use_corner_sdf && (corner_draws.len > 0 || output->corner_sdf_had_draws)) {
		wlr_damage_ring_add_whole(&scene_output->damage_ring);
	}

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

	bool committed = false;
	if (use_corner_sdf && corner_draws.len > 0) {
		struct wlr_output_state state;
		wlr_output_state_init(&state);
		if (wlr_scene_output_build_state(scene_output, &state, options_ptr) &&
				state.buffer != NULL &&
				render_corner_sdf(server, output, state.buffer, &corner_draws) &&
				wlr_output_commit_state(output->wlr_output, &state)) {
			committed = true;
		}
		wlr_output_state_finish(&state);
	} else {
		committed = wlr_scene_output_commit(scene_output, options_ptr);
	}

	if (committed) {
		server->render_scene_commits++;
		output->corner_sdf_had_draws = use_corner_sdf && corner_draws.len > 0;
	} else {
		server->render_scene_commit_failures++;
	}
	finish_corner_draws(&corner_draws);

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
