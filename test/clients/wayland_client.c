// SPDX-License-Identifier: BSD-2-Clause
/* The Wayland client of the tests. client_loop.h describes how a test talks to it.
 * - open NAME [fixed|shadow]: a window with this app_id; fixed: of one size, so it floats; shadow:
 *   its buffer is 20 pixels larger on each side. Says "mapped NAME"
 * - unmap NAME: takes the window off the screen; open shows it again
 * - close NAME: destroys it, as an answer to the server too. Says "closed NAME"
 * - draw NAME: commits new content and asks for its frame callback. Says "frame NAME"
 * - blink NAME: as draw, but only the 8x16 pixels at 40,40 change, to white and back, as with the
 *   cursor of a terminal
 * - flip NAME COUNT: COUNT new contents, each waits until the one before was shown (FIFO). Says
 *   "frame NAME" for the last
 * - lock, unlock: a session lock with a surface on each screen. Says "locked"
 * - capture NAME: a capture session of any window, frame after frame. Says "captured NAME"
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "client_loop.h"
#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "fifo-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

/* The parameters of an event that this client does not use. */
#define UNUSED __attribute__((unused))

struct window {
	struct wl_list link;
	char name[64];
	struct wl_surface *surface;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	int width, height; /* of the last configure; 0: the client chooses */
	int margin;	   /* of the buffer around the window */
	bool mapped, cursor;
};

struct screen {
	struct wl_list link;
	uint32_t global;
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
	struct ext_image_copy_capture_session_v1 *session;
};

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wp_fifo_manager_v1 *fifo_manager;
static struct ext_session_lock_manager_v1 *lock_manager;
static struct ext_session_lock_v1 *lock;
static struct ext_foreign_toplevel_image_capture_source_manager_v1 *source_manager;
static struct ext_image_copy_capture_manager_v1 *capture_manager;
static struct wl_list windows, screens, list;

static void *must(void *object) {
	if (object == NULL) {
		fail("out of memory, or the server lacks a protocol");
	}
	return object;
}

/* A new buffer of one grey, with a white cursor if its place is not 0; the server keeps the memory
 * until it releases it. */
static struct wl_buffer *make_buffer(int width, int height, int cursor, uint32_t format) {
	int size = width * height * 4;
	int fd = memfd_create("shale-test", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) != 0) {
		fail("no buffer of %dx%d", width, height);
	}
	void *pixels = must(mmap(NULL, (size_t)size, PROT_WRITE, MAP_SHARED, fd, 0));
	memset(pixels, 0x80, (size_t)size);
	for (int y = cursor; cursor > 0 && y < cursor + 16; y++) {
		memset((uint32_t *)pixels + (ptrdiff_t)y * width + cursor, 0xff,
		       8 * sizeof(uint32_t));
	}
	munmap(pixels, (size_t)size);
	struct wl_shm_pool *pool = wl_shm_create_pool(must(shm), fd, size);
	struct wl_buffer *buffer =
	    wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, format);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

static void buffer_release(UNUSED void *data, struct wl_buffer *buffer) {
	wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener buffer_listener = {.release = buffer_release};

static void draw(struct wl_surface *surface, int width, int height) {
	struct wl_buffer *buffer = make_buffer(width, height, 0, WL_SHM_FORMAT_XRGB8888);
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, width, height);
	wl_surface_commit(surface);
}

/* --- windows */
static void window_draw(struct window *w, bool only_cursor) {
	/* In steps of 8, as a terminal draws in cells. The software renderer crashes in a capture
	 * of another width (docs/known-issues.md). */
	int width = w->width >= 8 ? w->width & ~7 : 200, height = w->height > 0 ? w->height : 150;
	int cursor = w->margin + 40;
	struct wl_buffer *buffer = make_buffer(width + 2 * w->margin, height + 2 * w->margin,
					       w->cursor ? cursor : 0, WL_SHM_FORMAT_XRGB8888);
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(w->surface, buffer, 0, 0);
	if (only_cursor) {
		wl_surface_damage(w->surface, cursor, cursor, 8, 16);
	} else {
		wl_surface_damage(w->surface, 0, 0, INT32_MAX, INT32_MAX);
	}
	if (w->margin > 0) {
		xdg_surface_set_window_geometry(w->xdg_surface, w->margin, w->margin, width,
						height);
	}
	wl_surface_commit(w->surface);
}

static void xdg_surface_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial) {
	struct window *w = data;
	xdg_surface_ack_configure(xdg_surface, serial);
	window_draw(w, false);
	if (!w->mapped) {
		w->mapped = true;
		say("mapped %s", w->name);
	}
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

/* wayland-scanner sets the parameters of the listeners. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void toplevel_configure(void *data, UNUSED struct xdg_toplevel *toplevel, int32_t width,
			       int32_t height, UNUSED struct wl_array *states) {
	struct window *w = data;
	w->width = width;
	w->height = height;
}

static void window_destroy(struct window *w) {
	say("closed %s", w->name);
	xdg_toplevel_destroy(w->toplevel);
	xdg_surface_destroy(w->xdg_surface);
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

static struct window *find_window(const char *name) {
	struct window *w;
	wl_list_for_each(w, &windows, link) {
		if (strcmp(w->name, name) == 0) {
			return w;
		}
	}
	return NULL;
}

static bool cmd_open(int argc, char **argv) {
	struct window *w = find_window(argv[1]);
	if (w == NULL) {
		w = must(calloc(1, sizeof(*w)));
		strncpy(w->name, argv[1], sizeof(w->name) - 1);
		w->surface = wl_compositor_create_surface(must(compositor));
		w->xdg_surface = xdg_wm_base_get_xdg_surface(must(wm_base), w->surface);
		xdg_surface_add_listener(w->xdg_surface, &xdg_surface_listener, w);
		w->toplevel = xdg_surface_get_toplevel(w->xdg_surface);
		xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
		xdg_toplevel_set_app_id(w->toplevel, w->name);
		wl_list_insert(&windows, &w->link);
	}
	if (argc > 2 && strcmp(argv[2], "shadow") == 0) {
		w->margin = 20;
	} else if (argc > 2) {
		xdg_toplevel_set_min_size(w->toplevel, 200, 150);
		xdg_toplevel_set_max_size(w->toplevel, 200, 150);
	}
	wl_surface_commit(w->surface);
	while (!w->mapped) { /* the ok means that the server has the window */
		if (wl_display_roundtrip(display) < 0) {
			return false;
		}
	}
	return true;
}

static bool cmd_unmap(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	wl_surface_attach(w->surface, NULL, 0, 0);
	wl_surface_commit(w->surface);
	w->mapped = false;
	return true;
}

static bool cmd_close(UNUSED int argc, char **argv) {
	window_destroy(must(find_window(argv[1])));
	return true;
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
	wl_callback_add_listener(wl_surface_frame(w->surface), &frame_listener,
				 must(strdup(w->name)));
	window_draw(w, blinks);
	return true;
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
	struct screen *s = data;
	ext_session_lock_surface_v1_ack_configure(lock_surface, serial);
	draw(s->surface, (int)width, (int)height);
}

static const struct ext_session_lock_surface_v1_listener lock_surface_listener = {
    .configure = lock_surface_configure,
};

static void lock_screen(struct screen *s) {
	s->surface = wl_compositor_create_surface(compositor);
	s->lock_surface = ext_session_lock_v1_get_lock_surface(lock, s->surface, s->output);
	ext_session_lock_surface_v1_add_listener(s->lock_surface, &lock_surface_listener, s);
}

static void unlock_screen(struct screen *s) {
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
	struct screen *s;
	wl_list_for_each(s, &screens, link) {
		lock_screen(s);
	}
	return true;
}

static bool cmd_unlock(UNUSED int argc, UNUSED char **argv) {
	ext_session_lock_v1_unlock_and_destroy(must(lock));
	lock = NULL;
	struct screen *s;
	wl_list_for_each(s, &screens, link) {
		unlock_screen(s);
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

static void frame_ready(void *data, struct ext_image_copy_capture_frame_v1 *frame) {
	struct capture *c = data;
	ext_image_copy_capture_frame_v1_destroy(frame);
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
	c->buffer = make_buffer(c->width, c->height, 0, c->format);
	if (first) {
		capture_next(c);
	}
}

static void session_stopped(void *data, struct ext_image_copy_capture_session_v1 *session) {
	struct capture *c = data;
	say("capture-stopped %s", c->name);
	ext_image_copy_capture_session_v1_destroy(session);
}

/* NOLINTEND(bugprone-easily-swappable-parameters) */

static const struct ext_image_copy_capture_session_v1_listener session_listener = {
    .buffer_size = session_size,
    .shm_format = session_format,
    .dmabuf_device = session_device,
    .dmabuf_format = session_modifiers,
    .done = session_done,
    .stopped = session_stopped,
};

static bool cmd_capture(UNUSED int argc, char **argv) {
	struct listed *l;
	wl_list_for_each(l, &list, link) {
		if (strcmp(l->name, argv[1]) != 0) {
			continue;
		}
		struct capture *c = must(calloc(1, sizeof(*c)));
		snprintf(c->name, sizeof(c->name), "%s", l->name);
		struct ext_image_capture_source_v1 *source =
		    ext_foreign_toplevel_image_capture_source_manager_v1_create_source(
			must(source_manager), l->handle);
		c->session = ext_image_copy_capture_manager_v1_create_session(must(capture_manager),
									      source, 0);
		ext_image_copy_capture_session_v1_add_listener(c->session, &session_listener, c);
		ext_image_capture_source_v1_destroy(source);
		return true;
	}
	return false;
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
			    const char *interface, UNUSED uint32_t version) {
	const struct {
		const struct wl_interface *interface;
		uint32_t version;
		void **object;
	} globals[] = {
	    {&wl_compositor_interface, 4, (void **)&compositor},
	    {&wl_shm_interface, 1, (void **)&shm},
	    {&xdg_wm_base_interface, 1, (void **)&wm_base},
	    {&ext_session_lock_manager_v1_interface, 1, (void **)&lock_manager},
	    {&wp_fifo_manager_v1_interface, 1, (void **)&fifo_manager},
	    {&ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1,
	     (void **)&source_manager},
	    {&ext_image_copy_capture_manager_v1_interface, 1, (void **)&capture_manager},
	};
	for (size_t i = 0; i < sizeof(globals) / sizeof(globals[0]); i++) {
		if (strcmp(interface, globals[i].interface->name) == 0) {
			*globals[i].object = wl_registry_bind(registry, name, globals[i].interface,
							      globals[i].version);
		}
	}
	if (wm_base != NULL && strcmp(interface, xdg_wm_base_interface.name) == 0) {
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, ext_foreign_toplevel_list_v1_interface.name) == 0) {
		ext_foreign_toplevel_list_v1_add_listener(
		    wl_registry_bind(registry, name, &ext_foreign_toplevel_list_v1_interface, 1),
		    &list_listener, NULL);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		struct screen *s = must(calloc(1, sizeof(*s)));
		s->global = name;
		s->output = wl_registry_bind(registry, name, &wl_output_interface, 1);
		wl_list_insert(&screens, &s->link);
		if (lock != NULL) {
			lock_screen(s);
		}
	}
}

static void registry_global_remove(UNUSED void *data, UNUSED struct wl_registry *registry,
				   uint32_t name) {
	struct screen *s, *tmp;
	wl_list_for_each_safe(s, tmp, &screens, link) {
		if (s->global == name) {
			unlock_screen(s);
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

static void receive(void) { check(wl_display_dispatch(display)); }

static void roundtrip(void) { check(wl_display_roundtrip(display)); }

static bool run_command(int argc, char **argv) {
	static const struct {
		const char *name;
		int argc;
		bool (*run)(int argc, char **argv);
	} commands[] = {
	    {"open", 2, cmd_open},	 {"unmap", 2, cmd_unmap}, {"close", 2, cmd_close},
	    {"draw", 2, cmd_draw},	 {"lock", 1, cmd_lock},	  {"unlock", 1, cmd_unlock},
	    {"capture", 2, cmd_capture}, {"list", 1, cmd_list},	  {"flip", 3, cmd_flip},
	    {"blink", 2, cmd_draw},
	};
	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
		if (strcmp(argv[0], commands[i].name) == 0) {
			return argc >= commands[i].argc && commands[i].run(argc, argv);
		}
	}
	return strcmp(argv[0], "sync") == 0;
}

int main(void) {
	wl_list_init(&windows);
	wl_list_init(&screens);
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
