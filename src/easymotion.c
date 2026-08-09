#include <ctype.h>
#include <drm_fourcc.h>
#include <fontconfig/fontconfig.h>
#include <fontconfig/fcfreetype.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <scenefx/types/wlr_scene.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#include "ipc.h"

#define DEFAULT_KEYS "abcdefghijklmnopqrstuvwxyz"
#define DEFAULT_ACTION "node -f {}"

struct collect_ctx {
	struct shale_server *server;
	int count;
	int max;
	char *err;
	size_t errlen;
	bool monocle;
	int monocle_index;
	int monocle_count;
	struct wlr_box monocle_area;
};

struct label_buffer {
	struct wlr_buffer base;
	cairo_surface_t *surface;
};

static int clamp_int(int value, int min, int max) {
	if (value < min) {
		return min;
	}
	if (value > max) {
		return max;
	}
	return value;
}

static void append_rounded_rect(cairo_t *cr, double x, double y, double w,
				double h, double r) {
	cairo_new_sub_path(cr);
	cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2.0, 0);
	cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2.0);
	cairo_arc(cr, x + r, y + h - r, r, G_PI / 2.0, G_PI);
	cairo_arc(cr, x + r, y + r, r, G_PI, 3.0 * G_PI / 2.0);
	cairo_close_path(cr);
}

static void label_buffer_destroy(struct wlr_buffer *wlr_buffer) {
	struct label_buffer *buffer = wl_container_of(wlr_buffer, buffer, base);
	wlr_buffer_finish(wlr_buffer);
	if (buffer->surface != NULL) {
		cairo_surface_destroy(buffer->surface);
	}
	free(buffer);
}

static bool label_buffer_begin_data_ptr_access(struct wlr_buffer *wlr_buffer,
					       uint32_t flags, void **data,
					       uint32_t *format,
					       size_t *stride) {
	struct label_buffer *buffer = wl_container_of(wlr_buffer, buffer, base);
	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE) {
		return false;
	}
	*format = DRM_FORMAT_ARGB8888;
	*data = cairo_image_surface_get_data(buffer->surface);
	*stride = (size_t)cairo_image_surface_get_stride(buffer->surface);
	return true;
}

static void label_buffer_end_data_ptr_access(struct wlr_buffer *wlr_buffer) {
	(void)wlr_buffer;
}

static const struct wlr_buffer_impl label_buffer_impl = {
    .destroy = label_buffer_destroy,
    .begin_data_ptr_access = label_buffer_begin_data_ptr_access,
    .end_data_ptr_access = label_buffer_end_data_ptr_access,
};

static void schedule_overlay_frame(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

static void easymotion_clear(struct shale_server *server) {
	struct shale_easymotion_label *label, *tmp;
	wl_list_for_each_safe(label, tmp, &server->easymotion.labels, link) {
		wl_list_remove(&label->link);
		if (label->scene_buffer != NULL) {
			wlr_scene_node_destroy(&label->scene_buffer->node);
		}
		if (label->buffer != NULL) {
			wlr_buffer_drop(label->buffer);
		}
		free(label);
	}
	if (server->easymotion.scene_tree != NULL) {
		wlr_scene_node_destroy(&server->easymotion.scene_tree->node);
		server->easymotion.scene_tree = NULL;
	}
	server->easymotion.active = false;
	server->easymotion.action[0] = '\0';
	schedule_overlay_frame(server);
}

// Registers font_file's face with fontconfig's default config (so Pango's
// fontconfig-backed fontmap can find it) and returns the family name
// fontconfig parsed out of the file itself -- callers combine that with
// their own size/weight the same way they would a config-declared family
// string. Cached by path so repeated label renders in one easymotion
// session (or across sessions with an unchanged config) don't re-parse and
// re-register the same file every time. Returns false (leaving *out_family
// untouched) if font_file is unset or fails to load, so callers can fall
// back to easymotion.font/"Sans Bold" as before.
static bool resolve_font_file(const char *font_file, char *out_family,
			      size_t out_family_len) {
	static char cached_path[512];
	static char cached_family[256];
	static bool cached_ok;

	if (font_file == NULL || font_file[0] == '\0') {
		return false;
	}
	if (cached_ok && strcmp(cached_path, font_file) == 0) {
		snprintf(out_family, out_family_len, "%s", cached_family);
		return true;
	}

	if (!FcConfigAppFontAddFile(NULL, (const FcChar8 *)font_file)) {
		shale_log_error("easymotion.font_file: failed to load '%s'",
				font_file);
		cached_ok = false;
		return false;
	}

	int count = 0;
	FcPattern *pattern =
	    FcFreeTypeQuery((const FcChar8 *)font_file, 0, NULL, &count);
	if (pattern == NULL) {
		shale_log_error("easymotion.font_file: '%s' is not a font "
				"fontconfig recognizes",
				font_file);
		cached_ok = false;
		return false;
	}
	FcChar8 *family = NULL;
	if (FcPatternGetString(pattern, FC_FAMILY, 0, &family) !=
		FcResultMatch ||
	    family == NULL) {
		shale_log_error(
		    "easymotion.font_file: '%s' has no usable family name",
		    font_file);
		FcPatternDestroy(pattern);
		cached_ok = false;
		return false;
	}

	snprintf(cached_family, sizeof(cached_family), "%s",
		 (const char *)family);
	snprintf(cached_path, sizeof(cached_path), "%s", font_file);
	cached_ok = true;
	FcPatternDestroy(pattern);

	snprintf(out_family, out_family_len, "%s", cached_family);
	return true;
}

static struct wlr_buffer *render_label_buffer(struct shale_server *server,
					      const char *text, int *out_width,
					      int *out_height) {
	char file_family[256];
	const char *font_file =
	    shale_config_get(server, "easymotion.font_file");
	const char *font_family = shale_config_get(server, "easymotion.font");
	if (resolve_font_file(font_file, file_family, sizeof(file_family))) {
		font_family = file_family;
	}
	if (font_family == NULL || font_family[0] == '\0') {
		font_family = "Sans Bold";
	}
	int font_size = clamp_int(
	    shale_config_get_int(server, "easymotion.font_size", 16), 6, 96);
	int pad_x = clamp_int(
	    shale_config_get_int(server, "easymotion.padding_x", 10), 0, 256);
	int pad_y = clamp_int(
	    shale_config_get_int(server, "easymotion.padding_y", 5), 0, 256);
	int min_width = clamp_int(
	    shale_config_get_int(server, "easymotion.min_width", 28), 1, 1024);
	int min_height = clamp_int(
	    shale_config_get_int(server, "easymotion.min_height", 24), 1, 1024);
	int border_width = clamp_int(
	    shale_config_get_int(server, "easymotion.border_width", 1), 0, 32);
	int radius = clamp_int(
	    shale_config_get_int(server, "easymotion.corner_radius", 5), 0,
	    128);
	float bg[4], border[4], fg[4];
	shale_config_get_color(server, "easymotion.background_color", bg);
	shale_config_get_color(server, "easymotion.border_color", border);
	shale_config_get_color(server, "easymotion.text_color", fg);

	cairo_surface_t *measure_surface =
	    cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
	cairo_t *measure_cr = cairo_create(measure_surface);
	PangoLayout *layout = pango_cairo_create_layout(measure_cr);
	char font_desc[256];
	snprintf(font_desc, sizeof(font_desc), "%.200s %d", font_family,
		 font_size);
	PangoFontDescription *font =
	    pango_font_description_from_string(font_desc);
	pango_layout_set_font_description(layout, font);
	pango_layout_set_text(layout, text, -1);

	int text_w = 0, text_h = 0;
	pango_layout_get_pixel_size(layout, &text_w, &text_h);
	int width = text_w + pad_x * 2;
	int height = text_h + pad_y * 2;
	if (width < min_width)
		width = min_width;
	if (height < min_height)
		height = min_height;

	struct label_buffer *buffer = shale_xcalloc(1, sizeof(*buffer));
	if (buffer == NULL) {
		pango_font_description_free(font);
		g_object_unref(layout);
		cairo_destroy(measure_cr);
		cairo_surface_destroy(measure_surface);
		return NULL;
	}
	wlr_buffer_init(&buffer->base, &label_buffer_impl, width, height);

	buffer->surface =
	    cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
	if (cairo_surface_status(buffer->surface) != CAIRO_STATUS_SUCCESS) {
		wlr_buffer_drop(&buffer->base);
		pango_font_description_free(font);
		g_object_unref(layout);
		cairo_destroy(measure_cr);
		cairo_surface_destroy(measure_surface);
		return NULL;
	}

	cairo_t *cr = cairo_create(buffer->surface);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr, bg[0], bg[1], bg[2], bg[3]);
	double draw_radius = radius;
	int shorter = height;
	if (width < height) {
		shorter = width;
	}
	double max_radius = shorter / 2.0;
	if (draw_radius > max_radius) {
		draw_radius = max_radius;
	}
	double x = 0.5, y = 0.5, w = width - 1.0, h = height - 1.0;
	append_rounded_rect(cr, x, y, w, h, draw_radius);
	cairo_fill(cr);

	if (border_width > 0) {
		cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
		cairo_set_source_rgba(cr, border[0], border[1], border[2],
				      border[3]);
		cairo_set_line_width(cr, border_width);
		append_rounded_rect(cr, x, y, w, h, draw_radius);
		cairo_stroke(cr);
	}

	PangoLayout *draw_layout = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(draw_layout, font);
	pango_layout_set_text(draw_layout, text, -1);
	cairo_set_source_rgba(cr, fg[0], fg[1], fg[2], fg[3]);
	cairo_move_to(cr, (width - text_w) / 2.0, (height - text_h) / 2.0);
	pango_cairo_show_layout(cr, draw_layout);

	g_object_unref(draw_layout);
	pango_font_description_free(font);
	g_object_unref(layout);
	cairo_destroy(measure_cr);
	cairo_surface_destroy(measure_surface);
	cairo_destroy(cr);
	cairo_surface_flush(buffer->surface);

	*out_width = width;
	*out_height = height;
	return &buffer->base;
}

static bool add_label(struct shale_server *server, struct shale_node *node,
		      struct wlr_box box, char key, char *err, size_t errlen) {
	char text[2] = {key, '\0'};
	int width = 0, height = 0;
	struct wlr_buffer *buffer =
	    render_label_buffer(server, text, &width, &height);
	if (buffer == NULL) {
		snprintf(err, errlen, "failed to render easymotion label");
		return false;
	}

	struct wlr_scene_buffer *scene_buffer =
	    wlr_scene_buffer_create(server->easymotion.scene_tree, buffer);
	if (scene_buffer == NULL) {
		wlr_buffer_drop(buffer);
		snprintf(err, errlen,
			 "failed to create easymotion scene buffer");
		return false;
	}
	int radius = clamp_int(
	    shale_config_get_int(server, "easymotion.corner_radius", 5), 0,
	    128);
	wlr_scene_buffer_set_corner_radius(scene_buffer, radius);
	int lx = box.x + box.width / 2 - width / 2;
	int ly = box.y + box.height / 2 - height / 2;
	wlr_scene_node_set_position(&scene_buffer->node, lx, ly);

	struct shale_easymotion_label *label = shale_xcalloc(1, sizeof(*label));
	if (label == NULL) {
		wlr_scene_node_destroy(&scene_buffer->node);
		wlr_buffer_drop(buffer);
		snprintf(err, errlen, "out of memory");
		return false;
	}
	label->key = key;
	label->node_id = node->id;
	label->scene_buffer = scene_buffer;
	label->buffer = buffer;
	wl_list_insert(server->easymotion.labels.prev, &label->link);
	return true;
}

static bool toplevel_visible(struct shale_toplevel *toplevel) {
	return toplevel != NULL && toplevel->node != NULL &&
	       toplevel->scene_tree != NULL &&
	       toplevel->scene_tree->node.enabled;
}

static bool add_node_candidate(struct collect_ctx *ctx, struct shale_node *node,
			       struct wlr_box box) {
	if (node == NULL || node->client == NULL ||
	    !toplevel_visible(node->client)) {
		return true;
	}
	if (ctx->count >= ctx->max) {
		return true;
	}
	char key = ctx->server->easymotion.keys[ctx->count];
	if (!add_label(ctx->server, node, box, key, ctx->err, ctx->errlen)) {
		return false;
	}
	ctx->count++;
	return true;
}

// Monocle leaves all share the same full-screen node->rectangle (only the
// topmost is actually drawn), so labeling them at their real rectangle would
// stack every label on top of each other. Spread them across a grid over
// the desktop instead, purely for label placement -- doesn't touch layout.
static struct wlr_box monocle_slot_box(struct wlr_box area, int index,
				       int count) {
	int cols = (int)ceil(sqrt((double)count));
	if (cols < 1) {
		cols = 1;
	}
	int rows = (count + cols - 1) / cols;
	int col = index % cols;
	int row = index / cols;
	int cell_w = area.width / cols;
	int cell_h = area.height / rows;
	return (struct wlr_box){
	    .x = area.x + col * cell_w,
	    .y = area.y + row * cell_h,
	    .width = cell_w,
	    .height = cell_h,
	};
}

static void count_monocle_candidate(struct shale_node *node, void *data) {
	int *count = data;
	if (node->client != NULL && toplevel_visible(node->client)) {
		(*count)++;
	}
}

static void add_leaf_candidate(struct shale_node *node, void *data) {
	struct collect_ctx *ctx = data;
	if (ctx->err[0] != '\0') {
		return;
	}
	struct wlr_box box = node->rectangle;
	if (ctx->monocle && node->client != NULL &&
	    toplevel_visible(node->client)) {
		box = monocle_slot_box(ctx->monocle_area, ctx->monocle_index,
				       ctx->monocle_count);
		ctx->monocle_index++;
	}
	if (!add_node_candidate(ctx, node, box)) {
		return;
	}
}

static bool collect_labels(struct shale_server *server, char *err,
			   size_t errlen) {
	struct collect_ctx ctx = {
	    .server = server,
	    .max = (int)strlen(server->easymotion.keys),
	    .err = err,
	    .errlen = errlen,
	};
	struct shale_monitor *m = server->mon_head;
	for (; m != NULL; m = m->next) {
		struct shale_desktop *d = m->desk;
		if (d == NULL) {
			continue;
		}
		ctx.monocle = d->layout == DESKTOP_MONOCLE;
		if (ctx.monocle) {
			int total = 0;
			shale_tree_for_each_leaf(
			    d->root, count_monocle_candidate, &total);
			ctx.monocle_index = 0;
			ctx.monocle_count = total;
			ctx.monocle_area = shale_desktop_layout_rect(d);
		}
		shale_tree_for_each_leaf(d->root, add_leaf_candidate, &ctx);
	}
	struct shale_floating_entry *floating;
	wl_list_for_each(floating, &server->floating.entries, link) {
		struct shale_toplevel *tl = floating->toplevel;
		if (ctx.err[0] != '\0') {
			return false;
		}
		if (tl != NULL) {
			add_node_candidate(&ctx, tl->node, tl->node->rectangle);
		}
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		struct shale_toplevel *tl = scratch->toplevel;
		if (ctx.err[0] != '\0') {
			return false;
		}
		if (tl != NULL) {
			add_node_candidate(&ctx, tl->node, tl->scratchpad_box);
		}
	}
	if (ctx.count == 0) {
		snprintf(err, errlen, "no visible windows to label");
		return false;
	}
	return true;
}

static bool build_action(const char *tmpl, uint32_t node_id, char *out,
			 size_t outlen) {
	const char *needle = strstr(tmpl, "{}");
	if (needle == NULL) {
		return false;
	}
	char node[32];
	snprintf(node, sizeof(node), "0x%x", node_id);
	size_t pre = (size_t)(needle - tmpl);
	size_t need = pre + strlen(node) + strlen(needle + 2) + 1;
	if (need > outlen) {
		return false;
	}
	memcpy(out, tmpl, pre);
	out[pre] = '\0';
	strcat(out, node);
	strcat(out, needle + 2);
	return true;
}

static int split_words(char *buf, char **argv, int max) {
	int argc = 0;
	char *p = buf;
	while (*p != '\0' && argc < max) {
		while (isspace((unsigned char)*p)) {
			p++;
		}
		if (*p == '\0') {
			break;
		}
		argv[argc++] = p;
		while (*p != '\0' && !isspace((unsigned char)*p)) {
			p++;
		}
		if (*p != '\0') {
			*p++ = '\0';
		}
	}
	return argc;
}

static void run_action(struct shale_server *server, uint32_t node_id) {
	char action[768];
	if (!build_action(server->easymotion.action, node_id, action,
			  sizeof(action))) {
		shale_log_error(
		    "easymotion action is missing '{}' or is too long");
		easymotion_clear(server);
		return;
	}
	easymotion_clear(server);

	char *argv[64];
	int argc = split_words(action, argv, 64);
	if (argc == 0) {
		return;
	}
	struct ipc_command cmd;
	char err[256];
	if (!ipc_parse(argc, argv, &cmd, err, sizeof(err))) {
		shale_log_error("easymotion action parse failed: %s", err);
		return;
	}
	struct ipc_response resp = ipc_exec(server, &cmd, NULL);
	if (resp.status != IPC_OK) {
		const char *payload = "unknown error";
		if (resp.payload != NULL) {
			payload = resp.payload;
		}
		shale_log_error("easymotion action failed: %s", payload);
	}
	free(resp.payload);
}

void shale_easymotion_init(struct shale_server *server) {
	wl_list_init(&server->easymotion.labels);
	snprintf(server->easymotion.keys, sizeof(server->easymotion.keys), "%s",
		 DEFAULT_KEYS);
}

void shale_easymotion_finish(struct shale_server *server) {
	easymotion_clear(server);
}

// The scene is a flat list of siblings under server->scene->tree, and
// everything from focus-raise to scratchpad-show reorders it with its own
// raise_to_top() call. Re-asserting every frame is cheaper and far less
// fragile than hunting down and patching every such call site.
void shale_easymotion_ensure_on_top(struct shale_server *server) {
	if (server->easymotion.active &&
	    server->easymotion.scene_tree != NULL) {
		wlr_scene_node_raise_to_top(
		    &server->easymotion.scene_tree->node);
	}
}

bool shale_easymotion_begin(struct shale_server *server, const char *action,
			    char *err, size_t errlen) {
	if (server->scene == NULL) {
		snprintf(err, errlen, "scene is not initialized");
		return false;
	}
	easymotion_clear(server);
	snprintf(server->easymotion.action, sizeof(server->easymotion.action),
		 "%s", DEFAULT_ACTION);
	if (action != NULL && action[0] != '\0') {
		snprintf(server->easymotion.action,
			 sizeof(server->easymotion.action), "%s", action);
	}
	if (strstr(server->easymotion.action, "{}") == NULL) {
		snprintf(err, errlen, "easymotion action must contain '{}'");
		return false;
	}
	const char *keys = shale_config_get(server, "easymotion.keys");
	if (keys == NULL || keys[0] == '\0') {
		keys = DEFAULT_KEYS;
	}
	snprintf(server->easymotion.keys, sizeof(server->easymotion.keys), "%s",
		 keys);

	server->easymotion.scene_tree =
	    wlr_scene_tree_create(&server->scene->tree);
	if (server->easymotion.scene_tree == NULL) {
		snprintf(err, errlen, "failed to create easymotion overlay");
		return false;
	}
	if (!collect_labels(server, err, errlen)) {
		easymotion_clear(server);
		return false;
	}
	server->easymotion.active = true;
	wlr_scene_node_raise_to_top(&server->easymotion.scene_tree->node);
	schedule_overlay_frame(server);
	return true;
}

bool shale_easymotion_handle_key(struct shale_server *server,
				 xkb_keysym_t keysym, bool released) {
	if (!server->easymotion.active) {
		return false;
	}
	if (released) {
		return true;
	}
	if (keysym == XKB_KEY_Escape) {
		easymotion_clear(server);
		return true;
	}
	char utf8[8] = {0};
	int len = xkb_keysym_to_utf8(keysym, utf8, sizeof(utf8));
	if (len != 2) {
		return true;
	}
	char key = (char)tolower((unsigned char)utf8[0]);
	struct shale_easymotion_label *label;
	wl_list_for_each(label, &server->easymotion.labels, link) {
		if (label->key == key) {
			run_action(server, label->node_id);
			return true;
		}
	}
	return true;
}
