// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_TEST_WAYLAND_CLIENT_H
#define SHALE_TEST_WAYLAND_CLIENT_H

/* What wayland_client.c (windows, lock, capture) and wayland_input.c (devices) share. */
#include <stdbool.h>
#include <stdint.h>
#include <wayland-client.h>

/* The parameters of an event that this client does not use. */
#define UNUSED __attribute__((unused))

/* A toplevel, a popup or a layer surface: one of the three is not NULL. */
struct window {
	struct wl_list link;
	char name[64];
	struct wl_surface *surface;
	struct wl_surface *content;   /* a subsurface inside the shadow, or NULL */
	struct wl_subsurface *inside; /* of the content */
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	struct xdg_popup *popup;
	struct zwlr_layer_surface_v1 *layer;
	int width, height; /* of the last configure; 0: the client chooses */
	int drawn_width, drawn_height;
	int margin;	    /* of the buffer around the window */
	bool cursor;	    /* blink drew it */
	bool no_alpha, bar; /* the pixels have a color and alpha 0 */
	bool wall;
	bool dark;		       /* the surface below its content is black */
	int uneven;		       /* its shadow has so much more at the right */
	struct wl_buffer *pictures[2]; /* of play */
	int plays, rate, missed;       /* plays: the frames that are left */
	double played_at;	       /* ms */
	bool blinks;
	bool gpu, linear; /* wayland_gpu.c draws it */
	struct wl_egl_window *egl_window;
	void *egl_surface;
	bool suspended;
	bool mapped;
	bool vanishes;	 /* it hides itself when it is asked for the next size */
	bool frozen;	 /* answers no configure until it thaws */
	uint32_t serial; /* of the configure that waits */
	uint32_t answered;
	char late[8];	 /* or empty */
	int late_frames; /* until it draws its new size */
	int page_width;	 /* of the picture that it draws a part of, or 0 */
	struct wl_callback *late_frame;
	struct wp_viewport *view;
	struct wl_callback *size_frame; /* with pace: of its last size, until it is shown */
};

struct command {
	const char *name;
	int argc;
	bool (*run)(int argc, char **argv);
};

extern struct wl_display *display;
extern struct wl_compositor *compositor;
extern bool says_states; /* suspended NAME, resumed NAME */
extern bool says_sizes;	 /* size NAME WIDTH HEIGHT */

void *must(void *object);
struct window *find_window(const char *name);
/* "-" for a surface that is gone. */
const char *surface_name(struct wl_surface *surface);
void surface_draw(struct wl_surface *surface, int width, int height, int grey);

/* wayland_gpu.c */
extern struct zwp_linux_dmabuf_v1 *linux_dmabuf;
/* False: the server takes no such buffer, and the window stays as it was. */
bool gpu_start(struct window *w, bool linear);
void gpu_draw(struct window *w, struct wl_surface *surface, int width, int height);
void gpu_forget(struct window *w);

void input_global(struct wl_registry *registry, uint32_t name, const char *interface);
struct wl_seat *input_seat(void);
/* The serial of the last press, for a request that needs one. */
uint32_t input_serial(void);
/* The client destroys this surface: no more events for it. */
void input_forget(struct wl_surface *surface);
extern const struct command input_commands[];
extern const size_t input_command_count;

#endif
