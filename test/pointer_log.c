// SPDX-License-Identifier: BSD-2-Clause
#include "pointer_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *action;
static struct wl_seat *seat;
static struct wl_data_device_manager *manager;
static struct wl_data_device *device;
static struct wl_surface *entered;

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
			  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	(void)data, (void)pointer, (void)serial;
	entered = surface;
	fprintf(stderr, "enter %g %g\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial,
			  struct wl_surface *surface) {
	(void)data, (void)pointer, (void)serial, (void)surface;
	fprintf(stderr, "leave\n");
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t x,
			   wl_fixed_t y) {
	(void)data, (void)pointer, (void)time;
	fprintf(stderr, "motion %g %g\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time,
			   uint32_t button, uint32_t state) {
	(void)data, (void)pointer, (void)time, (void)button;
	fprintf(stderr, "button %u\n", state);
	if (state != WL_POINTER_BUTTON_STATE_PRESSED) {
		return;
	}
	if (strcmp(action, "drag") == 0) {
		struct wl_data_source *source = wl_data_device_manager_create_data_source(manager);
		wl_data_source_offer(source, "text/plain");
		wl_data_device_start_drag(device, source, entered, NULL, serial);
	} else if (strcmp(action, "unmap") == 0) {
		wl_surface_attach(entered, NULL, 0, 0);
		wl_surface_commit(entered);
	}
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis,
			 wl_fixed_t value) {
	(void)data, (void)pointer, (void)time, (void)axis, (void)value;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
};

static void drag_offer(void *data, struct wl_data_device *dev, struct wl_data_offer *offer) {
	(void)data, (void)dev, (void)offer;
}

static void drag_enter(void *data, struct wl_data_device *dev, uint32_t serial,
		       struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
		       struct wl_data_offer *offer) {
	(void)data, (void)dev, (void)serial, (void)surface, (void)offer;
	fprintf(stderr, "drag-enter %g %g\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void drag_leave(void *data, struct wl_data_device *dev) { (void)data, (void)dev; }

static void drag_motion(void *data, struct wl_data_device *dev, uint32_t time, wl_fixed_t x,
			wl_fixed_t y) {
	(void)data, (void)dev, (void)time, (void)x, (void)y;
}

/* Comes with the keyboard focus. */
static void selection(void *data, struct wl_data_device *dev, struct wl_data_offer *offer) {
	(void)data, (void)dev, (void)offer;
	if (strcmp(action, "selection") == 0) {
		fprintf(stderr, "selection\n");
	}
}

static const struct wl_data_device_listener device_listener = {
    .data_offer = drag_offer,
    .enter = drag_enter,
    .leave = drag_leave,
    .motion = drag_motion,
    .drop = drag_leave,
    .selection = selection,
};
/* NOLINTEND(bugprone-easily-swappable-parameters) */

static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
		   uint32_t version) {
	(void)data, (void)version;
	if (strcmp(interface, wl_seat_interface.name) == 0) {
		seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
	} else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
		manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 1);
	}
}

static void global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data, (void)registry, (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = global,
    .global_remove = global_remove,
};

void pointer_log_start(struct wl_display *display) {
	action = getenv("SHALE_POINTER_LOG");
	if (action == NULL) {
		return;
	}
	wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
	wl_display_roundtrip(display);
	wl_pointer_add_listener(wl_seat_get_pointer(seat), &pointer_listener, NULL);
	device = wl_data_device_manager_get_data_device(manager, seat);
	wl_data_device_add_listener(device, &device_listener, NULL);
}
