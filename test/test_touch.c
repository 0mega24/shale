#define _GNU_SOURCE
/* Actual client/server wire test of touch routing: real touch for a client
 * that bound wl_touch, tap/drag pointer fallback for one that did not,
 * cancellation, session-lock cancel and output association. The tablet
 * pointer fallback shares the pointer-only client. */
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_tablet_tool.h>
#include <wlr/interfaces/wlr_touch.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_tablet_v2.h>
#include "shale.h"

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);   \
			return 1;                                                                  \
		}                                                                                  \
	} while (0)

/* One connection of the child: its globals and the events it saw. */
struct conn {
	struct wl_display *display;
	struct wl_compositor *compositor;
	struct wl_seat *seat;
	char trace[1024];
};

static void note(struct conn *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void note(struct conn *c, const char *fmt, ...) {
	size_t len = strlen(c->trace);
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(c->trace + len, sizeof(c->trace) - len, fmt, ap);
	va_end(ap);
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void touch_down(void *d, struct wl_touch *t, uint32_t serial, uint32_t time,
		       struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y) {
	(void)t, (void)serial, (void)time, (void)s;
	note(d, "d%d@%d,%d ", id, wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void touch_up(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, int32_t id) {
	(void)t, (void)serial, (void)time;
	note(d, "u%d ", id);
}
static void touch_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x,
			 wl_fixed_t y) {
	(void)t, (void)time;
	note(d, "m%d@%d,%d ", id, wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void touch_frame(void *d, struct wl_touch *t) {
	(void)t;
	note(d, "f ");
}
static void touch_cancel(void *d, struct wl_touch *t) {
	(void)t;
	note(d, "c ");
}
static const struct wl_touch_listener touch_listener = {.down = touch_down,
							.up = touch_up,
							.motion = touch_motion,
							.frame = touch_frame,
							.cancel = touch_cancel};
static void ptr_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s,
		      wl_fixed_t x, wl_fixed_t y) {
	(void)p, (void)serial, (void)s;
	note(d, "e@%d,%d ", wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
	(void)p, (void)serial, (void)s;
	note(d, "l ");
}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
	(void)p, (void)time;
	note(d, "m@%d,%d ", wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void ptr_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time,
		       uint32_t button, uint32_t state) {
	(void)p, (void)serial, (void)time;
	note(d, "b%x:%u ", button, state);
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t v) {
	(void)d, (void)p, (void)time, (void)axis, (void)v;
}
static void ptr_frame(void *d, struct wl_pointer *p) { (void)d, (void)p; }
static void ptr_axis_source(void *d, struct wl_pointer *p, uint32_t source) {
	(void)d, (void)p, (void)source;
}
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis) {
	(void)d, (void)p, (void)time, (void)axis;
}
static void ptr_axis_discrete(void *d, struct wl_pointer *p, uint32_t axis, int32_t v) {
	(void)d, (void)p, (void)axis, (void)v;
}
static const struct wl_pointer_listener pointer_listener = {.enter = ptr_enter,
							    .leave = ptr_leave,
							    .motion = ptr_motion,
							    .button = ptr_button,
							    .axis = ptr_axis,
							    .frame = ptr_frame,
							    .axis_source = ptr_axis_source,
							    .axis_stop = ptr_axis_stop,
							    .axis_discrete = ptr_axis_discrete};
static void global(void *data, struct wl_registry *registry, uint32_t id, const char *name,
		   uint32_t version) {
	(void)version;
	struct conn *c = data;
	if (!strcmp(name, "wl_compositor")) {
		c->compositor = wl_registry_bind(registry, id, &wl_compositor_interface, 1);
	} else if (!strcmp(name, "wl_seat")) {
		c->seat = wl_registry_bind(registry, id, &wl_seat_interface, 5);
	}
}
static void remove_global(void *d, struct wl_registry *r, uint32_t id) {
	(void)d, (void)r, (void)id;
}
static const struct wl_registry_listener registry_listener = {.global = global,
							      .global_remove = remove_global};

/* Bind the globals and create one surface; wants_touch picks wl_touch
 * over wl_pointer so shale routes real touch or the pointer fallback. */
static bool conn_open(struct conn *c, int fd, bool wants_touch) {
	c->display = wl_display_connect_to_fd(fd);
	if (!c->display) {
		return false;
	}
	wl_registry_add_listener(wl_display_get_registry(c->display), &registry_listener, c);
	if (wl_display_roundtrip(c->display) < 0 || !c->compositor || !c->seat) {
		return false;
	}
	wl_compositor_create_surface(c->compositor);
	if (wants_touch) {
		wl_touch_add_listener(wl_seat_get_touch(c->seat), &touch_listener, c);
	} else {
		wl_pointer_add_listener(wl_seat_get_pointer(c->seat), &pointer_listener, c);
	}
	return wl_display_roundtrip(c->display) >= 0;
}

/* Surface-local coordinates: A spans layout x 0..50, B spans 50..100. */
static const char *const expect_a = "d1@25,50 d2@10,20 m1@30,50 f u1 c d6@25,50 c d9@25,50 ";

static const char *const expect_b =
    /* tap: hover on down, press+release on up, then leave */
    "e@25,50 b110:1 b110:0 l "
    /* drag: below threshold only moves, crossing it presses; cancel releases */
    "e@10,50 m@11,50 m@30,50 b110:1 b110:0 l "
    /* tablet: tip and stylus button map to left/right; proximity-out releases both */
    "e@25,50 b110:1 b111:1 b110:0 b111:0 ";

struct child_fds {
	int a;
	int b;
	int ready;
	int go;
};

static int child(struct child_fds fds) {
	static struct conn a, b;
	if (!conn_open(&a, fds.a, true) || !conn_open(&b, fds.b, false) ||
	    write(fds.ready, "r", 1) != 1) {
		return 2;
	}
	char ch;
	if (read(fds.go, &ch, 1) != 1 || wl_display_roundtrip(a.display) < 0 ||
	    wl_display_roundtrip(b.display) < 0) {
		return 3;
	}
	int rc = 0;
	if (strcmp(a.trace, expect_a) != 0) {
		fprintf(stderr, "touch client\n got: %s\nwant: %s\n", a.trace, expect_a);
		rc = 4;
	}
	if (strcmp(b.trace, expect_b) != 0) {
		fprintf(stderr, "pointer client\n got: %s\nwant: %s\n", b.trace, expect_b);
		rc = 5;
	}
	wl_display_disconnect(a.display);
	wl_display_disconnect(b.display);
	return rc;
}

static struct wlr_surface *surfaces[2];
static unsigned surface_count;
static void new_surface(struct wl_listener *listener, void *data) {
	(void)listener;
	if (surface_count < 2) {
		surfaces[surface_count++] = data;
	}
}

/* A client surface without a buffer has no size; give it a 50x100 input
 * area at x in the scene so hit testing finds it. */
static void place(struct shale_server *server, struct wlr_surface *surface, int x) {
	struct wlr_scene_tree *tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_set_position(&tree->node, x, 0);
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_create(tree, surface);
	surface->current.width = 50;
	surface->current.height = 100;
	pixman_region32_union_rect(&surface->input_region, &surface->input_region, 0, 0, 50, 100);
	wlr_scene_buffer_set_dest_size(scene_surface->buffer, 50, 100);
}

static void down(struct shale_server *s, struct wlr_touch *t, int32_t id, double x, double y) {
	struct wlr_touch_down_event e = {.touch = t, .touch_id = id, .x = x, .y = y};
	wl_signal_emit_mutable(&s->cursor->events.touch_down, &e);
}
static void motion(struct shale_server *s, struct wlr_touch *t, int32_t id, double x, double y) {
	struct wlr_touch_motion_event e = {.touch = t, .touch_id = id, .x = x, .y = y};
	wl_signal_emit_mutable(&s->cursor->events.touch_motion, &e);
}
static void up(struct shale_server *s, struct wlr_touch *t, int32_t id) {
	struct wlr_touch_up_event e = {.touch = t, .touch_id = id};
	wl_signal_emit_mutable(&s->cursor->events.touch_up, &e);
}
static void cancel(struct shale_server *s, struct wlr_touch *t, int32_t id) {
	struct wlr_touch_cancel_event e = {.touch = t, .touch_id = id};
	wl_signal_emit_mutable(&s->cursor->events.touch_cancel, &e);
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	server.backend = wlr_headless_backend_create(loop);
	server.seat = wlr_seat_create(server.wl_display, "touch-unit");
	wlr_seat_set_capabilities(server.seat,
				  WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_TOUCH);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.scene = wlr_scene_create();
	server.output_layout = wlr_output_layout_create(server.wl_display);
	server.cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server.cursor, server.output_layout);
	server.idle.current_stage = -1;
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	shale_touch_init(&server);
	server.tablet_manager = wlr_tablet_v2_create(server.wl_display);
	shale_tablet_init(&server);

	struct wlr_output *wlr_output = wlr_headless_add_output(server.backend, 100, 100);
	CHECK(wlr_output != NULL);
	wlr_output->enabled = true;
	/* The cursor sets an image on each output in its layout. */
	struct wlr_renderer *renderer = wlr_pixman_renderer_create();
	struct wlr_allocator *allocator = wlr_allocator_autocreate(server.backend, renderer);
	CHECK(wlr_output_init_render(wlr_output, allocator, renderer));
	wlr_output_layout_add(server.output_layout, wlr_output, 0, 0);
	struct shale_output output = {.server = &server, .wlr_output = wlr_output};
	/* Empty rectangle: monitor focus policy is not under test here. */
	struct shale_monitor monitor = {.server = &server, .output = &output};
	server.mon_head = &monitor;

	const struct wlr_touch_impl impl = {.name = "touch-unit"};
	struct wlr_touch touch;
	wlr_touch_init(&touch, &impl, "touch-unit");
	shale_touch_new_input(&server, &touch.base);
	CHECK(server.touch_device_count == 1);
	struct wlr_touch elsewhere;
	wlr_touch_init(&elsewhere, &impl, "elsewhere");
	const struct wlr_tablet_impl tablet_impl = {.name = "touch-unit"};
	struct wlr_tablet tablet;
	wlr_tablet_init(&tablet, &tablet_impl, "tablet");
	shale_tablet_new_input(&server, &tablet.base);
	struct wlr_tablet_tool pen = {.type = WLR_TABLET_TOOL_TYPE_PEN};
	wl_signal_init(&pen.events.destroy);

	struct wl_listener surface_listener = {.notify = new_surface};
	wl_signal_add(&server.compositor->events.new_surface, &surface_listener);
	int sock_a[2], sock_b[2], ready[2], go[2];
	CHECK(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sock_a) &&
	      !socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sock_b) &&
	      !pipe2(ready, O_CLOEXEC) && !pipe2(go, O_CLOEXEC));
	pid_t pid = fork();
	CHECK(pid >= 0);
	if (pid == 0) {
		/* Close the parent ends, so a failed parent CHECK gives the child EOF. */
		close(sock_a[0]);
		close(sock_b[0]);
		close(ready[0]);
		close(go[1]);
		_exit(child((struct child_fds){sock_a[1], sock_b[1], ready[1], go[0]}));
	}
	close(sock_a[1]);
	close(sock_b[1]);
	close(ready[1]);
	close(go[0]);
	CHECK(wl_client_create(server.wl_display, sock_a[0]) != NULL);
	CHECK(wl_client_create(server.wl_display, sock_b[0]) != NULL);
	struct pollfd pollfd = {.fd = ready[0], .events = POLLIN};
	for (unsigned i = 0; i < 500 && poll(&pollfd, 1, 0) == 0; i++) {
		wl_event_loop_dispatch(loop, 10);
		wl_display_flush_clients(server.wl_display);
	}
	char ch;
	if (surface_count != 2 || poll(&pollfd, 1, 0) != 1 || read(ready[0], &ch, 1) != 1) {
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		fprintf(stderr, "client setup failed\n");
		return 1;
	}
	place(&server, surfaces[0], 0);
	place(&server, surfaces[1], 50);

	/* Touch client: two contacts keep their ids; cancel ends the rest. */
	down(&server, &touch, 1, 0.25, 0.5);
	down(&server, &touch, 2, 0.10, 0.2);
	motion(&server, &touch, 1, 0.30, 0.5);
	wl_signal_emit_mutable(&server.cursor->events.touch_frame, NULL);
	up(&server, &touch, 1);
	cancel(&server, &touch, 2);
	CHECK(wl_list_empty(&server.touch_points));

	/* Pointer client, tap: the press waits for touch-up. */
	down(&server, &touch, 3, 0.75, 0.5);
	up(&server, &touch, 3);
	/* Drag: a second finger is ignored while the first emulates the pointer. */
	down(&server, &touch, 4, 0.60, 0.5);
	down(&server, &touch, 5, 0.90, 0.5);
	motion(&server, &touch, 4, 0.61, 0.5);
	motion(&server, &touch, 5, 0.95, 0.5);
	motion(&server, &touch, 4, 0.80, 0.5);
	cancel(&server, &touch, 4);
	up(&server, &touch, 5);
	CHECK(wl_list_empty(&server.touch_points));

	/* Tablet on the pointer-only client: held buttons must not stick. */
	struct wlr_tablet_tool_proximity_event near = {.tablet = &tablet,
						       .tool = &pen,
						       .x = 0.75,
						       .y = 0.5,
						       .state = WLR_TABLET_TOOL_PROXIMITY_IN};
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	struct wlr_tablet_tool_tip_event tip = {.tablet = &tablet,
						.tool = &pen,
						.x = 0.75,
						.y = 0.5,
						.state = WLR_TABLET_TOOL_TIP_DOWN};
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
	struct wlr_tablet_tool_button_event button = {
	    .tablet = &tablet, .tool = &pen, .button = BTN_STYLUS, .state = WLR_BUTTON_PRESSED};
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_button, &button);
	near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);

	/* Off-surface and unknown-output contacts send nothing. */
	down(&server, &touch, 7, 0.5, 1.5);
	motion(&server, &touch, 7, 0.25, 0.5);
	up(&server, &touch, 7);
	elsewhere.output_name = strdup("DP-9");
	down(&server, &elsewhere, 8, 0.25, 0.5);
	wlr_touch_finish(&elsewhere);
	CHECK(wl_list_empty(&server.touch_points));

	/* Session lock cancels a live real contact. */
	down(&server, &touch, 6, 0.25, 0.5);
	CHECK(wl_list_length(&server.touch_points) == 1);
	shale_touch_cancel_all(&server);
	CHECK(wl_list_empty(&server.touch_points));

	/* A contact whose surface dies is freed with it. */
	down(&server, &touch, 9, 0.25, 0.5);
	CHECK(wl_list_length(&server.touch_points) == 1);
	wl_display_flush_clients(server.wl_display);
	CHECK(write(go[1], "g", 1) == 1);

	int status = 0;
	bool exited = false;
	for (unsigned i = 0; i < 500 && !exited; i++) {
		exited = waitpid(pid, &status, WNOHANG) == pid;
		wl_event_loop_dispatch(loop, 10);
		wl_display_flush_clients(server.wl_display);
	}
	if (!exited) {
		kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
	}
	wl_display_destroy_clients(server.wl_display);
	CHECK(wl_list_empty(&server.touch_points));
	wlr_touch_finish(&touch);
	CHECK(server.touch_device_count == 0);
	wl_signal_emit_mutable(&pen.events.destroy, &pen);
	wlr_tablet_finish(&tablet);
	shale_tablet_finish(&server);
	shale_touch_finish(&server);
	wl_list_remove(&surface_listener.link);
	wlr_cursor_destroy(server.cursor);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wl_display_destroy(server.wl_display);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(renderer);
	CHECK(exited && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	puts("touch: ids, multitouch, pointer tap/drag fallback, cancel, lock cancel; "
	     "tablet pointer fallback releases held buttons PASS");
	return 0;
}
