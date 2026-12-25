// SPDX-License-Identifier: BSD-2-Clause
/* The Wayland client of the tests. client_loop.h describes how a test talks to it, and
 * wayland_input.c has the commands and events of the input devices.
 *
 * - open NAME [fixed|shadow|uneven|gtk|dark]: a window with this app_id; fixed: of one size, so it
 * floats; shadow: its buffer is 20 pixels larger on each side; uneven: and 12 more at the right, in
 * a color of its own; gtk: as shadow, and it draws in a subsurface, as Firefox does; dark: the
 * same, and the surface below that one is black. Says mapped NAME.
 * - open NAME child|modal PARENT: a dialog of the window PARENT.
 * - parent NAME [PARENT]: the window becomes a dialog of PARENT, or of none.
 * - unmap NAME: takes the window off the monitor; open shows it again.
 * - close NAME: destroys it, as an answer to the server too. Says closed NAME.
 * - title NAME TITLE
 * - inhibit NAME: the window keeps the session awake until it closes.
 * - shortcuts NAME [off]: it asks for the keys that shale has bindings for, or gives them back.
 * - activate NAME [press]: asks for the focus, with the last press as the reason or with none.
 * - popup NAME PARENT X Y W H [grab]: a popup at X Y in the window PARENT. The server can close it.
 * - layer NAME LAYER HEIGHT [none|exclusive|demand]: a bar at the top of the monitor, or with
 * height 0 over all of it; again: another keyboard mode.
 * - layer NAME LAYER HEIGHT bar: 32 rows are opaque and keep the windows away, the next 32 are a
 * glass, and the rest is transparent.
 * - fields NAME [X Y W H RRGGBB]...: the layer surface has these fields, and is clear elsewhere.
 * - layer NAME background 0 wall: a wallpaper in a darker grey than the windows.
 * - freeze NAME, thaw NAME: the window answers no configure, as a busy client.
 * - pace: from now on a window draws a new size only after the frame of the one before, as GTK.
 * - late NAME first|with|page [view]: when its size changes it draws the last size for two more
 * frames, as a browser. first: its new geometry comes alone; with: with a picture of the last size,
 * or of the shadow alone when it draws in a subsurface; page: in the new size it draws the left
 * part of the last picture, for a page that has no new layout yet. view: a viewport gives its
 * picture the size.
 * - draw NAME: commits new content and asks for its frame callback. Says frame NAME.
 * - blink NAME: as draw, but only the 8x16 pixels at 40,40 change, to white and back, as with the
 * cursor of a terminal.
 * - play NAME COUNT RATE [blink]: COUNT frames, each at the callback of the one before, from two
 * buffers that are ready before. Says played NAME MISSED: how many frames came too late for RATE.
 * - commit NAME: a commit with nothing new.
 * - size NAME WIDTH HEIGHT: as draw, in a size that the client chooses.
 * - full NAME: fullscreen on the first monitor of the registry, as Minecraft asks for it.
 * - alpha NAME opaque|part|clear: from the next draw on the pixels have a color and alpha 0, and
 * the opaque region is the whole window, its upper 300 rows, or empty.
 * - gpu NAME [linear]: from the next draw on EGL draws the window, with alpha 0; linear: it is a
 * linear dmabuf in the memory of the CPU. Says no-dmabuf NAME when the server takes none.
 * - stripes: from now on each window has stripes of 8 px. A pixel is NNSSWW: 8 times the number of
 * the first letter of the name, so that a mix of two pictures has it too, 80 in each second stripe,
 * and the width of the window / 8.
 * - flip NAME COUNT: COUNT new contents, each waits until the one before was shown (FIFO). Says
 * frame NAME for the last.
 * - list: the windows of the foreign toplevel list. Says listed NAME IDENTIFIER for each.
 * - lock, unlock: a session lock with a surface on each monitor. Says locked, or lock-finished.
 * - capture NAME: a capture session of any window, frame after frame. Says captured NAME.
 * - look OUTPUT|WINDOW X Y W H: the color of this part of the picture. Says look OUTPUT RRGGBB, or
 * mixed. A capture with another number of bits than 8 for a color gives the bytes of the pixel.
 * - watch OUTPUT X Y W H: the same for each new picture. Says watch OUTPUT RRGGBB when it changes.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "client_loop.h"
#include "content-type-v1-client-protocol.h"
#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "fifo-v1-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "linux-dmabuf-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "wayland_client.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-dialog-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

struct monitor {
	struct wl_list link;
	uint32_t global;
	char name[32];
	struct wl_output *output;
	struct wl_surface *surface;
	struct ext_session_lock_surface_v1 *lock_surface;
};

struct listed {
	struct wl_list link;
	struct ext_foreign_toplevel_handle_v1 *handle;
	char name[64];
	char identifier[64];
};

struct capture {
	char name[64];
	int width, height;
	uint32_t format;
	struct wl_buffer *buffer;
	uint32_t *pixels; /* of buffer, for look */
	int area[4];
	bool watches;
	char seen[20]; /* what watch said last */
	struct ext_image_copy_capture_session_v1 *session;
};

struct wl_display *display;
struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
bool says_states;
bool says_sizes;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wp_content_type_manager_v1 *content_type_manager;
static struct wp_viewporter *viewporter;
static struct wp_fifo_manager_v1 *fifo_manager;
static struct zwp_idle_inhibit_manager_v1 *idle_inhibit_manager;
static struct zwp_keyboard_shortcuts_inhibit_manager_v1 *shortcuts_manager;
static struct xdg_activation_v1 *activation;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct xdg_wm_dialog_v1 *dialogs;
static struct ext_session_lock_manager_v1 *lock_manager;
static struct ext_session_lock_v1 *lock;
static struct ext_foreign_toplevel_image_capture_source_manager_v1 *source_manager;
static struct ext_output_image_capture_source_manager_v1 *output_source_manager;
static struct ext_image_copy_capture_manager_v1 *capture_manager;
static struct wl_list windows, monitors, list;

void *must(void *object) {
	if (object == NULL) {
		fail("out of memory, or the server lacks a protocol");
	}
	return object;
}

/* A capture has the format that the driver of the server reads fastest: NVIDIA gives 3 bytes. */
static int bytes_per_pixel(uint32_t format) {
	switch (format) {
	case WL_SHM_FORMAT_RGB565:
	case WL_SHM_FORMAT_RGBX4444:
	case WL_SHM_FORMAT_RGBA4444:
	case WL_SHM_FORMAT_RGBX5551:
	case WL_SHM_FORMAT_RGBA5551:
		return 2;
	case WL_SHM_FORMAT_RGB888:
	case WL_SHM_FORMAT_BGR888:
		return 3;
	case WL_SHM_FORMAT_BGR161616:
	case WL_SHM_FORMAT_BGR161616F:
		return 6;
	case WL_SHM_FORMAT_XBGR16161616:
	case WL_SHM_FORMAT_ABGR16161616:
	case WL_SHM_FORMAT_XBGR16161616F:
	case WL_SHM_FORMAT_ABGR16161616F:
		return 8;
	default:
		return 4;
	}
}

/* Memory of one color. With map the caller writes in it, and unmaps it. */
static int make_memory(int size, int grey, uint32_t **map) {
	int fd = memfd_create("shale-test", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) != 0) {
		fail("no buffer of %d bytes", size);
	}
	void *pixels = must(mmap(NULL, (size_t)size, PROT_WRITE, MAP_SHARED, fd, 0));
	memset(pixels, grey, (size_t)size);
	if (map != NULL) {
		*map = pixels;
	} else {
		munmap(pixels, (size_t)size);
	}
	return fd;
}

/* Nobody writes in a buffer without map, so those of one size and color share their memory: to fill
 * it was most of the work of a client. */
static int plain_memory(int size, int grey) {
	static struct {
		int size, grey, fd;
	} kept[4];
	static unsigned int next;
	for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); i++) {
		if (kept[i].size == size && kept[i].grey == grey) {
			return kept[i].fd;
		}
	}
	unsigned int i = next++ % (sizeof(kept) / sizeof(kept[0]));
	if (kept[i].size != 0) {
		close(kept[i].fd);
	}
	kept[i].size = size;
	kept[i].grey = grey;
	kept[i].fd = make_memory(size, grey, NULL);
	return kept[i].fd;
}

/* A new buffer of one color; the server keeps the memory until it releases it. */
static struct wl_buffer *make_buffer(int width, int height, uint32_t format, uint32_t **map,
				     int grey) {
	int stride = width * bytes_per_pixel(format), size = stride * height;
	int fd = map != NULL ? make_memory(size, grey, map) : plain_memory(size, grey);
	struct wl_shm_pool *pool = wl_shm_create_pool(must(shm), fd, size);
	struct wl_buffer *buffer =
	    wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
	wl_shm_pool_destroy(pool);
	if (map != NULL) {
		close(fd);
	}
	return buffer;
}

static bool keeps_buffers; /* as most programs do, to draw in them again */
static bool paces;
static bool stripes; /* 8 px wide; the color has the name and the width of the window */

static void buffer_release(UNUSED void *data, struct wl_buffer *buffer) {
	if (!keeps_buffers) {
		wl_buffer_destroy(buffer);
	}
}

static const struct wl_buffer_listener buffer_listener = {.release = buffer_release};

void surface_draw(struct wl_surface *surface, int width, int height, int grey) {
	struct wl_buffer *buffer = make_buffer(width, height, WL_SHM_FORMAT_XRGB8888, NULL, grey);
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, width, height);
	wl_surface_commit(surface);
}

/* --- windows */
/* In steps of 8, as a terminal draws in cells. The software renderer crashes in a capture of
 * another width (docs/known-issues.md). */
static int picture_width(int width) { return width >= 8 ? width & ~7 : 200; }

static int picture_height(int height) { return height > 0 ? height : 150; }

static void buffer_draw(struct window *w, struct wl_surface *surface, int margin,
			bool only_cursor) {
	int width = picture_width(w->drawn_width), height = picture_height(w->drawn_height);
	if (w->gpu) {
		gpu_draw(w, surface, width, height);
		return;
	}
	if (w->view != NULL && margin == 0) {
		wp_viewport_set_destination(w->view, width, height);
		height *= 2;
	}
	int stride = width + 2 * margin + w->uneven, cursor = margin + 40;
	bool striped = stripes, plain = !w->no_alpha && !w->cursor && !striped;
	uint32_t *pixels = NULL;
	struct wl_buffer *buffer =
	    make_buffer(stride, height + 2 * margin,
			w->no_alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888,
			plain ? NULL : &pixels, w->wall ? 0x40 : 0x80);
	for (int i = 0; w->no_alpha && i < stride * (height + 2 * margin); i++) {
		int row = i / stride;
		pixels[i] = !w->bar ? 0x808080 : row < 32 ? 0xff808080 : row < 64 ? 0x40202020 : 0;
	}
	for (int i = 0; striped && i < stride * (height + 2 * margin); i++) {
		int column = (i % stride - margin) / 8;
		if (w->dark && surface == w->surface) {
			pixels[i] = 0;
			continue;
		}
		if (w->uneven > 0 && i % stride >= margin + width) {
			pixels[i] = (uint32_t)((w->name[0] & 31) << 19 | 4 << 16);
			continue;
		}
		pixels[i] = (uint32_t)((w->name[0] & 31) << 19 | (column & 1) << 15 |
				       (w->page_width > 0 ? w->page_width : width) / 8);
	}
	for (int y = cursor; w->cursor && y < cursor + 16; y++) {
		memset(pixels + (ptrdiff_t)y * stride + cursor, 0xff, 8 * sizeof(*pixels));
	}
	if (!plain) {
		munmap(pixels, (size_t)stride * (size_t)(height + 2 * margin) * sizeof(*pixels));
	}
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(surface, buffer, 0, 0);
	if (only_cursor) {
		wl_surface_damage(surface, cursor, cursor, 8, 16);
	} else {
		wl_surface_damage(surface, 0, 0, INT32_MAX, INT32_MAX);
	}
	if (margin > 0) {
		xdg_surface_set_window_geometry(w->xdg_surface, margin, margin, width, height);
	}
	wl_surface_commit(surface);
}

static struct wl_surface *drawn_surface(struct window *w) {
	return w->content != NULL ? w->content : w->surface;
}

static void window_draw(struct window *w, bool only_cursor) {
	buffer_draw(w, drawn_surface(w), w->content != NULL ? 0 : w->margin, only_cursor);
}

static void window_show(struct window *w);

static void late_shown(void *data, struct wl_callback *callback, UNUSED uint32_t time);

static const struct wl_callback_listener late_listener = {.done = late_shown};

/* The surface with the picture asks: a hidden one gets no frame. */
static void late_wait(struct window *w) {
	w->late_frame = wl_surface_frame(drawn_surface(w));
	wl_callback_add_listener(w->late_frame, &late_listener, w);
	wl_surface_commit(drawn_surface(w));
}

static void late_shown(void *data, struct wl_callback *callback, UNUSED uint32_t time) {
	struct window *w = data;
	wl_callback_destroy(callback);
	w->late_frame = NULL;
	if (--w->late_frames > 0) {
		late_wait(w);
	} else {
		window_show(w);
	}
}

/* Commits the new geometry with the picture that it has. False: now the new picture comes. */
static bool draws_late(struct window *w) {
	if (w->late_frame != NULL) {
		wl_surface_commit(w->surface);
		return true;
	}
	if (!w->mapped || (w->width == w->drawn_width && w->height == w->drawn_height) ||
	    w->late_frames == 0) {
		w->late_frames = 2;
		return false;
	}
	if (strcmp(w->late, "first") == 0) {
		wl_surface_commit(w->surface);
	} else if (strcmp(w->late, "page") == 0) {
		w->page_width = picture_width(w->drawn_width);
		w->drawn_width = w->width;
		w->drawn_height = w->height;
		if (w->content != NULL) {
			buffer_draw(w, w->surface, w->margin, false);
		}
		window_draw(w, false);
		w->page_width = 0;
	} else if (w->content == NULL) {
		window_draw(w, false);
	} else { /* the size of the shadow is new, and that of the picture in it is not */
		const int width = w->drawn_width, height = w->drawn_height;
		w->drawn_width = w->width;
		w->drawn_height = w->height;
		buffer_draw(w, w->surface, w->margin, false);
		w->drawn_width = width;
		w->drawn_height = height;
	}
	late_wait(w);
	return true;
}

static void window_show(struct window *w) {
	if (says_sizes &&
	    (!w->mapped || w->width != w->drawn_width || w->height != w->drawn_height)) {
		say("size %s %d %d", w->name, w->width, w->height);
	}
	if (w->late[0] != '\0') {
		xdg_surface_set_window_geometry(w->xdg_surface, w->margin, w->margin,
						picture_width(w->width), picture_height(w->height));
		if (draws_late(w)) {
			return;
		}
	}
	w->drawn_width = w->width;
	w->drawn_height = w->height;
	if (w->content != NULL) {
		buffer_draw(w, w->surface, w->margin, false);
	}
	window_draw(w, false);
	if (!w->mapped) {
		w->mapped = true;
		say("mapped %s", w->name);
	}
}

static void window_unmap(struct window *w) {
	wl_surface_attach(w->surface, NULL, 0, 0);
	wl_surface_commit(w->surface);
	w->mapped = false;
	w->frozen = true; /* a configure from before has no answer any more */
}

static void window_answer(struct window *w);

static void size_shown(void *data, struct wl_callback *callback, UNUSED uint32_t time) {
	struct window *w = data;
	wl_callback_destroy(callback);
	w->size_frame = NULL;
	if (w->answered != w->serial && !w->frozen) {
		window_answer(w);
	}
}

static const struct wl_callback_listener size_listener = {.done = size_shown};

static void window_answer(struct window *w) {
	if (w->size_frame != NULL) {
		return;
	}
	if (paces) {
		w->size_frame = wl_surface_frame(w->surface);
		wl_callback_add_listener(w->size_frame, &size_listener, w);
	}
	w->answered = w->serial;
	xdg_surface_ack_configure(w->xdg_surface, w->serial);
	window_show(w);
}

static void xdg_surface_configure(void *data, UNUSED struct xdg_surface *xdg_surface,
				  uint32_t serial) {
	struct window *w = data;
	w->serial = serial;
	if (w->vanishes) {
		w->vanishes = false;
		window_unmap(w);
		say("vanished %s %d %d", w->name, w->width, w->height);
	} else if (!w->frozen) {
		window_answer(w);
	}
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

/* wayland-scanner sets the parameters of the listeners. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void toplevel_configure(void *data, UNUSED struct xdg_toplevel *toplevel, int32_t width,
			       int32_t height, struct wl_array *states) {
	struct window *w = data;
	w->width = width;
	w->height = height;
	bool suspended = false;
	const uint32_t *state;
	wl_array_for_each(state, states) {
		suspended = suspended || *state == XDG_TOPLEVEL_STATE_SUSPENDED;
	}
	if (says_states && suspended != w->suspended) {
		say("%s %s", suspended ? "suspended" : "resumed", w->name);
	}
	w->suspended = suspended;
}

static void window_destroy(struct window *w) {
	say("closed %s", w->name);
	if (w->size_frame != NULL) {
		wl_callback_destroy(w->size_frame);
	}
	if (w->late_frame != NULL) {
		wl_callback_destroy(w->late_frame);
	}
	if (w->view != NULL) {
		wp_viewport_destroy(w->view);
	}
	if (w->toplevel != NULL) {
		xdg_toplevel_destroy(w->toplevel);
	}
	if (w->popup != NULL) {
		xdg_popup_destroy(w->popup);
	}
	if (w->xdg_surface != NULL) {
		xdg_surface_destroy(w->xdg_surface);
	}
	if (w->layer != NULL) {
		zwlr_layer_surface_v1_destroy(w->layer);
	}
	input_forget(w->surface);
	gpu_forget(w);
	if (w->content != NULL) {
		wl_subsurface_destroy(w->inside);
		wl_surface_destroy(w->content);
	}
	wl_surface_destroy(w->surface);
	wl_list_remove(&w->link);
	free(w);
}

static void toplevel_close(void *data, UNUSED struct xdg_toplevel *toplevel) {
	window_destroy(data);
}

static void toplevel_bounds(UNUSED void *data, UNUSED struct xdg_toplevel *toplevel,
			    UNUSED int32_t width, UNUSED int32_t height) {}

static void toplevel_capabilities(UNUSED void *data, UNUSED struct xdg_toplevel *toplevel,
				  UNUSED struct wl_array *capabilities) {}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure,
    .close = toplevel_close,
    .configure_bounds = toplevel_bounds,
    .wm_capabilities = toplevel_capabilities,
};

struct window *find_window(const char *name) {
	struct window *w;
	wl_list_for_each(w, &windows, link) {
		if (strcmp(w->name, name) == 0) {
			return w;
		}
	}
	return NULL;
}

const char *surface_name(struct wl_surface *surface) {
	struct monitor *s;
	wl_list_for_each(s, &monitors, link) {
		if (s->lock_surface != NULL && s->surface == surface) {
			return s->name;
		}
	}
	struct window *w = surface != NULL ? wl_surface_get_user_data(surface) : NULL;
	return w != NULL ? w->name : "-";
}

static struct window *window_new(const char *name) {
	struct window *w = must(calloc(1, sizeof(*w)));
	snprintf(w->name, sizeof(w->name), "%s", name);
	w->surface = wl_compositor_create_surface(must(compositor));
	wl_surface_set_user_data(w->surface, w);
	wl_list_insert(&windows, &w->link);
	return w;
}

static void window_xdg(struct window *w) {
	w->xdg_surface = xdg_wm_base_get_xdg_surface(must(wm_base), w->surface);
	xdg_surface_add_listener(w->xdg_surface, &xdg_surface_listener, w);
}

/* The ok means that the server has the window. */
static bool window_map(struct window *w, const char *name) {
	w->frozen = false;
	wl_surface_commit(w->surface);
	/* The server can close a popup before it is on the monitor. */
	while ((w = find_window(name)) != NULL && !w->mapped) {
		if (wl_display_roundtrip(display) < 0) {
			return false;
		}
	}
	return true;
}

static struct xdg_toplevel *find_toplevel(const char *name) {
	struct window *w = must(find_window(name));
	return must(w->toplevel);
}

static struct window *find_or_create(const char *name) {
	struct window *w = find_window(name);
	if (w == NULL) {
		w = window_new(name);
		window_xdg(w);
		w->toplevel = xdg_surface_get_toplevel(w->xdg_surface);
		xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
	}
	return w;
}

/* As a server that opens a window for its caller: the token comes before the first frame. */
static bool cmd_token(UNUSED int argc, char **argv) {
	xdg_activation_v1_activate(must(activation), argv[2], find_or_create(argv[1])->surface);
	return true;
}

static bool cmd_open(int argc, char **argv) {
	struct window *w = find_or_create(argv[1]);
	xdg_toplevel_set_app_id(w->toplevel, w->name); /* an unmap takes it away */
	if (argc > 3) {
		struct window *parent = must(find_window(argv[3]));
		xdg_toplevel_set_parent(w->toplevel, parent->toplevel);
		if (strcmp(argv[2], "modal") == 0) {
			xdg_dialog_v1_set_modal(
			    xdg_wm_dialog_v1_get_xdg_dialog(must(dialogs), w->toplevel));
		}
	} else if (argc > 2 && strncmp(argv[2], "size=", 5) == 0) { /* the least, the most */
		int size[4] = {0};
		sscanf(argv[2], "size=%d,%d,%d,%d", &size[0], &size[1], &size[2], &size[3]);
		xdg_toplevel_set_min_size(w->toplevel, size[0], size[1]);
		xdg_toplevel_set_max_size(w->toplevel, size[2], size[3]);
	} else if (argc > 2 && strcmp(argv[2], "fixed") != 0) {
		w->margin = 20;
		w->dark = strcmp(argv[2], "dark") == 0;
		w->uneven = strcmp(argv[2], "uneven") == 0 ? 12 : 0;
		if (w->dark || strcmp(argv[2], "gtk") == 0) {
			w->content = wl_compositor_create_surface(compositor);
			w->inside = wl_subcompositor_get_subsurface(must(subcompositor), w->content,
								    w->surface);
			wl_subsurface_set_position(w->inside, w->margin, w->margin);
			wl_subsurface_set_desync(w->inside);
		}
	} else if (argc > 2) {
		xdg_toplevel_set_min_size(w->toplevel, 200, 150);
		xdg_toplevel_set_max_size(w->toplevel, 200, 150);
	}
	return window_map(w, argv[1]);
}

static bool cmd_parent(int argc, char **argv) {
	xdg_toplevel_set_parent(find_toplevel(argv[1]), argc > 2 ? find_toplevel(argv[2]) : NULL);
	return true;
}

/* --- popups and layer surfaces */
static void popup_configure(void *data, UNUSED struct xdg_popup *popup, UNUSED int32_t x,
			    UNUSED int32_t y, int32_t width, int32_t height) {
	struct window *w = data;
	w->width = width;
	w->height = height;
}

static void popup_done(void *data, UNUSED struct xdg_popup *popup) { window_destroy(data); }

static void popup_repositioned(UNUSED void *data, UNUSED struct xdg_popup *popup,
			       UNUSED uint32_t token) {}

static const struct xdg_popup_listener popup_listener = {
    .configure = popup_configure,
    .popup_done = popup_done,
    .repositioned = popup_repositioned,
};

static bool cmd_popup(int argc, char **argv) {
	struct window *parent = must(find_window(argv[2]));
	if (argc < 7) {
		return false;
	}
	if (find_window(argv[1]) != NULL) { /* again, after an unmap */
		return window_map(find_window(argv[1]), argv[1]);
	}
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(must(wm_base));
	xdg_positioner_set_size(positioner, atoi(argv[5]), atoi(argv[6]));
	xdg_positioner_set_anchor_rect(positioner, atoi(argv[3]), atoi(argv[4]), 1, 1);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
	bool slides = argc > 7 && strcmp(argv[7], "slides") == 0;
	if (slides) {
		xdg_positioner_set_constraint_adjustment(
		    positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X);
	}
	struct window *w = window_new(argv[1]);
	window_xdg(w);
	w->popup = xdg_surface_get_popup(w->xdg_surface, parent->xdg_surface, positioner);
	xdg_popup_add_listener(w->popup, &popup_listener, w);
	xdg_positioner_destroy(positioner);
	if (parent->layer != NULL) {
		zwlr_layer_surface_v1_get_popup(parent->layer, w->popup);
	}
	if (argc > 7 && !slides) {
		xdg_popup_grab(w->popup, input_seat(), input_serial());
	}
	return window_map(w, argv[1]);
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
			    uint32_t width, uint32_t height) {
	struct window *w = data;
	w->width = (int)width;
	w->height = (int)height;
	zwlr_layer_surface_v1_ack_configure(layer, serial);
	window_show(w);
}

static void layer_closed(void *data, UNUSED struct zwlr_layer_surface_v1 *layer) {
	window_destroy(data);
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static bool cmd_layer(int argc, char **argv) {
	static const char *const layers[] = {"background", "bottom", "top", "overlay"};
	uint32_t layer = 0, height = (uint32_t)atoi(argv[3]);
	while (layer < 4 && strcmp(argv[2], layers[layer]) != 0) {
		layer++;
	}
	struct window *w = find_window(argv[1]);
	if (w == NULL) {
		w = window_new(argv[1]);
		w->layer = zwlr_layer_shell_v1_get_layer_surface(must(layer_shell), w->surface,
								 NULL, layer, w->name);
		zwlr_layer_surface_v1_add_listener(w->layer, &layer_listener, w);
		zwlr_layer_surface_v1_set_anchor(
		    w->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
				  ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
				  (height > 0 ? 0 : ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM));
		zwlr_layer_surface_v1_set_size(w->layer, 0, height);
		w->bar = w->no_alpha = argc > 4 && strcmp(argv[4], "bar") == 0;
		w->wall = argc > 4 && strcmp(argv[4], "wall") == 0;
		zwlr_layer_surface_v1_set_exclusive_zone(w->layer, w->bar ? 32 : (int32_t)height);
	}
	const char *keyboard = argc > 4 ? argv[4] : "none";
	zwlr_layer_surface_v1_set_keyboard_interactivity(
	    w->layer, *keyboard == 'e'	 ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
		      : *keyboard == 'd' ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND
					 : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
	return window_map(w, argv[1]);
}

/* place <layer surface> <margin at the top> <height> */
static bool cmd_place(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	zwlr_layer_surface_v1_set_anchor(w->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
						       ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
						       ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	zwlr_layer_surface_v1_set_margin(w->layer, atoi(argv[2]), 0, 0, 0);
	zwlr_layer_surface_v1_set_size(w->layer, 0, (uint32_t)atoi(argv[3]));
	wl_surface_commit(w->surface);
	return true;
}

/* fields <layer surface> [<x> <y> <width> <height> <RRGGBB>]...: nothing else is drawn. */
static bool cmd_fields(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	uint32_t *pixels;
	struct wl_buffer *buffer =
	    make_buffer(w->width, w->height, WL_SHM_FORMAT_ARGB8888, &pixels, 0);
	const int count = w->width * w->height;
	for (int i = 2; i + 4 < argc; i += 5) {
		const int left = atoi(argv[i]), top = atoi(argv[i + 1]);
		const int right = left + atoi(argv[i + 2]), bottom = top + atoi(argv[i + 3]);
		const uint32_t color = 0xff000000 | (uint32_t)strtoul(argv[i + 4], NULL, 16);
		for (int at = 0; at < count; at++) {
			const int x = at % w->width, y = at / w->width;
			if (x >= left && x < right && y >= top && y < bottom) {
				pixels[at] = color;
			}
		}
	}
	munmap(pixels, (size_t)count * sizeof(*pixels));
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(w->surface, buffer, 0, 0);
	wl_surface_damage(w->surface, 0, 0, INT32_MAX, INT32_MAX);
	wl_surface_commit(w->surface);
	return true;
}

/* reach <window> <height>: only its upper part takes the pointer. */
static bool cmd_reach(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct wl_region *region = wl_compositor_create_region(compositor);
	wl_region_add(region, 0, 0, INT32_MAX, atoi(argv[2]));
	wl_surface_set_input_region(w->surface, region);
	wl_region_destroy(region);
	wl_surface_commit(w->surface);
	return true;
}

static bool cmd_freeze(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	w->frozen = strcmp(argv[0], "freeze") == 0;
	if (!w->frozen) {
		xdg_surface_ack_configure(w->xdg_surface, w->serial);
		window_show(w);
	}
	return true;
}

static bool cmd_unmap(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	window_unmap(w);
	return wl_display_roundtrip(display) >= 0;
}

static bool cmd_vanish(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	w->vanishes = true;
	return true;
}

static bool cmd_close(UNUSED int argc, char **argv) {
	window_destroy(must(find_window(argv[1])));
	return true;
}

static bool cmd_title(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	xdg_toplevel_set_title(w->toplevel, argv[2]);
	return true;
}

static bool cmd_inhibit(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	zwp_idle_inhibit_manager_v1_create_inhibitor(must(idle_inhibit_manager), w->surface);
	return true;
}

static bool cmd_shortcuts(int argc, char **argv) {
	static struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor;
	if (argc > 2) {
		zwp_keyboard_shortcuts_inhibitor_v1_destroy(must(inhibitor));
		inhibitor = NULL;
	} else {
		struct window *w = must(find_window(argv[1]));
		inhibitor = zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(
		    must(shortcuts_manager), w->surface, input_seat());
	}
	return true;
}

static void token_done(void *data, struct xdg_activation_token_v1 *token, const char *value) {
	xdg_activation_v1_activate(activation, value, data);
	xdg_activation_token_v1_destroy(token);
}

static const struct xdg_activation_token_v1_listener token_listener = {.done = token_done};

static bool cmd_activate(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct xdg_activation_token_v1 *token =
	    xdg_activation_v1_get_activation_token(must(activation));
	xdg_activation_token_v1_add_listener(token, &token_listener, w->surface);
	if (argc > 2) {
		xdg_activation_token_v1_set_serial(token, input_serial(), input_seat());
	}
	xdg_activation_token_v1_commit(token);
	return wl_display_roundtrip(display) >= 0;
}

static void frame_done(void *data, struct wl_callback *callback, UNUSED uint32_t time) {
	say("frame %s", (char *)data);
	free(data);
	wl_callback_destroy(callback);
}

static const struct wl_callback_listener frame_listener = {.done = frame_done};

static bool cmd_draw(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	bool blinks = strcmp(argv[0], "blink") == 0;
	w->cursor = blinks && !w->cursor;
	wl_callback_add_listener(wl_surface_frame(drawn_surface(w)), &frame_listener,
				 must(strdup(w->name)));
	window_draw(w, blinks);
	return true;
}

static void play_next(void *data, struct wl_callback *callback, uint32_t time);

static const struct wl_callback_listener play_listener = {.done = play_next};

static void play_next(void *data, struct wl_callback *callback, UNUSED uint32_t time) {
	struct window *w = data;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	double ms = (double)now.tv_sec * 1e3 + (double)now.tv_nsec / 1e6;
	if (callback != NULL) {
		wl_callback_destroy(callback);
		/* A headless monitor waits whole milliseconds after each commit, so what is left of
		 * the time is work. On a real one, work longer than a period misses a frame. */
		int waits = 1000 / w->rate;
		w->missed += (int)((ms - w->played_at - waits) * w->rate / 1000);
	}
	w->played_at = ms;
	if (w->plays-- == 0) {
		say("played %s %d", w->name, w->missed);
		wl_buffer_destroy(w->pictures[0]);
		wl_buffer_destroy(w->pictures[1]);
		return;
	}
	wl_callback_add_listener(wl_surface_frame(w->surface), &play_listener, w);
	wl_surface_attach(w->surface, w->pictures[w->plays % 2], 0, 0);
	wl_surface_damage(w->surface, w->blinks ? 40 : 0, w->blinks ? 40 : 0,
			  w->blinks ? 8 : INT32_MAX, w->blinks ? 16 : INT32_MAX);
	wl_surface_commit(w->surface);
}

static bool cmd_play(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	int width = w->drawn_width & ~7, height = w->drawn_height;
	for (int i = 0; i < 2; i++) {
		uint32_t *pixels;
		w->pictures[i] = make_buffer(width, height, WL_SHM_FORMAT_XRGB8888, &pixels, 0x80);
		for (int y = 40; i > 0 && y < 56; y++) {
			memset(pixels + (ptrdiff_t)y * width + 40, 0xff, 8 * sizeof(*pixels));
		}
		munmap(pixels, (size_t)width * (size_t)height * sizeof(*pixels));
	}
	w->plays = atoi(argv[2]);
	w->rate = atoi(argv[3]);
	w->blinks = argc > 4;
	w->missed = 0;
	play_next(w, NULL, 0);
	return true;
}

static bool cmd_commit(UNUSED int argc, char **argv) {
	wl_surface_commit(drawn_surface(must(find_window(argv[1]))));
	return true;
}

static bool cmd_alpha(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct wl_region *region = wl_compositor_create_region(compositor);
	if (strcmp(argv[2], "opaque") == 0) {
		wl_region_add(region, 0, 0, INT32_MAX, INT32_MAX);
	} else if (strcmp(argv[2], "part") == 0) {
		wl_region_add(region, 0, 0, INT32_MAX, 300);
	}
	wl_surface_set_opaque_region(drawn_surface(w), region);
	wl_region_destroy(region);
	w->no_alpha = true;
	return true;
}

static bool cmd_keep(UNUSED int argc, UNUSED char **argv) {
	keeps_buffers = true;
	return true;
}

static bool cmd_pace(UNUSED int argc, UNUSED char **argv) {
	paces = true;
	return true;
}

static bool cmd_stripes(UNUSED int argc, UNUSED char **argv) {
	stripes = true;
	return true;
}

static bool cmd_late(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	snprintf(w->late, sizeof(w->late), "%s", argv[2]);
	w->late_frames = 2;
	if (argc > 3) {
		w->view = wp_viewporter_get_viewport(must(viewporter), drawn_surface(w));
	}
	return true;
}

/* It says that it shows a video, from its next commit on. */
static bool cmd_film(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct wp_content_type_v1 *type = wp_content_type_manager_v1_get_surface_content_type(
	    must(content_type_manager), w->surface);
	wp_content_type_v1_set_content_type(type, WP_CONTENT_TYPE_V1_TYPE_VIDEO);
	return true;
}

static bool cmd_gpu(int argc, char **argv) {
	if (!gpu_start(must(find_window(argv[1])), argc > 2)) {
		say("no-dmabuf %s", argv[1]);
	}
	return true;
}

static bool cmd_size(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	w->drawn_width = atoi(argv[2]);
	w->drawn_height = atoi(argv[3]);
	return cmd_draw(argc, argv);
}

/* The answer to the last configure has another size than that asked for. */
static bool cmd_take(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	xdg_surface_ack_configure(w->xdg_surface, w->serial);
	w->frozen = false;
	return cmd_size(argc, argv);
}

static bool cmd_flip(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct wp_fifo_v1 *fifo = wp_fifo_manager_v1_get_fifo(must(fifo_manager), w->surface);
	bool done = false;
	for (int left = atoi(argv[2]); left > 0; left--) {
		wp_fifo_v1_set_barrier(fifo);
		wp_fifo_v1_wait_barrier(fifo);
		if (left == 1) {
			done = cmd_draw(2, argv); /* asks for the frame */
		} else {
			window_draw(w, false);
		}
	}
	wp_fifo_v1_destroy(fifo);
	return done;
}

/* --- session lock */
static void lock_surface_configure(void *data, struct ext_session_lock_surface_v1 *lock_surface,
				   uint32_t serial, uint32_t width, uint32_t height) {
	struct monitor *s = data;
	ext_session_lock_surface_v1_ack_configure(lock_surface, serial);
	if (says_sizes) {
		say("size lock %u %u", width, height);
	}
	surface_draw(s->surface, (int)width, (int)height, 0x40);
}

static const struct ext_session_lock_surface_v1_listener lock_surface_listener = {
    .configure = lock_surface_configure,
};

static void lock_monitor(struct monitor *s) {
	s->surface = wl_compositor_create_surface(compositor);
	s->lock_surface = ext_session_lock_v1_get_lock_surface(lock, s->surface, s->output);
	ext_session_lock_surface_v1_add_listener(s->lock_surface, &lock_surface_listener, s);
}

static void unlock_monitor(struct monitor *s) {
	if (s->lock_surface != NULL) {
		ext_session_lock_surface_v1_destroy(s->lock_surface);
		wl_surface_destroy(s->surface);
		s->lock_surface = NULL;
	}
}

static void lock_locked(UNUSED void *data, UNUSED struct ext_session_lock_v1 *l) { say("locked"); }

static void lock_finished(UNUSED void *data, UNUSED struct ext_session_lock_v1 *l) {
	say("lock-finished");
}

static const struct ext_session_lock_v1_listener lock_listener = {
    .locked = lock_locked,
    .finished = lock_finished,
};

static bool cmd_lock(UNUSED int argc, UNUSED char **argv) {
	lock = ext_session_lock_manager_v1_lock(must(lock_manager));
	ext_session_lock_v1_add_listener(lock, &lock_listener, NULL);
	struct monitor *s;
	wl_list_for_each(s, &monitors, link) {
		lock_monitor(s);
	}
	return true;
}

static bool cmd_unlock(UNUSED int argc, UNUSED char **argv) {
	ext_session_lock_v1_unlock_and_destroy(must(lock));
	lock = NULL;
	struct monitor *s;
	wl_list_for_each(s, &monitors, link) {
		unlock_monitor(s);
	}
	return true;
}

/* --- window list and capture */
static void listed_app_id(void *data, UNUSED struct ext_foreign_toplevel_handle_v1 *handle,
			  const char *app_id) {
	struct listed *l = data;
	strncpy(l->name, app_id, sizeof(l->name) - 1);
}

static void listed_string(UNUSED void *data, UNUSED struct ext_foreign_toplevel_handle_v1 *handle,
			  UNUSED const char *text) {}

static void listed_identifier(void *data, UNUSED struct ext_foreign_toplevel_handle_v1 *handle,
			      const char *identifier) {
	struct listed *l = data;
	snprintf(l->identifier, sizeof(l->identifier), "%s", identifier);
}

static void listed_done(UNUSED void *data, UNUSED struct ext_foreign_toplevel_handle_v1 *handle) {}

static void listed_closed(void *data, struct ext_foreign_toplevel_handle_v1 *handle) {
	struct listed *l = data;
	ext_foreign_toplevel_handle_v1_destroy(handle);
	wl_list_remove(&l->link);
	free(l);
}

static const struct ext_foreign_toplevel_handle_v1_listener listed_listener = {
    .closed = listed_closed,
    .done = listed_done,
    .title = listed_string,
    .app_id = listed_app_id,
    .identifier = listed_identifier,
};

static void list_toplevel(UNUSED void *data, UNUSED struct ext_foreign_toplevel_list_v1 *l,
			  struct ext_foreign_toplevel_handle_v1 *handle) {
	struct listed *entry = must(calloc(1, sizeof(*entry)));
	entry->handle = handle;
	wl_list_insert(&list, &entry->link);
	ext_foreign_toplevel_handle_v1_add_listener(handle, &listed_listener, entry);
}

static void list_finished(UNUSED void *data, UNUSED struct ext_foreign_toplevel_list_v1 *l) {}

static const struct ext_foreign_toplevel_list_v1_listener list_listener = {
    .toplevel = list_toplevel,
    .finished = list_finished,
};

static void capture_next(struct capture *c);

static void look(struct capture *c) {
	const int *area = c->area;
	int size = bytes_per_pixel(c->format);
	int used = size == 4 ? 3 : size; /* not the alpha */
	const uint8_t *all = (const uint8_t *)c->pixels;
	const uint8_t *first = all + (ptrdiff_t)(area[1] * c->width + area[0]) * size;
	bool mixed = false;
	for (int y = area[1]; y < area[1] + area[3]; y++) {
		for (int x = area[0]; x < area[0] + area[2]; x++) {
			const uint8_t *pixel = all + (ptrdiff_t)(y * c->width + x) * size;
			mixed = mixed || memcmp(pixel, first, (size_t)used) != 0;
		}
	}
	bool red_first = c->format == WL_SHM_FORMAT_XBGR8888 ||
			 c->format == WL_SHM_FORMAT_ABGR8888 || c->format == WL_SHM_FORMAT_BGR888;
	char color[sizeof(c->seen)] = "mixed";
	for (int i = 0; i < used && !mixed; i++) {
		int byte = used == 3 && !red_first ? 2 - i : i;
		snprintf(color + (ptrdiff_t)i * 2, 3, "%02x", first[byte]);
	}
	if (c->watches) {
		if (strcmp(c->seen, color) != 0) {
			say("watch %s %s", c->name, color);
		}
		memcpy(c->seen, color, sizeof(color));
		capture_next(c);
		return;
	}
	say("look %s %s", c->name, color);
	munmap(c->pixels, (size_t)c->width * (size_t)c->height * (size_t)size);
	wl_buffer_destroy(c->buffer);
	ext_image_copy_capture_session_v1_destroy(c->session);
	free(c);
}

static void frame_ready(void *data, struct ext_image_copy_capture_frame_v1 *frame) {
	struct capture *c = data;
	ext_image_copy_capture_frame_v1_destroy(frame);
	if (c->pixels != NULL) {
		look(c);
		return;
	}
	say("captured %s", c->name);
	capture_next(c);
}

static void frame_failed(void *data, struct ext_image_copy_capture_frame_v1 *frame,
			 uint32_t reason) {
	struct capture *c = data;
	ext_image_copy_capture_frame_v1_destroy(frame);
	if (reason == EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS) {
		capture_next(
		    c); /* the window has a new size, and session_done has made the buffer */
	} else {
		say("capture-failed %s", c->name);
	}
}

static void frame_transform(UNUSED void *data, UNUSED struct ext_image_copy_capture_frame_v1 *frame,
			    UNUSED uint32_t transform) {}

static void frame_damage(UNUSED void *data, UNUSED struct ext_image_copy_capture_frame_v1 *frame,
			 UNUSED int32_t x, UNUSED int32_t y, UNUSED int32_t width,
			 UNUSED int32_t height) {}

static void frame_time(UNUSED void *data, UNUSED struct ext_image_copy_capture_frame_v1 *frame,
		       UNUSED uint32_t high, UNUSED uint32_t low, UNUSED uint32_t nsec) {}

static const struct ext_image_copy_capture_frame_v1_listener capture_frame_listener = {
    .transform = frame_transform,
    .damage = frame_damage,
    .presentation_time = frame_time,
    .ready = frame_ready,
    .failed = frame_failed,
};

static void capture_next(struct capture *c) {
	struct ext_image_copy_capture_frame_v1 *frame =
	    ext_image_copy_capture_session_v1_create_frame(c->session);
	ext_image_copy_capture_frame_v1_add_listener(frame, &capture_frame_listener, c);
	ext_image_copy_capture_frame_v1_attach_buffer(frame, c->buffer);
	ext_image_copy_capture_frame_v1_damage_buffer(frame, 0, 0, c->width, c->height);
	ext_image_copy_capture_frame_v1_capture(frame);
}

static void session_size(void *data, UNUSED struct ext_image_copy_capture_session_v1 *session,
			 uint32_t width, uint32_t height) {
	struct capture *c = data;
	c->width = (int)width;
	c->height = (int)height;
}

static void session_format(void *data, UNUSED struct ext_image_copy_capture_session_v1 *session,
			   uint32_t format) {
	((struct capture *)data)->format = format;
}

static void session_device(UNUSED void *data,
			   UNUSED struct ext_image_copy_capture_session_v1 *session,
			   UNUSED struct wl_array *device) {}

static void session_modifiers(UNUSED void *data,
			      UNUSED struct ext_image_copy_capture_session_v1 *session,
			      UNUSED uint32_t format, UNUSED struct wl_array *modifiers) {}

/* Comes at the start and after each new size of the window. */
static void session_done(void *data, UNUSED struct ext_image_copy_capture_session_v1 *session) {
	struct capture *c = data;
	bool first = c->buffer == NULL;
	if (!first) {
		wl_buffer_destroy(c->buffer);
	}
	c->buffer =
	    make_buffer(c->width, c->height, c->format, c->area[2] > 0 ? &c->pixels : NULL, 0);
	if (first) {
		capture_next(c);
	}
}

static void session_stopped(void *data, struct ext_image_copy_capture_session_v1 *session) {
	struct capture *c = data;
	say("capture-stopped %s", c->name);
	ext_image_copy_capture_session_v1_destroy(session);
}

static void output_geometry(UNUSED void *data, UNUSED struct wl_output *output, UNUSED int32_t x,
			    UNUSED int32_t y, UNUSED int32_t width, UNUSED int32_t height,
			    UNUSED int32_t subpixel, UNUSED const char *make,
			    UNUSED const char *model, UNUSED int32_t transform) {}

static void output_mode(UNUSED void *data, UNUSED struct wl_output *output, UNUSED uint32_t flags,
			UNUSED int32_t width, UNUSED int32_t height, UNUSED int32_t refresh) {}

static void output_done(UNUSED void *data, UNUSED struct wl_output *output) {}

static void output_scale(UNUSED void *data, UNUSED struct wl_output *output,
			 UNUSED int32_t factor) {}

static void output_name(void *data, UNUSED struct wl_output *output, const char *name) {
	struct monitor *s = data;
	snprintf(s->name, sizeof(s->name), "%s", name);
}

static void output_description(UNUSED void *data, UNUSED struct wl_output *output,
			       UNUSED const char *text) {}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};
/* NOLINTEND(bugprone-easily-swappable-parameters) */

static const struct ext_image_copy_capture_session_v1_listener session_listener = {
    .buffer_size = session_size,
    .shm_format = session_format,
    .dmabuf_device = session_device,
    .dmabuf_format = session_modifiers,
    .done = session_done,
    .stopped = session_stopped,
};

static struct capture *capture_start(const char *name, struct ext_image_capture_source_v1 *source) {
	struct capture *c = must(calloc(1, sizeof(*c)));
	snprintf(c->name, sizeof(c->name), "%s", name);
	c->session =
	    ext_image_copy_capture_manager_v1_create_session(must(capture_manager), source, 0);
	ext_image_copy_capture_session_v1_add_listener(c->session, &session_listener, c);
	ext_image_capture_source_v1_destroy(source);
	return c;
}

static bool cmd_full(UNUSED int argc, char **argv) {
	struct monitor *first =
	    wl_container_of(monitors.prev, first, link); /* new ones go in front */
	xdg_toplevel_set_fullscreen(find_toplevel(argv[1]), first->output);
	return true;
}

static struct ext_image_capture_source_v1 *source_of(const char *name) {
	struct monitor *s;
	wl_list_for_each(s, &monitors, link) {
		if (strcmp(s->name, name) == 0) {
			return ext_output_image_capture_source_manager_v1_create_source(
			    must(output_source_manager), s->output);
		}
	}
	struct listed *l;
	wl_list_for_each(l, &list, link) {
		if (strcmp(l->name, name) == 0) {
			return ext_foreign_toplevel_image_capture_source_manager_v1_create_source(
			    must(source_manager), l->handle);
		}
	}
	return NULL;
}

static bool cmd_look(UNUSED int argc, char **argv) {
	wl_display_roundtrip(display); /* a new monitor, */
	wl_display_roundtrip(display); /* and its name */
	struct ext_image_capture_source_v1 *source = source_of(argv[1]);
	if (source == NULL) {
		return false;
	}
	struct capture *c = capture_start(argv[1], source);
	for (int i = 0; i < 4; i++) {
		c->area[i] = atoi(argv[2 + i]);
	}
	c->watches = strcmp(argv[0], "watch") == 0;
	return true;
}

static bool cmd_capture(UNUSED int argc, char **argv) {
	struct ext_image_capture_source_v1 *source = source_of(argv[1]);
	if (source == NULL) {
		return false;
	}
	capture_start(argv[1], source);
	return true;
}

static bool cmd_list(UNUSED int argc, UNUSED char **argv) {
	struct listed *l;
	wl_list_for_each(l, &list, link) {
		say("listed %s %s", l->name, l->identifier);
	}
	return true;
}

/* --- connection */
static void wm_base_ping(UNUSED void *data, struct xdg_wm_base *base, uint32_t serial) {
	xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {.ping = wm_base_ping};

static void registry_global(UNUSED void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	const struct {
		const struct wl_interface *interface;
		uint32_t version;
		void **object;
	} globals[] = {
	    {&wl_compositor_interface, 4, (void **)&compositor},
	    {&wl_subcompositor_interface, 1, (void **)&subcompositor},
	    {&wl_shm_interface, 1, (void **)&shm},
	    {&xdg_wm_base_interface, getenv("OLD_XDG_SHELL") != NULL ? 2 : 6, (void **)&wm_base},
	    {&zwlr_layer_shell_v1_interface, 4, (void **)&layer_shell},
	    {&xdg_wm_dialog_v1_interface, 1, (void **)&dialogs},
	    {&ext_session_lock_manager_v1_interface, 1, (void **)&lock_manager},
	    {&wp_content_type_manager_v1_interface, 1, (void **)&content_type_manager},
	    {&wp_viewporter_interface, 1, (void **)&viewporter},
	    {&wp_fifo_manager_v1_interface, 1, (void **)&fifo_manager},
	    {&zwp_idle_inhibit_manager_v1_interface, 1, (void **)&idle_inhibit_manager},
	    {&zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1, (void **)&shortcuts_manager},
	    {&xdg_activation_v1_interface, 1, (void **)&activation},
	    {&ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1,
	     (void **)&source_manager},
	    {&ext_output_image_capture_source_manager_v1_interface, 1,
	     (void **)&output_source_manager},
	    {&ext_image_copy_capture_manager_v1_interface, 1, (void **)&capture_manager},
	    {&zwp_linux_dmabuf_v1_interface, 3, (void **)&linux_dmabuf},
	};
	for (size_t i = 0; i < sizeof(globals) / sizeof(globals[0]); i++) {
		if (strcmp(interface, globals[i].interface->name) == 0) {
			*globals[i].object = wl_registry_bind(
			    registry, name, globals[i].interface,
			    version < globals[i].version ? version : globals[i].version);
		}
	}
	input_global(registry, name, interface);
	if (wm_base != NULL && strcmp(interface, xdg_wm_base_interface.name) == 0) {
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, ext_foreign_toplevel_list_v1_interface.name) == 0) {
		ext_foreign_toplevel_list_v1_add_listener(
		    wl_registry_bind(registry, name, &ext_foreign_toplevel_list_v1_interface, 1),
		    &list_listener, NULL);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		struct monitor *s = must(calloc(1, sizeof(*s)));
		s->global = name;
		s->output = wl_registry_bind(registry, name, &wl_output_interface, 4);
		wl_output_add_listener(s->output, &output_listener, s);
		wl_list_insert(&monitors, &s->link);
		if (lock != NULL) {
			lock_monitor(s);
		}
	}
}

static void registry_global_remove(UNUSED void *data, UNUSED struct wl_registry *registry,
				   uint32_t name) {
	struct monitor *s, *tmp;
	wl_list_for_each_safe(s, tmp, &monitors, link) {
		if (s->global == name) {
			unlock_monitor(s);
			wl_output_destroy(s->output);
			wl_list_remove(&s->link);
			free(s);
		}
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static void check(int result) {
	if (result >= 0) {
		return;
	}
	const struct wl_interface *interface = NULL;
	uint32_t id;
	uint32_t code = wl_display_get_protocol_error(display, &interface, &id);
	fail("connection lost: %s error %u", interface != NULL ? interface->name : "no", code);
}

static void prepare(void) {
	check(wl_display_dispatch_pending(display));
	check(wl_display_flush(display));
}

/* wl_display_dispatch would wait for an event of ours, also when the socket had only one for the
 * queue of EGL: the release of a buffer that a monitor shows comes alone. */
static void receive(void) {
	if (wl_display_prepare_read(display) == 0) {
		check(wl_display_read_events(display));
	}
	check(wl_display_dispatch_pending(display));
}

static void roundtrip(void) { check(wl_display_roundtrip(display)); }

static const struct command commands[] = {
    {"open", 2, cmd_open},	 {"unmap", 2, cmd_unmap},	  {"vanish", 2, cmd_vanish},
    {"close", 2, cmd_close},	 {"popup", 7, cmd_popup},	  {"layer", 4, cmd_layer},
    {"freeze", 2, cmd_freeze},	 {"thaw", 2, cmd_freeze},	  {"draw", 2, cmd_draw},
    {"blink", 2, cmd_draw},	 {"lock", 1, cmd_lock},		  {"unlock", 1, cmd_unlock},
    {"capture", 2, cmd_capture}, {"look", 6, cmd_look},		  {"watch", 6, cmd_look},
    {"list", 1, cmd_list},	 {"flip", 3, cmd_flip},		  {"title", 3, cmd_title},
    {"parent", 2, cmd_parent},	 {"inhibit", 2, cmd_inhibit},	  {"activate", 2, cmd_activate},
    {"token", 3, cmd_token},	 {"size", 4, cmd_size},		  {"take", 4, cmd_take},
    {"full", 2, cmd_full},	 {"alpha", 3, cmd_alpha},	  {"gpu", 2, cmd_gpu},
    {"keep", 1, cmd_keep},	 {"commit", 2, cmd_commit},	  {"place", 4, cmd_place},
    {"reach", 3, cmd_reach},	 {"play", 4, cmd_play},		  {"stripes", 1, cmd_stripes},
    {"late", 3, cmd_late},	 {"film", 2, cmd_film},		  {"pace", 1, cmd_pace},
    {"fields", 2, cmd_fields},	 {"shortcuts", 2, cmd_shortcuts},
};

static bool run_command(int argc, char **argv) {
	const size_t own = sizeof(commands) / sizeof(commands[0]);
	for (size_t i = 0; i < own + input_command_count; i++) {
		const struct command *c = i < own ? &commands[i] : &input_commands[i - own];
		if (strcmp(argv[0], c->name) == 0) {
			return argc >= c->argc && c->run(argc, argv);
		}
	}
	return strcmp(argv[0], "sync") == 0;
}

int main(void) {
	wl_list_init(&windows);
	wl_list_init(&monitors);
	wl_list_init(&list);
	display = wl_display_connect(NULL);
	if (display == NULL) {
		fail("no Wayland display");
	}
	wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
	roundtrip(); /* the globals */
	roundtrip(); /* what they send at once */
	say("ok");
	client_loop_run(&(struct client_loop){.fd = wl_display_get_fd(display),
					      .prepare = prepare,
					      .receive = receive,
					      .command = run_command,
					      .roundtrip = roundtrip});
	wl_display_disconnect(display);
	return 0;
}
