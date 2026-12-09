// SPDX-License-Identifier: BSD-2-Clause
/* Synthetic backend events exercise the public bridge and hot-removal.
 * Grab callbacks inspect translated tool payloads without physical hardware. */
#include <assert.h>
#include <stdio.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/interfaces/wlr_tablet_tool.h>
#include <wlr/interfaces/wlr_tablet_pad.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_tablet_v2.h>
#include "shale.h"
static unsigned axes;
static void pressure(struct wlr_tablet_tool_v2_grab *g, double v) {
	(void)g;
	assert(v == .75);
	axes++;
}
static void distance(struct wlr_tablet_tool_v2_grab *g, double v) {
	(void)g;
	assert(v == .25);
	axes++;
}
static void tilt(struct wlr_tablet_tool_v2_grab *g, double x, double y) {
	(void)g;
	assert(x == 12 && y == -3);
	axes++;
}
static void rotation(struct wlr_tablet_tool_v2_grab *g, double v) {
	(void)g;
	assert(v == 45);
	axes++;
}
static void slider(struct wlr_tablet_tool_v2_grab *g, double v) {
	(void)g;
	assert(v == .5);
	axes++;
}
static void wheel(struct wlr_tablet_tool_v2_grab *g, double v, int32_t clicks) {
	(void)g;
	assert(v == 15 && clicks == 0);
	axes++;
}
int main(void) {
	struct shale_server s = {0};
	s.wl_display = wl_display_create();
	s.seat = wlr_seat_create(s.wl_display, "tablet-unit");
	s.cursor = wlr_cursor_create();
	s.scene = wlr_scene_create();
	s.output_layout = wlr_output_layout_create(s.wl_display);
	wlr_cursor_attach_output_layout(s.cursor, s.output_layout);
	wl_list_init(&s.capture_toplevels);
	wl_list_init(&s.outputs);
	wl_list_init(&s.ipc.connections);
	s.tablet_manager = wlr_tablet_v2_create(s.wl_display);
	shale_tablet_init(&s);
	const struct wlr_tablet_impl impl = {.name = "synthetic"};
	struct wlr_tablet tablet;
	wlr_tablet_init(&tablet, &impl, "tablet");
	shale_tablet_new_input(&s, &tablet.base);
	const struct wlr_tablet_pad_impl pi = {.name = "synthetic"};
	struct wlr_tablet_pad pad;
	wlr_tablet_pad_init(&pad, &pi, "pad");
	shale_tablet_pad_new_input(&s, &pad.base);
	assert(wl_list_length(&s.tablet_pads) == 1);
	struct wlr_tablet_tool w = {
	    .type = WLR_TABLET_TOOL_TYPE_PEN, .pressure = true, .slider = true, .wheel = true};
	wl_signal_init(&w.events.destroy);
	struct wlr_tablet_tool_axis_event a = {.tablet = &tablet,
					       .tool = &w,
					       .updated_axes = WLR_TABLET_TOOL_AXIS_PRESSURE,
					       .pressure = .75};
	wl_signal_emit_mutable(&s.cursor->events.tablet_tool_axis, &a);
	struct shale_tablet_tool *t = w.data;
	assert(t && t->tool_v2);
	const struct wlr_tablet_tool_v2_grab_interface gi = {.pressure = pressure,
							     .distance = distance,
							     .tilt = tilt,
							     .rotation = rotation,
							     .slider = slider,
							     .wheel = wheel};
	struct wlr_tablet_tool_v2_grab grab = {.interface = &gi, .tool = t->tool_v2};
	wlr_tablet_tool_v2_start_grab(t->tool_v2, &grab);
	a.updated_axes = WLR_TABLET_TOOL_AXIS_PRESSURE | WLR_TABLET_TOOL_AXIS_DISTANCE |
			 WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_ROTATION |
			 WLR_TABLET_TOOL_AXIS_SLIDER | WLR_TABLET_TOOL_AXIS_WHEEL;
	a.distance = .25;
	a.tilt_x = 12;
	a.tilt_y = -3;
	a.rotation = 45;
	a.slider = .5;
	a.wheel_delta = 15;
	wl_signal_emit_mutable(&s.cursor->events.tablet_tool_axis, &a);
	assert(axes == 6);
	s.session_locked = true;
	wl_signal_emit_mutable(&s.cursor->events.tablet_tool_axis, &a);
	assert(axes == 6);
	s.session_locked = false;
	wl_signal_emit_mutable(&pad.events.attach_tablet, &w);
	struct wlr_tablet_pad_ring_event re = {.position = 45,
					       .source = WLR_TABLET_PAD_RING_SOURCE_FINGER};
	wl_signal_emit_mutable(&pad.events.ring, &re);
	wlr_tablet_finish(&tablet);
	assert(t->tablet == NULL && wl_list_empty(&s.tablets));
	wl_signal_emit_mutable(&w.events.destroy, &w);
	assert(w.data == NULL && wl_list_empty(&s.tablet_tools));
	wlr_tablet_pad_finish(&pad);
	assert(wl_list_empty(&s.tablet_pads));
	shale_tablet_finish(&s);
	wlr_cursor_destroy(s.cursor);
	wlr_scene_node_destroy(&s.scene->tree.node);
	wl_display_destroy(s.wl_display);
	puts("tablet: six axis payloads, lock suppression, pad association and "
	     "tool/tablet/pad hot-removal PASS; physical and application wire "
	     "acceptance pending");
	return 0;
}
