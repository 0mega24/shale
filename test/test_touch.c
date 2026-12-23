// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
/* Actual client/server wire test of touch routing: real touch for a client
 * that bound wl_touch, tap/drag pointer fallback for one that did not,
 * cancellation, session-lock cancel and output association. The tablet
 * pointer fallback shares the pointer-only client; the touch client also
 * takes tablet-v2. */
#include <linux/input-event-codes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_tablet_tool.h>
#include <wlr/interfaces/wlr_touch.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_tablet_v2.h>
#include "shale.h"
#include "client_harness.h"
#include "tablet-v2-client-protocol.h"

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);   \
			return 1;                                                                  \
		}                                                                                  \
	} while (0)

/* One connection of the child: its globals and the events it saw. */
struct conn {
	struct harness_conn base;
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
/* Bind the globals and create one surface; wants_touch picks wl_touch
 * over wl_pointer so shale routes real touch or the pointer fallback. */
static bool conn_open(struct conn *c, int fd, bool wants_touch) {
	c->base.seat_version = 5;
	if (!harness_conn_open(&c->base, fd)) {
		return false;
	}
	if (wants_touch) {
		wl_touch_add_listener(wl_seat_get_touch(c->base.seat), &touch_listener, c);
		zwp_tablet_manager_v2_get_tablet_seat(c->base.extra, c->base.seat);
	} else {
		wl_pointer_add_listener(wl_seat_get_pointer(c->base.seat), &pointer_listener, c);
	}
	return wl_display_roundtrip(c->base.display) >= 0;
}

/* Surface-local coordinates: A spans layout x 0..50, B spans 50..100. */
static const char *const expect_a =
    "d1@25,50 d2@10,20 m1@30,50 f u1 c "
    "d60@25,50 m60@30,50 c d60@25,50 m60@30,50 c "
    "d60@25,50 m60@30,50 m60@40,50 u60 "
    "d70@25,50 c d70@25,50 c d70@25,50 c d70@25,50 u70 " /* a touch drag */
    "d70@25,50 u70 "					 /* a drag beside a move by the mouse */
    "d70@25,50 d71@30,50 u70 u71 "			 /* a late request for a drag */
    "d50@3,48 u50 "					 /* beside the picture */
    "d40@25,50 c d40@25,50 c "				 /* the output of the panel */
    "d6@25,50 c d9@25,50 u9 ";

static const char *const expect_b =
    /* tap: hover on down, press+release on up, then leave */
    "e@25,50 b110:1 b110:0 l "
    /* drag: below threshold only moves, crossing it presses; cancel releases */
    "e@10,50 m@11,50 m@30,50 b110:1 b110:0 l "
    /* tablet: tip and stylus button map to left/right; proximity-out releases both */
    "e@25,50 b110:1 b111:1 b110:0 b110:1 b110:0 b111:0 "
    /* the window moves in a press: its new place comes after the release (pen tip, pen
     * button, pen out, touch up, touch cancel, touch cancel all) */
    "b110:1 b110:0 m@35,50 "
    "b111:1 b111:0 m@25,50 "
    "b110:1 b111:1 b110:0 b111:0 m@35,50 "
    "m@45,50 b110:1 b110:0 l e@35,50 "
    "m@25,50 m@35,50 b110:1 b110:0 l e@45,50 "
    "m@35,50 m@45,50 b110:1 b110:0 l e@35,50 "
    /* a window move ends with the last press: touch, the pen out, the pen tip up */
    "m@25,50 b110:1 m@35,50 b110:0 l e@40,50 m@25,50 b110:1 m@35,50 l "
    "e@40,50 m@25,50 b110:1 m@35,50 l "
    /* a pen press keeps the pointer over the touch client, and the pen comes back */
    "e@25,50 b110:1 m@-25,50 b110:0 l e@25,50 "
    /* the touch client moves its window by finger: the pointer goes; then a pen press here */
    "l e@25,50 b110:1 b110:0 "
    /* a move in a touch drag: the pointer goes; then taps of the finger and the pen beside the
     * picture */
    "l e@3,48 b110:1 b110:0 l e@3,48 b110:1 b110:0 m@25,50 "
    /* the pointer follows the monitor focus away */
    "l ";

static int child(struct harness_fds fds) {
	static struct conn a = {
	    .base = {.extra_interface = &zwp_tablet_manager_v2_interface, .extra_version = 1}};
	static struct conn b;
	if (!conn_open(&a, fds.displays[0], true) || !conn_open(&b, fds.displays[1], false) ||
	    write(fds.ready, "r", 1) != 1) {
		return 2;
	}
	char ch;
	if (read(fds.go, &ch, 1) != 1 || wl_display_roundtrip(a.base.display) < 0 ||
	    wl_display_roundtrip(b.base.display) < 0) {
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
	wl_display_disconnect(a.base.display);
	wl_display_disconnect(b.base.display);
	return rc;
}

/* A client surface without a buffer has no size; give it a 50x100 input
 * area at x in the scene so hit testing finds it. */
static struct wlr_scene_node *place(struct shale_server *server, struct wlr_surface *surface,
				    int x) {
	struct wlr_scene_tree *tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_set_position(&tree->node, x, 0);
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_create(tree, surface);
	surface->current.width = 50;
	surface->current.height = 100;
	surface->mapped = true;
	pixman_region32_union_rect(&surface->input_region, &surface->input_region, 0, 0, 50, 100);
	wlr_scene_buffer_set_dest_size(scene_surface->buffer, 50, 100);
	return &tree->node;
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

/* Whether a monitor focus change moves the pointer now. */
static bool pointer_follows(struct shale_server *s) {
	struct wl_event_loop *loop = wl_display_get_event_loop(s->wl_display);
	wl_event_loop_dispatch(loop, 0); /* the press before this one marked its own step */
	double x = s->cursor->x, y = s->cursor->y;
	wlr_cursor_warp_closest(s->cursor, NULL, 90, 90);
	s->pointer_follow_monitor_id = 0;
	shale_pointer_follow(s, false);
	wl_event_loop_dispatch(loop, 0);
	if (s->cursor->x < 90) {
		return true;
	}
	wlr_cursor_warp_closest(s->cursor, NULL, x, y);
	return false;
}

/* The ends of an emulated press. */
enum press_end {
	PEN_TIP,
	PEN_BUTTON,
	PEN_OUT,
	TOUCH_UP,
	TOUCH_CANCEL,
	TOUCH_CANCEL_ALL,
	PRESS_ENDS
};
static const char *const press_end_names[PRESS_ENDS] = {
    "pen tip", "pen button", "pen out", "touch up", "touch cancel", "touch cancel all"};

/* Move the window under a held press; the pointer lookup waits. */
static bool move_waits(struct shale_server *s, struct wlr_scene_node *node, int x) {
	double sx = s->seat->pointer_state.sx;
	wlr_scene_node_set_position(node, x, 0);
	shale_pointer_rebase(s);
	wl_event_loop_dispatch(wl_display_get_event_loop(s->wl_display), 0);
	return s->seat->pointer_state.sx == sx;
}
/* Whether the pointer has its place on the moved window after the release. */
static bool looked_again(struct shale_server *s, struct wlr_scene_node *node) {
	wl_event_loop_dispatch(wl_display_get_event_loop(s->wl_display), 0);
	return s->seat->pointer_state.button_count == 0 &&
	       s->seat->pointer_state.focused_surface != NULL &&
	       s->seat->pointer_state.sx == s->cursor->x - node->x;
}

static void grab_enter(struct wlr_seat_pointer_grab *grab, struct wlr_surface *surface, double sx,
		       double sy) {
	(void)grab, (void)surface, (void)sx, (void)sy;
}

static void source_send(struct wlr_data_source *source, const char *type, int fd) {
	(void)source, (void)type;
	close(fd);
}
static void source_destroy(struct wlr_data_source *source) { source->impl = NULL; }

int main(void) {
	struct shale_server server = {0};
	shale_config_init(&server);
	shale_config_set(&server, "pointer_follows_monitor", "true");
	server.wl_display = wl_display_create();
	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	server.backend = wlr_headless_backend_create(loop);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	server.output_layout = wlr_output_layout_create(server.wl_display);
	server.tablet_manager = wlr_tablet_v2_create(server.wl_display);
	server.xdg_shell = wlr_xdg_shell_create(server.wl_display, 1);
	shale_seat_init(&server);
	CHECK(shale_dnd_init(&server));
	wlr_seat_set_capabilities(server.seat,
				  WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_TOUCH);
	server.idle.current_stage = -1;
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	wl_list_init(&server.keyboards);
	shale_bindings_init(&server);
	shale_easymotion_init(&server);
	shale_overview_init(&server);
	struct wlr_session_lock_manager_v1 lock_manager;
	wl_signal_init(&lock_manager.events.new_lock);
	server.session_lock_manager = &lock_manager;
	shale_session_lock_init(&server);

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
	struct shale_monitor monitor = {.server = &server, .id = 1, .output = &output};
	server.mon_head = server.mon = &monitor;
	wl_list_insert(&server.outputs,
		       &output.link); /* not presented, so no lock is acknowledged */

	const struct wlr_touch_impl impl = {.name = "touch-unit"};
	struct wlr_touch touch;
	wlr_touch_init(&touch, &impl, "touch-unit");
	shale_touch_new_input(&server, &touch.base);
	struct wlr_touch elsewhere;
	wlr_touch_init(&elsewhere, &impl, "elsewhere");
	const struct wlr_tablet_impl tablet_impl = {.name = "touch-unit"};
	struct wlr_tablet tablet;
	wlr_tablet_init(&tablet, &tablet_impl, "tablet");
	shale_tablet_new_input(&server, &tablet.base);
	struct wlr_tablet_tool pen = {.type = WLR_TABLET_TOOL_TYPE_PEN};
	wl_signal_init(&pen.events.destroy);

	struct client_harness h;
	CHECK(harness_start(&h, &server, 2, child));
	if (!harness_wait_ready(&h, server.wl_display) || h.surface_count != 2) {
		fprintf(stderr, "client setup failed\n");
		return 1;
	}
	struct wlr_scene_node *node_a = place(&server, h.surfaces[0], 0);
	struct wlr_scene_node *node_b = place(&server, h.surfaces[1], 50);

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
	CHECK(!pointer_follows(&server));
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
	CHECK(!pointer_follows(&server));
	struct wlr_tablet_tool_button_event button = {
	    .tablet = &tablet, .tool = &pen, .button = BTN_STYLUS, .state = WLR_BUTTON_PRESSED};
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_button, &button);
	/* The barrel button alone also holds the pointer. */
	tip.state = WLR_TABLET_TOOL_TIP_UP;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
	CHECK(!pointer_follows(&server));
	tip.state = WLR_TABLET_TOOL_TIP_DOWN;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
	near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);

	/* A window that moves in a press: the lookup waits for each kind of release. */
	int lost = 0;
	for (int end = 0; end < PRESS_ENDS; end++) {
		if (end <= PEN_OUT) {
			near.state = WLR_TABLET_TOOL_PROXIMITY_IN;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
			tip.state = WLR_TABLET_TOOL_TIP_DOWN;
			button.state = WLR_BUTTON_PRESSED;
		} else {
			down(&server, &touch, 20 + end, 0.75, 0.5);
			motion(&server, &touch, 20 + end, 0.85, 0.5);
		}
		if (end == PEN_TIP || end == PEN_OUT) {
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
		}
		if (end == PEN_BUTTON || end == PEN_OUT) {
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_button, &button);
		}
		bool waits = move_waits(&server, node_b, end % 2 ? 50 : 40);
		tip.state = WLR_TABLET_TOOL_TIP_UP;
		button.state = WLR_BUTTON_RELEASED;
		near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
		switch ((enum press_end)end) {
		case PEN_TIP:
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
			break;
		case PEN_BUTTON:
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_button, &button);
			break;
		case PEN_OUT:
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
			break;
		case TOUCH_UP:
			up(&server, &touch, 20 + end);
			break;
		case TOUCH_CANCEL:
			cancel(&server, &touch, 20 + end);
			break;
		default:
			shale_touch_cancel_all(&server);
		}
		bool looked = looked_again(&server, node_b);
		if (!waits || !looked) {
			fprintf(stderr, "%s: waits %d, looked again %d, buttons held %zu\n",
				press_end_names[end], waits, looked,
				server.seat->pointer_state.button_count);
			lost++;
		}
	}
	CHECK(lost == 0);

	/* A window move that a client starts follows the pen and the finger, and ends with the last
	 * press of them. */
	struct shale_node moved_node = {.state = NODE_FLOATING};
	struct shale_toplevel moved = {.server = &server,
				       .node = &moved_node,
				       .scene_tree = wlr_scene_tree_create(&server.scene->tree)};
	struct wlr_tablet_tool_axis_event axis = {.tablet = &tablet,
						  .tool = &pen,
						  .updated_axes = WLR_TABLET_TOOL_AXIS_X |
								  WLR_TABLET_TOOL_AXIS_Y,
						  .y = 0.5};
	static const enum press_end last_presses[] = {TOUCH_UP, PEN_OUT, PEN_TIP};
	for (int i = 0; i < 3; i++) {
		enum press_end last = last_presses[i];
		near.state = WLR_TABLET_TOOL_PROXIMITY_IN;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
		tip.state = WLR_TABLET_TOOL_TIP_DOWN;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
		down(&server, &touch, 30, 0.75, 0.5);
		motion(&server, &touch, 30, 0.85, 0.5);
		server.grabbed_toplevel = &moved;
		server.cursor_mode = SHALE_CURSOR_MOVE;
		moved_node.rectangle = (struct wlr_box){20, 0, 50, 100};
		server.grab_x = server.cursor->x - 20;
		axis.x = 0.80;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_axis, &axis);
		int with_pen = moved_node.rectangle.x;
		motion(&server, &touch, 30, 0.90, 0.5);
		if (with_pen != 15 || moved_node.rectangle.x != 25) {
			fprintf(
			    stderr,
			    "a window move: x %d after the pen, not 15; %d after touch, not 25\n",
			    with_pen, moved_node.rectangle.x);
			lost++;
		}
		near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
		for (int n = 0; n < 2; n++) {
			CHECK(server.cursor_mode == SHALE_CURSOR_MOVE);
			if ((n == 1) != (last != TOUCH_UP)) {
				up(&server, &touch, 30);
			} else if (last == PEN_TIP) {
				tip.state = WLR_TABLET_TOOL_TIP_UP;
				wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip,
						       &tip);
			} else {
				wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity,
						       &near);
			}
		}
		if (server.cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
			fprintf(stderr, "%s: the window move goes on\n", press_end_names[last]);
			lost++;
		}
		server.cursor_mode = SHALE_CURSOR_PASSTHROUGH;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
		server.grabbed_toplevel = NULL;
		wl_event_loop_dispatch(loop, 0);
	}

	/* A pen press that goes onto a window with tablet support ends with the tip. */
	near.state = WLR_TABLET_TOOL_PROXIMITY_IN;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	tip.state = WLR_TABLET_TOOL_TIP_DOWN;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
	axis.x = 0.25;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_axis, &axis);
	tip.state = WLR_TABLET_TOOL_TIP_UP;
	tip.x = 0.25;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
	if (shale_input_press_held(&server)) {
		fprintf(stderr, "pen tip up on the other window: the press is still held\n");
		lost++;
	}
	wl_event_loop_dispatch(loop, 0); /* the other window gets the pointer after the release */
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	CHECK(lost == 0);

	/* A client that has touch and tablet-v2 asks for the move with the serial of its own press.
	 */
	struct wlr_xdg_surface own_base = {.surface = h.surfaces[0]};
	struct wlr_xdg_toplevel own_xdg = {.base = &own_base};
	struct wlr_seat_client *own_client = wlr_seat_client_for_wl_client(
	    server.seat, wl_resource_get_client(h.surfaces[0]->resource));
	static const struct {
		const char *name;
		bool pen, held, escape; /* held: another press is there */
	} asks[] = {{.name = "finger, escape", .escape = true},
		    {.name = "finger"},
		    {.name = "pen", .pen = true},
		    {.name = "finger, pen held", .held = true}};
	tip.y = near.y = axis.y = 0.5;
	for (size_t i = 0; i < sizeof(asks) / sizeof(asks[0]); i++) {
		bool pen_down = asks[i].pen || asks[i].held;
		tip.x = near.x = asks[i].pen ? 0.25 : 0.75;
		if (pen_down) {
			near.state = WLR_TABLET_TOOL_PROXIMITY_IN;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
			tip.state = WLR_TABLET_TOOL_TIP_DOWN;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
		}
		if (asks[i].pen) {
			axis.x = 0.30;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_axis, &axis);
		} else {
			down(&server, &touch, 60, 0.25, 0.5);
			motion(&server, &touch, 60, 0.30, 0.5);
		}
		struct shale_tablet_tool *tool = pen.data;
		uint32_t serial =
		    asks[i].pen ? tool->tool_v2->down_serial : server.seat->touch_state.grab_serial;
		moved_node.rectangle = (struct wlr_box){0, 0, 50, 100};
		moved.xdg_toplevel = &own_xdg;
		shale_client_interactive(SHALE_CURSOR_MOVE, &moved, 0, own_client, serial + 1);
		CHECK(server.cursor_mode == SHALE_CURSOR_PASSTHROUGH);
		shale_client_interactive(SHALE_CURSOR_MOVE, &moved, 0, own_client, serial);
		moved.xdg_toplevel = NULL; /* its size is not under test */
		if (asks[i].pen) {
			axis.x = tip.x = 0.40;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_axis, &axis);
		} else {
			motion(&server, &touch, 60, 0.40, 0.5);
		}
		int x = moved_node.rectangle.x, want = asks[i].held ? 0 : 10;
		if (asks[i].escape) {
			/* Escape ends the move; no other client gets the rest of the contact. */
			shale_reset_cursor_mode(&server);
			motion(&server, &touch, 60, 0.45, 0.5);
		}
		if (!asks[i].pen) {
			up(&server, &touch, 60);
		}
		if (pen_down) {
			tip.state = WLR_TABLET_TOOL_TIP_UP;
			wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
			near.state = WLR_TABLET_TOOL_PROXIMITY_OUT;
		}
		if (x != want || server.cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
			fprintf(stderr, "%s: the window that its client moves is at %d, not %d%s\n",
				asks[i].name, x, want,
				server.cursor_mode != SHALE_CURSOR_PASSTHROUGH ? ", and moves on"
									       : "");
			lost++;
		}
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	}
	CHECK(lost == 0);

	/* A touch drag ends when its client loses the finger that holds it. A drag inside one
	 * client has no source. */
	static const char *const losses[] = {
	    "the finger is cancelled", "another finger of the client is cancelled",
	    "the client moves its window with the same press", "the finger goes up, no source"};
	const struct wlr_data_source_impl source_impl = {.send = source_send,
							 .destroy = source_destroy};
	for (int i = 0; i < 4; i++) {
		down(&server, &touch, 70, 0.25, 0.5);
		uint32_t serial = server.seat->touch_state.grab_serial;
		struct wlr_data_source source;
		wlr_data_source_init(&source, &source_impl);
		struct wlr_drag *drag = wlr_drag_create(own_client, i < 3 ? &source : NULL, NULL);
		CHECK(drag != NULL);
		wlr_seat_start_touch_drag(server.seat, drag, serial,
					  wlr_seat_touch_get_point(server.seat, 70));
		if (i == 1) {
			down(&server, &touch, 71, 0.30, 0.5);
		}
		if (i == 2) {
			moved.xdg_toplevel = &own_xdg;
			shale_client_interactive(SHALE_CURSOR_MOVE, &moved, 0, own_client, serial);
			moved.xdg_toplevel = NULL;
		} else if (i == 3) {
			up(&server, &touch, 70);
			source.impl = NULL;
		} else {
			cancel(&server, &touch, i == 1 ? 71 : 70);
		}
		if (server.seat->drag != NULL || source.impl != NULL) {
			fprintf(stderr, "%s: the drag %s\n", losses[i],
				server.seat->drag != NULL ? "goes on" : "does not tell its source");
			lost++;
			wlr_data_source_destroy(&source);
		}
		up(&server, &touch, 70);
	}
	CHECK(lost == 0);

	/* A finger holds a drag, and the client moves its window with the mouse: the button ends
	 * the move. */
	down(&server, &touch, 70, 0.25, 0.5);
	wlr_seat_start_touch_drag(server.seat, wlr_drag_create(own_client, NULL, NULL),
				  server.seat->touch_state.grab_serial,
				  wlr_seat_touch_get_point(server.seat, 70));
	wlr_cursor_warp_closest(server.cursor, NULL, 25, 50);
	struct wlr_pointer_button_event click = {.button = BTN_LEFT,
						 .state = WL_POINTER_BUTTON_STATE_PRESSED};
	wl_signal_emit_mutable(&server.cursor->events.button, &click);
	moved.xdg_toplevel = &own_xdg;
	shale_client_interactive(SHALE_CURSOR_MOVE, &moved, 0, own_client,
				 server.seat->pointer_state.grab_serial);
	moved.xdg_toplevel = NULL;
	CHECK(server.cursor_mode == SHALE_CURSOR_MOVE);
	click.state = WL_POINTER_BUTTON_STATE_RELEASED;
	wl_signal_emit_mutable(&server.cursor->events.button, &click);
	CHECK(server.cursor_mode == SHALE_CURSOR_PASSTHROUGH);
	up(&server, &touch, 70);

	/* The client asks for a drag when the finger of its serial is up, and a later one down. */
	down(&server, &touch, 70, 0.25, 0.5);
	struct wlr_seat_request_start_drag_event late = {
	    .drag = wlr_drag_create(own_client, NULL, NULL),
	    .origin = h.surfaces[0],
	    .serial = server.seat->touch_state.grab_serial};
	down(&server, &touch, 71, 0.30, 0.5);
	up(&server, &touch, 70);
	wl_signal_emit_mutable(&server.seat->events.request_start_drag, &late);
	up(&server, &touch, 71);
	CHECK(server.seat->drag == NULL);
	CHECK(!wlr_seat_keyboard_has_grab(server.seat));

	/* A pen button that goes up while the session is locked is up. */
	near.state = WLR_TABLET_TOOL_PROXIMITY_IN;
	near.x = 0.25;
	wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
	const struct wlr_tablet_v2_tablet_tool *tool_v2 =
	    ((struct shale_tablet_tool *)pen.data)->tool_v2;
	struct wlr_tablet_tool_button_event side = {
	    .tablet = &tablet, .tool = &pen, .button = BTN_STYLUS};
	for (int state = WLR_BUTTON_PRESSED; state >= WLR_BUTTON_RELEASED; state--) {
		server.session_locked = state == WLR_BUTTON_RELEASED;
		side.state = state;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_button, &side);
		CHECK(tool_v2->num_buttons == (size_t)state);
	}
	server.session_locked = false;

	/* A window that has still to draw its size is in the middle of its box, 10 px from the edge
	 * here. A tap at that edge goes to it, at the place that the point has in the drawn window.
	 */
	xcb_icccm_wm_hints_t no_focus = {.flags = XCB_ICCCM_WM_HINT_INPUT};
	struct wlr_xwayland_surface small = {
	    .override_redirect = true, .hints = &no_focus, .width = 70, .height = 100};
	struct shale_node leaf = {.rectangle = {0, 0, 70, 100}};
	struct shale_toplevel growing = {
	    .server = &server, .node = &leaf, .xwayland_surface = &small};
	leaf.client = &growing;
	struct shale_desktop desk = {.root = &leaf, .monitor = &monitor};
	wl_list_init(&server.floating.entries);
	shale_rule_init(&server);
	monitor.rectangle = (struct wlr_box){0, 0, 100, 100};
	monitor.desk = monitor.desk_head = monitor.desk_tail = &desk;
	struct wlr_scene_node *nodes[] = {node_a, node_b};
	for (int i = 0; i < 2; i++) {
		int x = nodes[i]->x;
		wlr_scene_node_set_enabled(nodes[!i], false);
		wlr_scene_node_set_position(nodes[i], 10, 0);
		growing.scene_tree = wlr_scene_tree_from_node(nodes[i]);
		small.surface = h.surfaces[i];
		down(&server, &touch, 50, 0.05, 0.5);
		up(&server, &touch, 50);
		tip.x = near.x = 0.05;
		tip.state = WLR_TABLET_TOOL_TIP_DOWN;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
		tip.state = WLR_TABLET_TOOL_TIP_UP;
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_tip, &tip);
		wl_signal_emit_mutable(&server.cursor->events.tablet_tool_proximity, &near);
		wlr_scene_node_set_position(nodes[i], x, 0);
		wlr_scene_node_set_enabled(nodes[!i], true);
	}
	monitor.rectangle = (struct wlr_box){0};
	monitor.desk = monitor.desk_head = monitor.desk_tail = NULL;
	wlr_cursor_warp_closest(server.cursor, NULL, 75, 50);
	shale_pointer_rebase(&server);
	wl_event_loop_dispatch(loop, 0);

	/* Off-surface and unknown-output contacts send nothing. */
	down(&server, &touch, 7, 0.5, 1.5);
	motion(&server, &touch, 7, 0.25, 0.5);
	up(&server, &touch, 7);
	elsewhere.output_name = strdup("DP-9");
	down(&server, &elsewhere, 8, 0.25, 0.5);
	wlr_touch_finish(&elsewhere);
	CHECK(wl_list_empty(&server.touch_points));

	/* A panel with no output of its own: the only output, or the only internal one. */
	struct wlr_output *second = wlr_headless_add_output(server.backend, 100, 100);
	CHECK(second != NULL && wlr_output_init_render(second, allocator, renderer));
	wlr_output_layout_add(server.output_layout, second, 100, 0);
	struct shale_output second_output = {.server = &server, .wlr_output = second};
	struct shale_monitor second_monitor = {
	    .server = &server, .id = 2, .output = &second_output};
	monitor.next = &second_monitor;
	static const struct {
		const char *names[2]; /* no second name: that output is off */
		int maps_to;	      /* 1 or 2; 0 is none */
	} rows[] = {
	    {{"DP-1", NULL}, 1},     {{"DP-1", "DP-2"}, 0},   {{"eDP-1", "DP-2"}, 1},
	    {{"DP-1", "eDP-1"}, 2},  {{"DP-1", "LVDS-1"}, 2}, {{"DP-1", "DSI-1"}, 2},
	    {{"eDP-1", "DSI-1"}, 0},
	};
	char *names[] = {wlr_output->name, second->name};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		wlr_output->name = (char *)rows[i].names[0];
		second->name = (char *)rows[i].names[1];
		second->enabled = second->name != NULL;
		/* The touch client is there on the first output, and nothing on the second. */
		down(&server, &touch, 40, 0.25, 0.5);
		int got = wl_list_empty(&server.touch_points)		      ? 0
			  : wlr_seat_touch_get_point(server.seat, 40) != NULL ? 1
									      : 2;
		if (got != rows[i].maps_to) {
			fprintf(stderr, "%s, %s: touch goes to output %d, not %d\n",
				rows[i].names[0], rows[i].names[1] ? rows[i].names[1] : "off", got,
				rows[i].maps_to);
			lost++;
		}
		cancel(&server, &touch, 40);
	}
	CHECK(lost == 0);
	wlr_output->name = names[0];
	second->name = names[1];
	monitor.next = NULL;
	wlr_output_destroy(second);

	/* Session lock cancels a live real contact. While locked, its late
	 * events and new contacts over the desktop send nothing. */
	down(&server, &touch, 6, 0.25, 0.5);
	CHECK(wl_list_length(&server.touch_points) == 1);
	struct wlr_session_lock_v1 lock = {0};
	wl_signal_init(&lock.events.new_surface);
	wl_signal_init(&lock.events.unlock);
	wl_signal_init(&lock.events.destroy);
	wl_signal_emit_mutable(&lock_manager.events.new_lock, &lock);
	CHECK(server.session_locked && wl_list_empty(&server.touch_points));
	motion(&server, &touch, 6, 0.30, 0.5);
	up(&server, &touch, 6);
	down(&server, &touch, 10, 0.25, 0.5);
	up(&server, &touch, 10);
	CHECK(wl_list_empty(&server.touch_points));
	wl_signal_emit_mutable(&lock.events.unlock, NULL);
	wl_signal_emit_mutable(&lock.events.destroy, NULL);
	CHECK(!server.session_locked);

	/* After unlock, delivery resumes. */
	down(&server, &touch, 9, 0.25, 0.5);
	CHECK(wl_list_length(&server.touch_points) == 1);
	/* A grab (popup menu, drag) keeps the pointer; without one it follows the monitor. */
	const struct wlr_pointer_grab_interface grab_impl = {.enter = grab_enter};
	struct wlr_seat_pointer_grab grab = {.interface = &grab_impl};
	wlr_seat_pointer_start_grab(server.seat, &grab);
	CHECK(!pointer_follows(&server));
	wlr_seat_pointer_end_grab(server.seat);
	CHECK(pointer_follows(&server));
	/* The window closes under the finger: the contact, and the drag that it holds, end when the
	 * finger goes up. */
	wlr_seat_start_touch_drag(server.seat, wlr_drag_create(own_client, NULL, NULL),
				  server.seat->touch_state.grab_serial,
				  wlr_seat_touch_get_point(server.seat, 9));
	wl_signal_emit_mutable(&h.surfaces[0]->events.destroy, h.surfaces[0]);
	CHECK(server.seat->drag != NULL);
	up(&server, &touch, 9);
	CHECK(server.seat->drag == NULL);
	CHECK(wlr_seat_touch_num_points(server.seat) == 0);
	CHECK(wl_list_empty(&server.touch_points));
	CHECK(harness_go(&h, server.wl_display));

	bool ok = harness_finish(&h, server.wl_display);
	wl_display_destroy_clients(server.wl_display);
	CHECK(wl_list_empty(&server.touch_points));
	wlr_touch_finish(&touch);
	wl_signal_emit_mutable(&pen.events.destroy, &pen);
	wlr_tablet_finish(&tablet);
	shale_dnd_finish(&server);
	shale_seat_finish(&server);
	shale_session_lock_finish(&server);
	shale_bindings_finish(&server);
	wlr_cursor_destroy(server.cursor);
	wlr_xcursor_manager_destroy(server.cursor_mgr);
	shale_config_finish(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wl_display_destroy(server.wl_display);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(renderer);
	CHECK(ok);
	puts("touch: ids, multitouch, pointer tap/drag fallback, cancel, lock cancel; "
	     "tablet pointer fallback releases held buttons PASS");
	return 0;
}
