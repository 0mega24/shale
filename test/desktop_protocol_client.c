// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <xkbcommon/xkbcommon.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"
#include "wlr-gamma-control-unstable-v1-client-protocol.h"
static struct zwlr_gamma_control_manager_v1 *gamma_manager;
static uint32_t gamma_size;
static bool gamma_failed;
static void gamma_size_event(void *d, struct zwlr_gamma_control_v1 *c, uint32_t size) {
	(void)d;
	(void)c;
	gamma_size = size;
}
static void gamma_failed_event(void *d, struct zwlr_gamma_control_v1 *c) {
	(void)d;
	(void)c;
	gamma_failed = true;
}
static const struct zwlr_gamma_control_v1_listener gamma_listener = {.gamma_size = gamma_size_event,
								     .failed = gamma_failed_event};
#include "wlr-data-control-unstable-v1-client-protocol.h"
static struct zwlr_data_control_manager_v1 *wlr_control;
static struct zwlr_data_control_offer_v1 *wlr_offer;
#include "cursor-shape-v1-client-protocol.h"
static struct wp_cursor_shape_manager_v1 *shape_manager;
static uint32_t pointer_enter_serial;
#include "drm-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "ext-transient-seat-v1-client-protocol.h"
#include "xdg-toplevel-drag-v1-client-protocol.h"
#include "fifo-v1-client-protocol.h"
#include "commit-timing-v1-client-protocol.h"
#include "ext-workspace-v1-client-protocol.h"
#include "tearing-control-v1-client-protocol.h"
#include "input-method-unstable-v2-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "color-management-v1-client-protocol.h"
#include "wlr-export-dmabuf-unstable-v1-client-protocol.h"
#include "ext-data-control-v1-client-protocol.h"
#include "primary-selection-unstable-v1-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "wlr-output-power-management-unstable-v1-client-protocol.h"
#include "xdg-foreign-unstable-v2-client-protocol.h"
#include "xdg-system-bell-v1-client-protocol.h"
#include "ext-idle-notify-v1-client-protocol.h"
#include "content-type-v1-client-protocol.h"
#include "xdg-toplevel-icon-v1-client-protocol.h"
#include "xdg-dialog-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "wlr-output-management-unstable-v1-client-protocol.h"

#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
static struct zwlr_foreign_toplevel_manager_v1 *foreign_manager;
static struct zwlr_foreign_toplevel_handle_v1 *foreign_handle;
static uint32_t foreign_states;
static unsigned foreign_parent_events;
static bool foreign_has_parent;
static unsigned foreign_title_events, foreign_app_id_events, foreign_done_events;
static void foreign_title(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *s) {
	(void)d;
	(void)h;
	(void)s;
	foreign_title_events++;
}
static void foreign_app_id(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *s) {
	(void)d;
	(void)h;
	(void)s;
	foreign_app_id_events++;
}
static void foreign_output(void *d, struct zwlr_foreign_toplevel_handle_v1 *h,
			   struct wl_output *o) {
	(void)d;
	(void)h;
	(void)o;
}
static void foreign_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *a) {
	(void)d;
	(void)h;
	foreign_states = 0;
	uint32_t *v;
	wl_array_for_each(v, a) {
		foreign_states |= 1u << *v;
	}
}
static void foreign_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {
	(void)d;
	(void)h;
	foreign_done_events++;
}
static void foreign_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {
	(void)d;
	(void)h;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void foreign_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h,
			   struct zwlr_foreign_toplevel_handle_v1 *p) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)h;
	(void)p;
	foreign_parent_events++;
	foreign_has_parent = p != NULL;
}
static const struct zwlr_foreign_toplevel_handle_v1_listener foreign_listener = {
    .title = foreign_title,
    .app_id = foreign_app_id,
    .output_enter = foreign_output,
    .output_leave = foreign_output,
    .state = foreign_state,
    .done = foreign_done,
    .closed = foreign_closed,
    .parent = foreign_parent};
static void foreign_new(void *d, struct zwlr_foreign_toplevel_manager_v1 *m,
			struct zwlr_foreign_toplevel_handle_v1 *h) {
	(void)d;
	(void)m;
	if (foreign_handle == NULL) { /* this window; the others come later */
		foreign_handle = h;
	}
	zwlr_foreign_toplevel_handle_v1_add_listener(h, &foreign_listener, NULL);
}
static void foreign_finished(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {
	(void)d;
	(void)m;
}
static const struct zwlr_foreign_toplevel_manager_v1_listener foreign_manager_listener = {
    .toplevel = foreign_new, .finished = foreign_finished};

#include "viewporter-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "single-pixel-buffer-v1-client-protocol.h"
#include "alpha-modifier-v1-client-protocol.h"
#include "presentation-time-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "server-decoration-client-protocol.h"
static struct wl_subcompositor *subcompositor;
static struct wp_viewporter *viewporter;
static struct wp_fractional_scale_manager_v1 *fractional_manager;
static struct wp_single_pixel_buffer_manager_v1 *pixel_manager;
static struct wp_alpha_modifier_v1 *alpha_manager;
static struct wp_presentation *presentation;
static struct zxdg_decoration_manager_v1 *decoration_manager;
static struct org_kde_kwin_server_decoration_manager *kde_manager;
static uint32_t preferred_scale, decoration_mode, kde_mode;
static bool feedback_done, feedback_presented;
static void scale_preferred(void *d, struct wp_fractional_scale_v1 *o, uint32_t value) {
	(void)d;
	(void)o;
	preferred_scale = value;
}
static const struct wp_fractional_scale_v1_listener scale_listener = {.preferred_scale =
									  scale_preferred};
static void decoration_configure(void *d, struct zxdg_toplevel_decoration_v1 *o, uint32_t mode) {
	(void)d;
	(void)o;
	decoration_mode = mode;
}
static const struct zxdg_toplevel_decoration_v1_listener decoration_listener = {
    .configure = decoration_configure};
static void kde_default(void *d, struct org_kde_kwin_server_decoration_manager *o, uint32_t mode) {
	(void)d;
	(void)o;
	kde_mode = mode;
}
static const struct org_kde_kwin_server_decoration_manager_listener kde_manager_listener = {
    .default_mode = kde_default};
static void kde_configure(void *d, struct org_kde_kwin_server_decoration *o, uint32_t mode) {
	(void)d;
	(void)o;
	kde_mode = mode;
}
static const struct org_kde_kwin_server_decoration_listener kde_listener = {.mode = kde_configure};
static void feedback_output(void *d, struct wp_presentation_feedback *f, struct wl_output *o) {
	(void)d;
	(void)f;
	(void)o;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void feedback_present(void *d, struct wp_presentation_feedback *f, uint32_t hi, uint32_t lo,
			     uint32_t ns, uint32_t refresh, uint32_t shi, uint32_t slo,
			     uint32_t flags) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)f;
	(void)hi;
	(void)lo;
	(void)refresh;
	(void)shi;
	(void)slo;
	(void)flags;
	feedback_done = true;
	feedback_presented = ns < 1000000000;
}
static void feedback_discard(void *d, struct wp_presentation_feedback *f) {
	(void)d;
	(void)f;
	feedback_done = true;
}
static const struct wp_presentation_feedback_listener feedback_listener = {
    .sync_output = feedback_output, .presented = feedback_present, .discarded = feedback_discard};
static void presentation_clock(void *d, struct wp_presentation *p, uint32_t clock_id) {
	(void)d;
	(void)p;
	(void)clock_id;
}
static const struct wp_presentation_listener presentation_listener = {.clock_id =
									  presentation_clock};
static struct zwlr_export_dmabuf_manager_v1 *export_dmabuf;
static unsigned export_objects, export_expected;
static bool export_done, export_ready, export_valid;
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void export_frame(void *d, struct zwlr_export_dmabuf_frame_v1 *f, uint32_t width,
			 uint32_t height, uint32_t ox, uint32_t oy, uint32_t bf, uint32_t flags,
			 uint32_t format, uint32_t hi, uint32_t lo, uint32_t count) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)f;
	(void)ox;
	(void)oy;
	(void)bf;
	(void)flags;
	(void)hi;
	(void)lo;
	export_valid = width > 0 && height > 0 && format && count > 0 && count <= 4;
	export_expected = count;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void export_object(void *d, struct zwlr_export_dmabuf_frame_v1 *f, uint32_t index, int fd,
			  uint32_t size, uint32_t offset, uint32_t stride, uint32_t plane) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)f;
	(void)size;
	(void)offset;
	(void)plane;
	export_valid &= index < export_expected && fd >= 0 && stride > 0;
	export_objects++;
	close(fd);
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void export_ready_event(void *d, struct zwlr_export_dmabuf_frame_v1 *f, uint32_t hi,
			       uint32_t lo, uint32_t ns) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)f;
	(void)hi;
	(void)lo;
	export_valid &= ns < 1000000000 && export_objects == export_expected;
	export_done = export_ready = true;
}
static void export_cancel(void *d, struct zwlr_export_dmabuf_frame_v1 *f, uint32_t reason) {
	(void)d;
	(void)f;
	export_valid = reason <= ZWLR_EXPORT_DMABUF_FRAME_V1_CANCEL_REASON_RESIZING;
	export_done = true;
}
static const struct zwlr_export_dmabuf_frame_v1_listener dmabuf_export_listener = {
    .frame = export_frame,
    .object = export_object,
    .ready = export_ready_event,
    .cancel = export_cancel};
static struct wp_color_manager_v1 *color_manager;
static bool color_parametric, color_gamma22, color_srgb, color_perceptual, color_done;
static bool color_description_ready, color_description_failed;
static void color_intent(void *d, struct wp_color_manager_v1 *m, uint32_t value) {
	(void)d;
	(void)m;
	color_perceptual |= value == WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL;
}
static void color_feature(void *d, struct wp_color_manager_v1 *m, uint32_t value) {
	(void)d;
	(void)m;
	color_parametric |= value == WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC;
}
static void color_tf(void *d, struct wp_color_manager_v1 *m, uint32_t value) {
	(void)d;
	(void)m;
	color_gamma22 |= value == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22;
}
static void color_primaries(void *d, struct wp_color_manager_v1 *m, uint32_t value) {
	(void)d;
	(void)m;
	color_srgb |= value == WP_COLOR_MANAGER_V1_PRIMARIES_SRGB;
}
static void color_done_event(void *d, struct wp_color_manager_v1 *m) {
	(void)d;
	(void)m;
	color_done = true;
}
static const struct wp_color_manager_v1_listener color_listener = {
    .supported_intent = color_intent,
    .supported_feature = color_feature,
    .supported_tf_named = color_tf,
    .supported_primaries_named = color_primaries,
    .done = color_done_event};
static void color_ready(void *d, struct wp_image_description_v1 *m, uint32_t id) {
	(void)d;
	(void)m;
	color_description_ready = id != 0;
}
static void color_failed(void *d, struct wp_image_description_v1 *m, uint32_t cause,
			 const char *message) {
	(void)d;
	(void)m;
	(void)cause;
	(void)message;
	color_description_failed = true;
}
static const struct wp_image_description_v1_listener color_description_listener = {
    .ready = color_ready, .failed = color_failed};
static struct zwp_text_input_manager_v3 *text_manager;
static struct zwp_text_input_v3 *text_input;
static unsigned text_enters, text_leaves;
static void text_enter(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
	(void)d;
	(void)t;
	(void)s;
	text_enters++;
}
static void text_leave(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
	(void)d;
	(void)t;
	(void)s;
	text_leaves++;
}
static void text_preedit(void *d, struct zwp_text_input_v3 *t, const char *s, int32_t begin,
			 int32_t end) {
	(void)d;
	(void)t;
	(void)s;
	(void)begin;
	(void)end;
	if (s && !strcmp(s, "候補")) {
		puts("text-preedit-ok");
	}
}
static void text_commit_string(void *d, struct zwp_text_input_v3 *t, const char *s) {
	(void)d;
	(void)t;
	printf("text-commit=%s\n", s ? s : "");
	fflush(stdout);
}
static void text_delete(void *d, struct zwp_text_input_v3 *t, uint32_t before, uint32_t after) {
	(void)d;
	(void)t;
	if (before == 1 && after == 0) {
		puts("text-delete-ok");
	}
}
static void text_done(void *d, struct zwp_text_input_v3 *t, uint32_t serial) {
	(void)d;
	(void)t;
	(void)serial;
	fflush(stdout);
}
static const struct zwp_text_input_v3_listener text_listener = {.enter = text_enter,
								.leave = text_leave,
								.preedit_string = text_preedit,
								.commit_string = text_commit_string,
								.delete_surrounding_text =
								    text_delete,
								.done = text_done};
static struct zwp_input_method_manager_v2 *ime_manager;
static bool ime_active, ime_context, ime_sent, ime_duplicate_denied;
static unsigned ime_serial, ime_keys;
static void ime_activate(void *d, struct zwp_input_method_v2 *m) {
	(void)d;
	(void)m;
	ime_active = true;
	ime_context = ime_sent = false;
	puts("ime-active");
}
static void ime_deactivate(void *d, struct zwp_input_method_v2 *m) {
	(void)d;
	(void)m;
	ime_active = false;
	puts("ime-inactive");
	fflush(stdout);
}
static void ime_surrounding(void *d, struct zwp_input_method_v2 *m, const char *text,
			    uint32_t cursor, uint32_t anchor) {
	(void)d;
	(void)m;
	ime_context = !strcmp(text, "hello 世界") && cursor == 6 && anchor == 6;
}
static void ime_cause(void *d, struct zwp_input_method_v2 *m, uint32_t cause) {
	(void)d;
	(void)m;
	(void)cause;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_content(void *d, struct zwp_input_method_v2 *m, uint32_t hint, uint32_t purpose) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)m;
	(void)hint;
	(void)purpose;
}
static void ime_done(void *d, struct zwp_input_method_v2 *m) {
	(void)d;
	ime_serial++;
	if (!ime_active) {
		zwp_input_method_v2_commit_string(m, "unfocused");
		zwp_input_method_v2_commit(m, ime_serial);
	}
	if (ime_active && ime_context && !ime_sent) {
		zwp_input_method_v2_commit_string(m, "stale");
		zwp_input_method_v2_commit(m, ime_serial - 1);
		zwp_input_method_v2_set_preedit_string(m, "候補", 0, 6);
		zwp_input_method_v2_commit_string(m, "世界");
		zwp_input_method_v2_delete_surrounding_text(m, 1, 0);
		zwp_input_method_v2_commit(m, ime_serial);
		ime_sent = true;
		puts("ime-context-relayed");
		fflush(stdout);
	}
}
static void ime_unavailable(void *d, struct zwp_input_method_v2 *m) {
	(void)d;
	(void)m;
	ime_duplicate_denied = true;
}
static const struct zwp_input_method_v2_listener ime_listener = {.activate = ime_activate,
								 .deactivate = ime_deactivate,
								 .surrounding_text =
								     ime_surrounding,
								 .text_change_cause = ime_cause,
								 .content_type = ime_content,
								 .done = ime_done,
								 .unavailable = ime_unavailable};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_keymap(void *d, struct zwp_input_method_keyboard_grab_v2 *g, uint32_t format,
		       int fd, uint32_t size) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)format;
	(void)size;
	close(fd);
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_key(void *d, struct zwp_input_method_keyboard_grab_v2 *g, uint32_t serial,
		    uint32_t time, uint32_t key, uint32_t state) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	(void)state;
	if (key == 30) {
		ime_keys++;
		printf("ime-keys=%u\n", ime_keys);
		fflush(stdout);
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_modifiers(void *d, struct zwp_input_method_keyboard_grab_v2 *g, uint32_t serial,
			  uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)depressed;
	(void)latched;
	(void)locked;
	(void)group;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_repeat(void *d, struct zwp_input_method_keyboard_grab_v2 *g, int32_t rate,
		       int32_t delay) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)rate;
	(void)delay;
}
static const struct zwp_input_method_keyboard_grab_v2_listener ime_grab_listener = {
    .keymap = ime_keymap, .key = ime_key, .modifiers = ime_modifiers, .repeat_info = ime_repeat};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void ime_rectangle(void *d, struct zwp_input_popup_surface_v2 *p, int32_t x, int32_t y,
			  int32_t w, int32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)x;
	(void)y;
	if (w == 1 && h == 20) {
		puts("ime-popup-rectangle");
		fflush(stdout);
	}
}
static const struct zwp_input_popup_surface_v2_listener ime_popup_listener = {
    .text_input_rectangle = ime_rectangle};
static struct wp_tearing_control_manager_v1 *tearing_manager;
static struct ext_workspace_manager_v1 *workspace_manager;
struct test_workspace {
	struct ext_workspace_handle_v1 *handle;
	struct ext_workspace_group_handle_v1 *group;
	char name[64];
	uint32_t state;
	bool removed;
};
static struct test_workspace workspaces[64];
static struct ext_workspace_group_handle_v1 *workspace_groups[16];
static unsigned workspace_count, workspace_group_count, workspace_done_count;
static struct test_workspace *workspace_target;
static void workspace_id(void *d, struct ext_workspace_handle_v1 *w, const char *id) {
	(void)d;
	(void)w;
	(void)id;
}
static void workspace_name(void *d, struct ext_workspace_handle_v1 *w, const char *name) {
	(void)w;
	struct test_workspace *entry = d;
	snprintf(entry->name, sizeof(entry->name), "%s", name);
}
static void workspace_coordinates(void *d, struct ext_workspace_handle_v1 *w,
				  struct wl_array *coords) {
	(void)d;
	(void)w;
	(void)coords;
}
static void workspace_state(void *d, struct ext_workspace_handle_v1 *w, uint32_t state) {
	(void)w;
	((struct test_workspace *)d)->state = state;
}
static void workspace_caps(void *d, struct ext_workspace_handle_v1 *w, uint32_t caps) {
	(void)d;
	(void)w;
	(void)caps;
}
static void workspace_removed(void *d, struct ext_workspace_handle_v1 *w) {
	(void)w;
	((struct test_workspace *)d)->removed = true;
}
static const struct ext_workspace_handle_v1_listener workspace_listener = {
    .id = workspace_id,
    .name = workspace_name,
    .coordinates = workspace_coordinates,
    .state = workspace_state,
    .capabilities = workspace_caps,
    .removed = workspace_removed};
static void workspace_group_caps(void *d, struct ext_workspace_group_handle_v1 *g, uint32_t caps) {
	(void)d;
	(void)g;
	(void)caps;
}
static void workspace_group_output(void *d, struct ext_workspace_group_handle_v1 *g,
				   struct wl_output *o) {
	(void)d;
	(void)g;
	(void)o;
}
static void workspace_group_enter(void *d, struct ext_workspace_group_handle_v1 *g,
				  struct ext_workspace_handle_v1 *w) {
	(void)d;
	for (unsigned i = 0; i < workspace_count; i++) {
		if (workspaces[i].handle == w) {
			workspaces[i].group = g;
		}
	}
}
static void workspace_group_leave(void *d, struct ext_workspace_group_handle_v1 *g,
				  struct ext_workspace_handle_v1 *w) {
	(void)d;
	(void)g;
	for (unsigned i = 0; i < workspace_count; i++) {
		if (workspaces[i].handle == w) {
			workspaces[i].group = NULL;
		}
	}
}
static void workspace_group_removed(void *d, struct ext_workspace_group_handle_v1 *g) {
	(void)d;
	(void)g;
}
static const struct ext_workspace_group_handle_v1_listener workspace_group_listener = {
    .capabilities = workspace_group_caps,
    .output_enter = workspace_group_output,
    .output_leave = workspace_group_output,
    .workspace_enter = workspace_group_enter,
    .workspace_leave = workspace_group_leave,
    .removed = workspace_group_removed};
static void workspace_new_group(void *d, struct ext_workspace_manager_v1 *m,
				struct ext_workspace_group_handle_v1 *g) {
	(void)d;
	(void)m;
	if (workspace_group_count >= 16) {
		abort();
	}
	workspace_groups[workspace_group_count++] = g;
	ext_workspace_group_handle_v1_add_listener(g, &workspace_group_listener, NULL);
}
static void workspace_new(void *d, struct ext_workspace_manager_v1 *m,
			  struct ext_workspace_handle_v1 *w) {
	(void)d;
	(void)m;
	if (workspace_count >= 64) {
		abort();
	}
	struct test_workspace *entry = &workspaces[workspace_count++];
	entry->handle = w;
	ext_workspace_handle_v1_add_listener(w, &workspace_listener, entry);
}
static void workspace_done(void *d, struct ext_workspace_manager_v1 *m) {
	(void)d;
	(void)m;
	workspace_done_count++;
}
static void workspace_finished(void *d, struct ext_workspace_manager_v1 *m) {
	(void)d;
	(void)m;
}
static const struct ext_workspace_manager_v1_listener workspace_manager_listener = {
    .workspace_group = workspace_new_group,
    .workspace = workspace_new,
    .done = workspace_done,
    .finished = workspace_finished};
static struct wp_fifo_manager_v1 *fifo_manager;
static struct wp_commit_timing_manager_v1 *timing_manager;
struct pacing_frame {
	bool done;
	uint32_t time;
	struct timespec received;
};
static void pacing_frame_done(void *d, struct wl_callback *callback, uint32_t time) {
	struct pacing_frame *frame = d;
	frame->done = true;
	frame->time = time;
	clock_gettime(CLOCK_MONOTONIC, &frame->received);
	wl_callback_destroy(callback);
}
static const struct wl_callback_listener pacing_frame_listener = {.done = pacing_frame_done};
static struct xdg_toplevel_drag_manager_v1 *toplevel_drag_manager;
static struct wl_data_device_manager *data_manager;
static struct wl_data_device *data_device;
static struct wl_data_offer *drag_offer;
static uint32_t pointer_press_serial;
static bool drag_dropped, drag_cancelled, drag_finished, drag_drop_performed;
static unsigned drag_enters;
static void drag_offer_mime(void *d, struct wl_data_offer *o, const char *mime) {
	(void)d;
	(void)o;
	(void)mime;
}
static void drag_offer_actions(void *d, struct wl_data_offer *o, uint32_t actions) {
	(void)d;
	(void)o;
	(void)actions;
}
static const struct wl_data_offer_listener drag_offer_listener = {
    .offer = drag_offer_mime, .source_actions = drag_offer_actions, .action = drag_offer_actions};
static void drag_data_offer(void *d, struct wl_data_device *device, struct wl_data_offer *offer) {
	(void)d;
	(void)device;
	wl_data_offer_add_listener(offer, &drag_offer_listener, NULL);
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void drag_enter(void *d, struct wl_data_device *device, uint32_t serial,
		       struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
		       struct wl_data_offer *offer) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)device;
	(void)surface;
	(void)x;
	(void)y;
	drag_enters++;
	drag_offer = offer;
	if (offer) {
		wl_data_offer_accept(offer, serial, "text/plain");
		wl_data_offer_set_actions(offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
					  WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	}
}
static void drag_leave(void *d, struct wl_data_device *device) {
	(void)d;
	(void)device;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void drag_motion(void *d, struct wl_data_device *device, uint32_t time, wl_fixed_t x,
			wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)device;
	(void)time;
	(void)x;
	(void)y;
}
static void drag_drop(void *d, struct wl_data_device *device) {
	(void)d;
	(void)device;
	drag_dropped = true;
}
static void drag_selection(void *d, struct wl_data_device *device, struct wl_data_offer *offer) {
	(void)d;
	(void)device;
	(void)offer;
}
static const struct wl_data_device_listener drag_device_listener = {.data_offer = drag_data_offer,
								    .enter = drag_enter,
								    .leave = drag_leave,
								    .motion = drag_motion,
								    .drop = drag_drop,
								    .selection = drag_selection};
static void drag_source_target(void *d, struct wl_data_source *source, const char *mime) {
	(void)d;
	(void)source;
	(void)mime;
}
static void drag_source_send(void *d, struct wl_data_source *source, const char *mime, int fd) {
	(void)d;
	(void)source;
	(void)mime;
	const char text[] = "shale drag payload";
	if (write(fd, text, sizeof(text)) < 0) {
	}
	close(fd);
}
static void drag_source_cancelled(void *d, struct wl_data_source *source) {
	(void)d;
	(void)source;
	drag_cancelled = true;
}
static void drag_source_drop(void *d, struct wl_data_source *source) {
	(void)d;
	(void)source;
	drag_drop_performed = !drag_cancelled; /* a client reverts the drag at a cancel */
}
static void drag_source_finished(void *d, struct wl_data_source *source) {
	(void)d;
	(void)source;
	drag_finished = true;
}
static void drag_source_action(void *d, struct wl_data_source *source, uint32_t action) {
	(void)d;
	(void)source;
	(void)action;
}
static const struct wl_data_source_listener drag_source_listener = {
    .target = drag_source_target,
    .send = drag_source_send,
    .cancelled = drag_source_cancelled,
    .dnd_drop_performed = drag_source_drop,
    .dnd_finished = drag_source_finished,
    .action = drag_source_action};
struct seat_probe {
	unsigned enters, buttons, keys, maps;
	uint32_t caps;
};
static struct ext_transient_seat_manager_v1 *transient_manager;
static uint32_t transient_id, main_caps;
static struct wl_pointer *cursor_pointer;
static bool transient_denied, transient_removed;
static void transient_ready(void *d, struct ext_transient_seat_v1 *t, uint32_t id) {
	(void)d;
	(void)t;
	transient_id = id;
}
static void transient_deny(void *d, struct ext_transient_seat_v1 *t) {
	(void)d;
	(void)t;
	transient_denied = true;
}
static const struct ext_transient_seat_v1_listener transient_listener = {.ready = transient_ready,
									 .denied = transient_deny};
static struct xdg_activation_v1 *activation_manager;
static char activation_token[256];
static struct xdg_toplevel *new_top; /* of activated-window */
static void activation_done(void *d, struct xdg_activation_token_v1 *token, const char *value) {
	(void)d;
	(void)token;
	snprintf(activation_token, sizeof(activation_token), "%s", value);
}
static const struct xdg_activation_token_v1_listener activation_listener = {.done =
										activation_done};
static bool window_maximized, window_suspended;
static int window_configures;
static int configured_width, configured_height, bounds_width, bounds_height;
static int first_output_x, first_output_y;
static uint32_t window_capabilities;
static bool popup_configured, popup_repositioned_seen;
static int popup_x, popup_y, popup_width, popup_height;
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void popup_configure(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w,
			    int32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)p;
	*(bool *)d = true; /* its own flag: a parent can get a second configure */
	popup_x = x;
	popup_y = y;
	popup_width = w;
	popup_height = h;
}
static bool popup_dismissed;
static struct xdg_popup *menu;
static struct xdg_surface *menu_xdg;
static struct wl_surface *menu_surface;
static void popup_done(void *d, struct xdg_popup *p) {
	(void)d;
	(void)p;
	popup_dismissed = true;
}
static void popup_repositioned(void *d, struct xdg_popup *p, uint32_t token) {
	(void)d;
	(void)p;
	popup_repositioned_seen = token == 42;
}
static const struct xdg_popup_listener popup_listener = {
    .configure = popup_configure, .popup_done = popup_done, .repositioned = popup_repositioned};
static struct zwlr_layer_shell_v1 *layer_manager;
static struct wl_surface *test_layer_surface, *keyboard_focused_surface, *pointer_focused_surface;
static double pointer_sx, pointer_sy;
static struct zwlr_layer_surface_v1 *test_layer;
static struct wl_buffer *layer_buffer;
static bool layer_configured;
static uint32_t layer_width, layer_height;
static int layer_origin_x; /* layout x of the output the test layer maps on */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void layer_configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w,
			    uint32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	layer_configured = true;
	layer_width = w;
	layer_height = h;
	printf("layer-size=%u,%u\n", w, h);
	fflush(stdout);
	zwlr_layer_surface_v1_ack_configure(l, serial);
}
static void layer_closed(void *d, struct zwlr_layer_surface_v1 *l) {
	(void)d;
	(void)l;
}
static const struct zwlr_layer_surface_v1_listener layer_listener = {.configure = layer_configure,
								     .closed = layer_closed};
static struct wl_drm *legacy_drm;
static bool drm_device_seen, drm_prime, drm_authenticated;
static unsigned drm_formats;
static void drm_device(void *d, struct wl_drm *m, const char *name) {
	(void)d;
	(void)m;
	drm_device_seen = name[0] == '/';
}
static void drm_format(void *d, struct wl_drm *m, uint32_t format) {
	(void)d;
	(void)m;
	(void)format;
	drm_formats++;
}
static void drm_auth(void *d, struct wl_drm *m) {
	(void)d;
	(void)m;
	drm_authenticated = true;
}
static void drm_caps(void *d, struct wl_drm *m, uint32_t caps) {
	(void)d;
	(void)m;
	drm_prime = caps == WL_DRM_CAPABILITY_PRIME;
}
static const struct wl_drm_listener drm_listener = {.device = drm_device,
						    .format = drm_format,
						    .authenticated = drm_auth,
						    .capabilities = drm_caps};
static struct wl_compositor *compositor;
static struct xdg_wm_base *wm_base;
static struct wl_shm *shm;
static bool configured;
static bool running = true;
static bool fullscreen;
static bool close_seen;
static struct wl_seat *seat;
static struct wl_output *output;
static struct ext_data_control_manager_v1 *control;
static struct zwp_primary_selection_device_manager_v1 *primary;
static struct zwp_idle_inhibit_manager_v1 *idle_manager;
static struct zwlr_output_power_manager_v1 *power_manager;
static struct zxdg_exporter_v2 *exporter;
static struct zxdg_importer_v2 *importer;
static struct xdg_system_bell_v1 *bell;
static int dmabuf_count;
static int relative_count;
static struct xdg_toplevel_icon_manager_v1 *icon_manager;
static unsigned icon_sizes;
static void icon_size(void *d, struct xdg_toplevel_icon_manager_v1 *m, int32_t size) {
	(void)d;
	(void)m;
	if (size > 0) {
		icon_sizes++;
	}
}
static void icon_done(void *d, struct xdg_toplevel_icon_manager_v1 *m) {
	(void)d;
	(void)m;
}
static const struct xdg_toplevel_icon_manager_v1_listener icon_manager_listener = {
    .icon_size = icon_size,
    .done = icon_done,
};
static struct xdg_wm_dialog_v1 *dialog_manager;
static struct xdg_dialog_v1 *test_dialog;
static struct zwp_virtual_keyboard_manager_v1 *virtual_keyboard_manager;
static struct zwp_virtual_keyboard_v1 *kept_keyboard;
static unsigned keyboard_keys, keyboard_maps;
static struct zwp_keyboard_shortcuts_inhibit_manager_v1 *shortcuts_manager;
static bool shortcuts_active;
static unsigned shortcuts_inactive;
static void shortcuts_on(void *d, struct zwp_keyboard_shortcuts_inhibitor_v1 *i) {
	(void)d;
	(void)i;
	shortcuts_active = true;
}
static void shortcuts_off(void *d, struct zwp_keyboard_shortcuts_inhibitor_v1 *i) {
	(void)d;
	(void)i;
	shortcuts_active = false;
	shortcuts_inactive++;
}
static const struct zwp_keyboard_shortcuts_inhibitor_v1_listener shortcuts_listener = {
    .active = shortcuts_on,
    .inactive = shortcuts_off,
};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void keyboard_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t size) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)k;
	(void)f;
	(void)size;
	if (d) {
		((struct seat_probe *)d)->maps++;
	} else {
		keyboard_maps++;
	}
	close(fd);
}
static void keyboard_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s,
			   struct wl_array *keys) {
	(void)d;
	(void)k;
	(void)serial;
	(void)s;
	(void)keys;
	if (!d) {
		keyboard_focused_surface = s;
	}
}
static void keyboard_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {
	(void)d;
	(void)k;
	(void)serial;
	(void)s;
	if (!d && keyboard_focused_surface == s) {
		keyboard_focused_surface = NULL;
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void keyboard_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time,
			 uint32_t key, uint32_t state) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)k;
	(void)serial;
	(void)time;
	if (key == 30 &&
	    (state == WL_KEYBOARD_KEY_STATE_PRESSED || state == WL_KEYBOARD_KEY_STATE_RELEASED)) {
		if (d) {
			((struct seat_probe *)d)->keys++;
		} else {
			keyboard_keys++;
		}
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void keyboard_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t dep,
			  uint32_t lat, uint32_t lock, uint32_t group) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)k;
	(void)serial;
	(void)dep;
	(void)lat;
	(void)lock;
	(void)group;
}
static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap,
    .enter = keyboard_enter,
    .leave = keyboard_leave,
    .key = keyboard_key,
    .modifiers = keyboard_mods,
};

static struct zwlr_virtual_pointer_manager_v1 *virtual_pointer_manager;
static unsigned pointer_enters, pointer_buttons;
static struct zwp_pointer_constraints_v1 *constraints_manager;
static struct zwp_locked_pointer_v1 *pointer_lock;
static struct zwp_confined_pointer_v1 *pointer_confine;
static bool constraint_active;
static void constraint_locked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	constraint_active = true;
}
static void constraint_unlocked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	constraint_active = false;
}
static void constraint_confined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	constraint_active = true;
}
static void constraint_unconfined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	constraint_active = false;
}
static const struct zwp_locked_pointer_v1_listener constraint_lock_listener = {
    .locked = constraint_locked, .unlocked = constraint_unlocked};
static const struct zwp_confined_pointer_v1_listener constraint_confine_listener = {
    .confined = constraint_confined, .unconfined = constraint_unconfined};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial,
			  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)serial;
	(void)surface;
	(void)x;
	(void)y;
	if (!d) {
		pointer_focused_surface = surface;
		pointer_sx = wl_fixed_to_double(x);
		pointer_sy = wl_fixed_to_double(y);
	}
	if (!d) {
		pointer_enter_serial = serial;
	}
	if (d) {
		((struct seat_probe *)d)->enters++;
	} else {
		pointer_enters++;
	}
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
	if (!d && pointer_focused_surface == s) {
		pointer_focused_surface = NULL;
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x,
			   wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)p;
	(void)time;
	if (!d) {
		pointer_sx = wl_fixed_to_double(x);
		pointer_sy = wl_fixed_to_double(y);
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time,
			   uint32_t button, uint32_t state) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)serial;
	(void)time;
	if (button == 272 && (state == WL_POINTER_BUTTON_STATE_PRESSED ||
			      state == WL_POINTER_BUTTON_STATE_RELEASED)) {
		if (d) {
			((struct seat_probe *)d)->buttons++;
		} else {
			pointer_buttons++;
		}
	}
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		pointer_press_serial = serial;
	}
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis,
			 wl_fixed_t value) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)time;
	(void)axis;
	(void)value;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
};

static struct zwlr_output_manager_v1 *output_manager;
static uint32_t output_serial;
struct head_info {
	struct zwlr_output_head_v1 *head;
	struct zwlr_output_mode_v1 *mode;
	int enabled, x, y, transform;
	wl_fixed_t scale;
};
static struct head_info heads[8];
static size_t head_count;

static struct ext_idle_notifier_v1 *idle_notifier;
static struct ext_idle_notification_v1 *notification;
static struct wp_content_type_manager_v1 *content_manager;

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
	if (name == transient_id) {
		transient_removed = true;
	}
}

static bool role_gone; /* the listener data of an xdg_surface whose role object is destroyed */
static void xdg_surface_handle_configure(void *data, struct xdg_surface *xdg_surface,
					 uint32_t serial) {
	if (data == &role_gone) {
		return; /* it was on the way: the compositor takes no ack for it any more */
	}
	xdg_surface_ack_configure(xdg_surface, serial);
	configured = true;
	/* Surfaces that need their own first configure pass a flag; the shared
	 * one can be set by an unrelated surface's configure. */
	if (data != NULL) {
		*(bool *)data = true;
	}
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void xdg_toplevel_handle_configure(void *data, struct xdg_toplevel *xdg_toplevel,
					  int32_t width, int32_t height, struct wl_array *states) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)xdg_toplevel;
	(void)width;
	(void)height;
	window_configures++;
	configured_width = width;
	configured_height = height;
	fullscreen = window_maximized = window_suspended = false;
	uint32_t *state;
	wl_array_for_each(state, states) {
		fullscreen |= *state == XDG_TOPLEVEL_STATE_FULLSCREEN;
		window_maximized |= *state == XDG_TOPLEVEL_STATE_MAXIMIZED;
		window_suspended |= *state == XDG_TOPLEVEL_STATE_SUSPENDED;
	}
}

static void xdg_toplevel_handle_close(void *data, struct xdg_toplevel *xdg_toplevel) {
	(void)data;
	(void)xdg_toplevel;
	close_seen = true;
	printf("close-request\n");
	fflush(stdout);
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void toplevel_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)t;
	bounds_width = w;
	bounds_height = h;
}
static void toplevel_capabilities(void *d, struct xdg_toplevel *t, struct wl_array *caps) {
	(void)d;
	(void)t;
	window_capabilities = 0;
	uint32_t *cap;
	wl_array_for_each(cap, caps) {
		window_capabilities |= 1u << *cap;
	}
}
static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close = xdg_toplevel_handle_close,
    .configure_bounds = toplevel_bounds,
    .wm_capabilities = toplevel_capabilities,
};

static void wm_base_ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
	(void)data;
	xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void output_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw,
			    int32_t ph, int32_t sub, const char *make, const char *model,
			    int32_t t) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)o;
	first_output_x = x;
	first_output_y = y;
	(void)pw;
	(void)ph;
	(void)sub;
	(void)make;
	(void)model;
	(void)t;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void output_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h,
			int32_t refresh) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)o;
	(void)flags;
	(void)w;
	(void)h;
	(void)refresh;
}
static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
};
static void capabilities(void *d, struct wl_seat *s, uint32_t caps) {
	(void)d;
	(void)s;
	if (d) {
		((struct seat_probe *)d)->caps = caps;
	} else {
		main_caps = caps;
	}
}
static const struct wl_seat_listener seat_listener = {.capabilities = capabilities};

static void head_name(void *d, struct zwlr_output_head_v1 *h, const char *n) {
	(void)d;
	(void)h;
	(void)n;
}
static void head_description(void *d, struct zwlr_output_head_v1 *h, const char *n) {
	(void)d;
	(void)h;
	(void)n;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void head_physical(void *d, struct zwlr_output_head_v1 *h, int32_t w, int32_t t) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)h;
	(void)w;
	(void)t;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void mode_size(void *d, struct zwlr_output_mode_v1 *m, int32_t w, int32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)m;
	(void)w;
	(void)h;
}
static void mode_refresh(void *d, struct zwlr_output_mode_v1 *m, int32_t r) {
	(void)d;
	(void)m;
	(void)r;
}
static void mode_preferred(void *d, struct zwlr_output_mode_v1 *m) {
	(void)d;
	(void)m;
}
static void mode_finished(void *d, struct zwlr_output_mode_v1 *m) {
	(void)d;
	(void)m;
}
static const struct zwlr_output_mode_v1_listener mode_listener = {.size = mode_size,
								  .refresh = mode_refresh,
								  .preferred = mode_preferred,
								  .finished = mode_finished};
static void head_mode(void *d, struct zwlr_output_head_v1 *h, struct zwlr_output_mode_v1 *m) {
	(void)d;
	(void)h;
	zwlr_output_mode_v1_add_listener(m, &mode_listener, NULL);
}
static void head_enabled(void *d, struct zwlr_output_head_v1 *h, int32_t e) {
	(void)h;
	((struct head_info *)d)->enabled = e;
}
static void head_current(void *d, struct zwlr_output_head_v1 *h, struct zwlr_output_mode_v1 *m) {
	(void)h;
	((struct head_info *)d)->mode = m;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void head_position(void *d, struct zwlr_output_head_v1 *h, int32_t x, int32_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)h;
	struct head_info *info = d;
	info->x = x;
	info->y = y;
}
static void head_transform(void *d, struct zwlr_output_head_v1 *h, int32_t t) {
	(void)h;
	((struct head_info *)d)->transform = t;
}
static void head_scale(void *d, struct zwlr_output_head_v1 *h, wl_fixed_t scale) {
	(void)h;
	((struct head_info *)d)->scale = scale;
}
static void head_finished(void *d, struct zwlr_output_head_v1 *h) {
	(void)d;
	(void)h;
}
static const struct zwlr_output_head_v1_listener head_listener = {.name = head_name,
								  .description = head_description,
								  .physical_size = head_physical,
								  .mode = head_mode,
								  .enabled = head_enabled,
								  .current_mode = head_current,
								  .position = head_position,
								  .transform = head_transform,
								  .scale = head_scale,
								  .finished = head_finished};
static void manager_head(void *d, struct zwlr_output_manager_v1 *m,
			 struct zwlr_output_head_v1 *head) {
	(void)d;
	(void)m;
	if (head_count >= 8) {
		abort();
	}
	heads[head_count].head = head;
	zwlr_output_head_v1_add_listener(head, &head_listener, &heads[head_count++]);
}
static void manager_done(void *d, struct zwlr_output_manager_v1 *m, uint32_t serial) {
	(void)d;
	(void)m;
	output_serial = serial;
}
static void manager_finished(void *d, struct zwlr_output_manager_v1 *m) {
	(void)d;
	(void)m;
}
static const struct zwlr_output_manager_v1_listener output_manager_listener = {
    .head = manager_head, .done = manager_done, .finished = manager_finished};
static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	(void)data;
	(void)version;

	printf("global %s %u\n", interface, version);
	if (strcmp(interface, "zwp_linux_dmabuf_v1") == 0) {
		dmabuf_count++;
	}
	if (strcmp(interface, "zwp_relative_pointer_manager_v1") == 0) {
		relative_count++;
	}
#define BIND(n, obj, ver)                                                                          \
	if (strcmp(interface, n##_interface.name) == 0) {                                          \
		(obj) = wl_registry_bind(registry, name, &n##_interface, (ver));                   \
		return;                                                                            \
	}
	if (!strcmp(interface, "zwlr_foreign_toplevel_manager_v1")) {
		foreign_manager = wl_registry_bind(registry, name,
						   &zwlr_foreign_toplevel_manager_v1_interface, 3);
		zwlr_foreign_toplevel_manager_v1_add_listener(foreign_manager,
							      &foreign_manager_listener, NULL);
		return;
	}
	BIND(wl_subcompositor, subcompositor, 1)
	BIND(wp_viewporter, viewporter, 1)
	BIND(wp_fractional_scale_manager_v1, fractional_manager, 1)
	BIND(wp_single_pixel_buffer_manager_v1, pixel_manager, 1)
	BIND(wp_alpha_modifier_v1, alpha_manager, 1)
	BIND(zxdg_decoration_manager_v1, decoration_manager, 1)
	if (!strcmp(interface, "wp_presentation")) {
		presentation = wl_registry_bind(registry, name, &wp_presentation_interface, 1);
		wp_presentation_add_listener(presentation, &presentation_listener, NULL);
		return;
	}
	if (!strcmp(interface, "org_kde_kwin_server_decoration_manager")) {
		kde_manager = wl_registry_bind(
		    registry, name, &org_kde_kwin_server_decoration_manager_interface, 1);
		org_kde_kwin_server_decoration_manager_add_listener(kde_manager,
								    &kde_manager_listener, NULL);
		return;
	}
	BIND(zwlr_gamma_control_manager_v1, gamma_manager, 1)
	BIND(wp_cursor_shape_manager_v1, shape_manager, 1)
	BIND(zwp_input_method_manager_v2, ime_manager, 1)
	BIND(wp_tearing_control_manager_v1, tearing_manager, 1)
	if (!strcmp(interface, "ext_workspace_manager_v1")) {
		workspace_manager =
		    wl_registry_bind(registry, name, &ext_workspace_manager_v1_interface, 1);
		ext_workspace_manager_v1_add_listener(workspace_manager,
						      &workspace_manager_listener, NULL);
		return;
	}
	BIND(wp_fifo_manager_v1, fifo_manager, 1)
	BIND(wp_commit_timing_manager_v1, timing_manager, 1)
	BIND(wl_data_device_manager, data_manager, 3)
	BIND(xdg_toplevel_drag_manager_v1, toplevel_drag_manager, 1)
	BIND(ext_transient_seat_manager_v1, transient_manager, 1)
	BIND(xdg_activation_v1, activation_manager, 1)
	BIND(zwlr_layer_shell_v1, layer_manager, 5)
	BIND(zwp_text_input_manager_v3, text_manager, 1)
	BIND(zwlr_export_dmabuf_manager_v1, export_dmabuf, 1)
	if (!strcmp(interface, "wp_color_manager_v1")) {
		color_manager = wl_registry_bind(registry, name, &wp_color_manager_v1_interface, 1);
		wp_color_manager_v1_add_listener(color_manager, &color_listener, NULL);
		return;
	}
	if (!strcmp(interface, "wl_drm")) {
		legacy_drm = wl_registry_bind(registry, name, &wl_drm_interface, 2);
		wl_drm_add_listener(legacy_drm, &drm_listener, NULL);
		return;
	}
	if (strcmp(interface, "wl_seat") == 0 && seat == NULL) {
		seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
		wl_seat_add_listener(seat, &seat_listener, NULL);
		return;
	}
	if (strcmp(interface, "wl_output") == 0 && output == NULL) {
		output = wl_registry_bind(registry, name, &wl_output_interface, 1);
		wl_output_add_listener(output, &output_listener, NULL);
		return;
	}
	BIND(zwlr_data_control_manager_v1, wlr_control, 2)
	BIND(ext_data_control_manager_v1, control, 1)
	BIND(zwp_primary_selection_device_manager_v1, primary, 1)
	BIND(zwp_idle_inhibit_manager_v1, idle_manager, 1)
	BIND(zwlr_output_power_manager_v1, power_manager, 1)
	BIND(zxdg_exporter_v2, exporter, 1)
	BIND(zxdg_importer_v2, importer, 1)
	BIND(xdg_system_bell_v1, bell, 1)
	if (!strcmp(interface, "zwlr_output_manager_v1")) {
		output_manager =
		    wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, 1);
		zwlr_output_manager_v1_add_listener(output_manager, &output_manager_listener, NULL);
		return;
	}
	BIND(ext_idle_notifier_v1, idle_notifier, 1)
	if (!strcmp(interface, "xdg_toplevel_icon_manager_v1")) {
		icon_manager =
		    wl_registry_bind(registry, name, &xdg_toplevel_icon_manager_v1_interface, 1);
		xdg_toplevel_icon_manager_v1_add_listener(icon_manager, &icon_manager_listener,
							  NULL);
		return;
	}
	BIND(wp_content_type_manager_v1, content_manager, 1)
	BIND(xdg_wm_dialog_v1, dialog_manager, 1)
	BIND(zwp_keyboard_shortcuts_inhibit_manager_v1, shortcuts_manager, 1)
	BIND(zwp_virtual_keyboard_manager_v1, virtual_keyboard_manager, 1)
	BIND(zwlr_virtual_pointer_manager_v1, virtual_pointer_manager, 2)
	BIND(zwp_pointer_constraints_v1, constraints_manager, 1)
#undef BIND
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 6);
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static struct wl_buffer *make_buffer(int w, int h) {
	int stride = w * 4;
	int size = stride * h;

	int fd = memfd_create("shale-test-buffer", 0);
	ftruncate(fd, size);
	uint8_t *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	memset(data, 0x80, size);
	munmap(data, size);

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer =
	    wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

static struct wl_buffer *make_geometry_pattern(void) {
	const int width = 360, height = 240;
	const size_t bytes = (size_t)width * height * 4;
	int fd = memfd_create("shale-geometry-pattern", 0);
	assert(fd >= 0);
	int result_code = ftruncate(fd, (off_t)bytes);
	assert(result_code == 0);
	uint32_t *pixels = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	assert(pixels != MAP_FAILED);
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			/* Red and blue halves inside a green CSD margin. */
			pixels[y * width + x] = x < 20 || x >= 340 || y < 20 || y >= 220
						    ? 0xff00ff00
						: x < 180 ? 0xffff0000
							  : 0xff0000ff;
		}
	}
	munmap(pixels, bytes);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)bytes);
	struct wl_buffer *result =
	    wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return result;
}

static struct ext_data_control_offer_v1 *clipboard_offer, *control_primary_offer;
static struct zwp_primary_selection_offer_v1 *primary_offer;
static int power_state = -1;
static bool power_failed;
static char exported_handle[128];
static const char payload[] = "shale-wire-selection-payload";
static void idled(void *d, struct ext_idle_notification_v1 *n) {
	(void)d;
	(void)n;
	printf("idle-idled\n");
	fflush(stdout);
}
static void resumed(void *d, struct ext_idle_notification_v1 *n) {
	(void)d;
	(void)n;
	printf("idle-resumed\n");
	fflush(stdout);
}
static const struct ext_idle_notification_v1_listener idle_listener = {
    .idled = idled,
    .resumed = resumed,
};

static void source_send(void *d, struct ext_data_control_source_v1 *s, const char *mime,
			int32_t fd) {
	(void)d;
	(void)s;
	if (strcmp(mime, "text/plain") != 0 ||
	    write(fd, payload, sizeof(payload)) != (ssize_t)sizeof(payload)) {
		abort();
	}
	close(fd);
}
static void source_cancel(void *d, struct ext_data_control_source_v1 *s) {
	(void)d;
	(void)s;
}
static const struct ext_data_control_source_v1_listener source_listener = {
    .send = source_send,
    .cancelled = source_cancel,
};
static void offer_mime(void *d, struct ext_data_control_offer_v1 *o, const char *m) {
	(void)d;
	(void)o;
	(void)m;
}
static const struct ext_data_control_offer_v1_listener offer_listener = {
    .offer = offer_mime,
};
static void offer_new(void *d, struct ext_data_control_device_v1 *dev,
		      struct ext_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	ext_data_control_offer_v1_add_listener(offer, &offer_listener, NULL);
}
static void selection(void *d, struct ext_data_control_device_v1 *dev,
		      struct ext_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	if (clipboard_offer) {
		ext_data_control_offer_v1_destroy(clipboard_offer);
	}
	clipboard_offer = offer;
}
static void primary_selection(void *d, struct ext_data_control_device_v1 *dev,
			      struct ext_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	if (control_primary_offer) {
		ext_data_control_offer_v1_destroy(control_primary_offer);
	}
	control_primary_offer = offer;
}
static void finished(void *d, struct ext_data_control_device_v1 *dev) {
	(void)d;
	(void)dev;
	abort();
}
static const struct ext_data_control_device_v1_listener device_listener = {
    .data_offer = offer_new,
    .selection = selection,
    .finished = finished,
    .primary_selection = primary_selection,
};
static void wlr_source_send(void *d, struct zwlr_data_control_source_v1 *source, const char *mime,
			    int fd) {
	(void)source;
	source_send(d, NULL, mime, fd);
}
static void wlr_source_cancel(void *d, struct zwlr_data_control_source_v1 *source) {
	(void)d;
	(void)source;
}
static const struct zwlr_data_control_source_v1_listener wlr_source_listener = {
    .send = wlr_source_send, .cancelled = wlr_source_cancel};
static void wlr_mime(void *d, struct zwlr_data_control_offer_v1 *offer, const char *mime) {
	(void)d;
	(void)offer;
	(void)mime;
}
static const struct zwlr_data_control_offer_v1_listener wlr_offer_listener = {.offer = wlr_mime};
static void wlr_offer_new(void *d, struct zwlr_data_control_device_v1 *dev,
			  struct zwlr_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	zwlr_data_control_offer_v1_add_listener(offer, &wlr_offer_listener, NULL);
}
static void wlr_selection(void *d, struct zwlr_data_control_device_v1 *dev,
			  struct zwlr_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	if (wlr_offer) {
		zwlr_data_control_offer_v1_destroy(wlr_offer);
	}
	wlr_offer = offer;
}
static void wlr_primary(void *d, struct zwlr_data_control_device_v1 *dev,
			struct zwlr_data_control_offer_v1 *offer) {
	(void)d;
	(void)dev;
	if (offer) {
		zwlr_data_control_offer_v1_destroy(offer);
	}
}
static void wlr_finished(void *d, struct zwlr_data_control_device_v1 *dev) {
	(void)d;
	(void)dev;
	abort();
}
static const struct zwlr_data_control_device_v1_listener wlr_device_listener = {
    .data_offer = wlr_offer_new,
    .selection = wlr_selection,
    .finished = wlr_finished,
    .primary_selection = wlr_primary};
static void primary_mime(void *d, struct zwp_primary_selection_offer_v1 *o, const char *m) {
	(void)d;
	(void)o;
	(void)m;
}
static const struct zwp_primary_selection_offer_v1_listener primary_offer_listener = {
    .offer = primary_mime,
};
static void primary_new(void *d, struct zwp_primary_selection_device_v1 *dev,
			struct zwp_primary_selection_offer_v1 *offer) {
	(void)d;
	(void)dev;
	zwp_primary_selection_offer_v1_add_listener(offer, &primary_offer_listener, NULL);
}
static void primary_changed(void *d, struct zwp_primary_selection_device_v1 *dev,
			    struct zwp_primary_selection_offer_v1 *offer) {
	(void)d;
	(void)dev;
	if (primary_offer) {
		zwp_primary_selection_offer_v1_destroy(primary_offer);
	}
	primary_offer = offer;
}
static const struct zwp_primary_selection_device_v1_listener primary_device_listener = {
    .data_offer = primary_new,
    .selection = primary_changed,
};
static void power_mode(void *d, struct zwlr_output_power_v1 *p, uint32_t mode) {
	(void)d;
	(void)p;
	power_state = (int)mode;
}
static void power_fail(void *d, struct zwlr_output_power_v1 *p) {
	(void)d;
	(void)p;
	power_failed = true;
}
static const struct zwlr_output_power_v1_listener power_listener = {
    .mode = power_mode,
    .failed = power_fail,
};
static void handle_exported(void *d, struct zxdg_exported_v2 *e, const char *handle) {
	(void)d;
	(void)e;
	snprintf(exported_handle, sizeof(exported_handle), "%s", handle);
}
static const struct zxdg_exported_v2_listener export_listener = {
    .handle = handle_exported,
};
static bool import_destroyed;
static void handle_import_destroyed(void *d, struct zxdg_imported_v2 *i) {
	(void)d;
	(void)i;
	import_destroyed = true;
}
static const struct zxdg_imported_v2_listener import_listener = {
    .destroyed = handle_import_destroyed,
};
#define REQUIRE(c)                                                                                 \
	do {                                                                                       \
		if (!(c)) {                                                                        \
			fprintf(stderr, "desktop protocols: %s at %d\n", #c, __LINE__);            \
			return 1;                                                                  \
		}                                                                                  \
	} while (0)
/* Moves the pointer over the grid, up to 50 passes, until `done` holds. A scale animation
 * takes input only where its rest and animated boxes overlap, so one pass can end too early. */
#define SCAN_POINTER_UNTIL(display, vp, time, x0, y0, y1, done)                                    \
	for (int pass_ = 0; pass_ < 50 && !(done); pass_++)                                        \
		for (uint32_t y_ = (y0); y_ < (y1) && !(done); y_ += 64)                           \
			for (uint32_t x_ = (x0); x_ < 2560 && !(done); x_ += 64) {                 \
				zwlr_virtual_pointer_v1_motion_absolute(vp, time, x_, y_, 2560,    \
									720);                      \
				zwlr_virtual_pointer_v1_frame(vp);                                 \
				REQUIRE(wl_display_roundtrip(display) >= 0);                       \
			}
static int transfer(struct wl_display *display, bool use_primary) {
	int fds[2];
	REQUIRE(pipe2(fds, O_CLOEXEC | O_NONBLOCK) == 0);
	if (use_primary) {
		REQUIRE(primary_offer != NULL);
		zwp_primary_selection_offer_v1_receive(primary_offer, "text/plain", fds[1]);
	} else {
		REQUIRE(clipboard_offer != NULL);
		ext_data_control_offer_v1_receive(clipboard_offer, "text/plain", fds[1]);
	}
	close(fds[1]);
	REQUIRE(wl_display_roundtrip(display) >= 0);
	REQUIRE(wl_display_roundtrip(display) >= 0);
	/* An X11 owner answers later than the two roundtrips. */
	struct pollfd ready = {.fd = fds[0], .events = POLLIN};
	REQUIRE(poll(&ready, 1, 5000) == 1);
	char data[sizeof(payload)] = {0};
	REQUIRE(read(fds[0], data, sizeof(data)) == sizeof(payload));
	close(fds[0]);
	REQUIRE(memcmp(data, payload, sizeof(payload)) == 0);
	return 0;
}

static int configuration_result;
static void config_succeeded(void *d, struct zwlr_output_configuration_v1 *c) {
	(void)d;
	(void)c;
	configuration_result = 1;
}
static void config_failed(void *d, struct zwlr_output_configuration_v1 *c) {
	(void)d;
	(void)c;
	configuration_result = -1;
}
static void config_cancelled(void *d, struct zwlr_output_configuration_v1 *c) {
	(void)d;
	(void)c;
	configuration_result = -2;
}
static const struct zwlr_output_configuration_v1_listener config_listener = {
    .succeeded = config_succeeded, .failed = config_failed, .cancelled = config_cancelled};
static int configure_scale(struct wl_display *display, double scale, bool apply, int expected) {
	REQUIRE(output_manager && head_count);
	REQUIRE(wl_display_roundtrip(display) >= 0);
	struct zwlr_output_configuration_v1 *config =
	    zwlr_output_manager_v1_create_configuration(output_manager, output_serial);
	zwlr_output_configuration_v1_add_listener(config, &config_listener, NULL);
	for (size_t i = 0; i < head_count; i++) {
		struct head_info *h = &heads[i];
		if (!h->enabled) {
			zwlr_output_configuration_v1_disable_head(config, h->head);
			continue;
		}
		struct zwlr_output_configuration_head_v1 *ch =
		    zwlr_output_configuration_v1_enable_head(config, h->head);
		if (h->mode != NULL) {
			zwlr_output_configuration_head_v1_set_mode(ch, h->mode);
		} else { /* a headless output has no list of modes */
			zwlr_output_configuration_head_v1_set_custom_mode(ch, 1280, 720, 0);
		}
		zwlr_output_configuration_head_v1_set_position(ch, h->x, h->y);
		zwlr_output_configuration_head_v1_set_transform(ch, h->transform);
		zwlr_output_configuration_head_v1_set_scale(ch, i == 0 ? wl_fixed_from_double(scale)
								       : h->scale);
	}
	configuration_result = 0;
	if (apply) {
		zwlr_output_configuration_v1_apply(config);
	} else {
		zwlr_output_configuration_v1_test(config);
	}
	while (!configuration_result) {
		REQUIRE(wl_display_roundtrip(display) >= 0);
	}
	REQUIRE(configuration_result == expected);
	zwlr_output_configuration_v1_destroy(config);
	return 0;
}
static int run_ime(struct wl_display *display) {
	REQUIRE(ime_manager);
	struct zwp_input_method_v2 *method =
	    zwp_input_method_manager_v2_get_input_method(ime_manager, seat);
	zwp_input_method_v2_add_listener(method, &ime_listener, NULL);
	struct zwp_input_method_v2 *duplicate =
	    zwp_input_method_manager_v2_get_input_method(ime_manager, seat);
	zwp_input_method_v2_add_listener(duplicate, &ime_listener, NULL);
	struct zwp_input_method_keyboard_grab_v2 *grab = zwp_input_method_v2_grab_keyboard(method);
	zwp_input_method_keyboard_grab_v2_add_listener(grab, &ime_grab_listener, NULL);
	struct wl_surface *popup_surface = wl_compositor_create_surface(compositor);
	struct zwp_input_popup_surface_v2 *popup =
	    zwp_input_method_v2_get_input_popup_surface(method, popup_surface);
	zwp_input_popup_surface_v2_add_listener(popup, &ime_popup_listener, NULL);
	struct wl_buffer *buffer = make_buffer(100, 100);
	wl_surface_attach(popup_surface, buffer, 0, 0);
	wl_surface_commit(popup_surface);
	REQUIRE(wl_display_roundtrip(display) >= 0 && ime_duplicate_denied);
	zwp_input_method_v2_destroy(duplicate);
	puts("ime-ready");
	fflush(stdout);
	while (wl_display_dispatch(display) >= 0) {
	}
	return 0;
}
int main(void) {
	struct wl_display *display = wl_display_connect(NULL);
	REQUIRE(display != NULL);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	REQUIRE(wl_display_roundtrip(display) >= 0);
	REQUIRE(compositor && wm_base && shm && seat && output);
	if (getenv("SHALE_IME_TEST")) {
		return run_ime(display);
	}
	struct ext_data_control_device_v1 *device = NULL;
	if (control) {
		device = ext_data_control_manager_v1_get_data_device(control, seat);
		ext_data_control_device_v1_add_listener(device, &device_listener, NULL);
	}
	if (primary) {
		struct zwp_primary_selection_device_v1 *primary_device =
		    zwp_primary_selection_device_manager_v1_get_device(primary, seat);
		zwp_primary_selection_device_v1_add_listener(primary_device,
							     &primary_device_listener, NULL);
	}
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, surface);
	xdg_surface_add_listener(xdg_surface, &xdg_surface_listener, NULL);
	struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
	xdg_toplevel_add_listener(toplevel, &xdg_toplevel_listener, NULL);
	/* Real applications have a decoration object, so this client has one in every case. */
	REQUIRE(decoration_manager);
	struct zxdg_toplevel_decoration_v1 *initial_decoration =
	    zxdg_decoration_manager_v1_get_toplevel_decoration(decoration_manager, toplevel);
	zxdg_toplevel_decoration_v1_add_listener(initial_decoration, &decoration_listener, NULL);
	zxdg_toplevel_decoration_v1_set_mode(initial_decoration,
					     ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
	if (getenv("SHALE_NONMODAL_DIALOG")) {
		REQUIRE(dialog_manager);
		test_dialog = xdg_wm_dialog_v1_get_xdg_dialog(dialog_manager, toplevel);
	}
	xdg_toplevel_set_app_id(toplevel, "desktop-protocol-test");
	if (getenv("SHALE_INITIAL_FULLSCREEN")) {
		xdg_toplevel_set_fullscreen(toplevel, output);
	}
	if (getenv("SHALE_INITIAL_MAXIMIZED")) {
		xdg_toplevel_set_maximized(toplevel);
	}
	wl_surface_commit(surface);
	while (!configured) {
		REQUIRE(wl_display_dispatch(display) >= 0);
	}
	struct wl_buffer *buffer = make_buffer(100, 100);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, 100, 100);
	wl_surface_commit(surface);
	REQUIRE(wl_display_roundtrip(display) >= 0);
	struct zwlr_output_power_v1 *power = NULL;
	if (power_manager) {
		power = zwlr_output_power_manager_v1_get_output_power(power_manager, output);
		zwlr_output_power_v1_add_listener(power, &power_listener, NULL);
	}
	struct zwp_idle_inhibitor_v1 *inhibitor = NULL;
	printf("ready\n");
	fflush(stdout);
	char command[128];
	while (running) {
		struct pollfd fds[] = {{.fd = 0, .events = POLLIN},
				       {.fd = wl_display_get_fd(display), .events = POLLIN}};
		REQUIRE(wl_display_dispatch_pending(display) >= 0);
		REQUIRE(wl_display_flush(display) >= 0);
		REQUIRE(poll(fds, 2, -1) >= 0);
		if (fds[1].revents & POLLIN) {
			REQUIRE(wl_display_dispatch(display) >= 0);
		}
		if (!(fds[0].revents & POLLIN)) {
			continue;
		}
		if (!fgets(command, sizeof(command), stdin)) {
			break;
		}
		if (!strcmp(command, "gamma\n")) {
			REQUIRE(gamma_manager);
			struct zwlr_gamma_control_v1 *gamma =
			    zwlr_gamma_control_manager_v1_get_gamma_control(gamma_manager, output);
			zwlr_gamma_control_v1_add_listener(gamma, &gamma_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			/* A backend without a gamma LUT must report failure,
			 * not an inert object. */
			REQUIRE(gamma_failed && gamma_size == 0);
			zwlr_gamma_control_v1_destroy(gamma);
		} else if (!strcmp(command, "wlr-clipboard\n")) {
			REQUIRE(wlr_control);
			struct zwlr_data_control_device_v1 *wlr_device =
			    zwlr_data_control_manager_v1_get_data_device(wlr_control, seat);
			zwlr_data_control_device_v1_add_listener(wlr_device, &wlr_device_listener,
								 NULL);
			struct zwlr_data_control_source_v1 *wlr_source =
			    zwlr_data_control_manager_v1_create_data_source(wlr_control);
			zwlr_data_control_source_v1_add_listener(wlr_source, &wlr_source_listener,
								 NULL);
			zwlr_data_control_source_v1_offer(wlr_source, "text/plain");
			zwlr_data_control_device_v1_set_selection(wlr_device, wlr_source);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wlr_offer);
			int pipe_fds[2];
			REQUIRE(pipe2(pipe_fds, O_CLOEXEC | O_NONBLOCK) == 0);
			zwlr_data_control_offer_v1_receive(wlr_offer, "text/plain", pipe_fds[1]);
			close(pipe_fds[1]);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			char bytes[sizeof(payload)];
			REQUIRE(read(pipe_fds[0], bytes, sizeof(bytes)) == sizeof(bytes));
			close(pipe_fds[0]);
			REQUIRE(!memcmp(bytes, payload, sizeof(bytes)));
			zwlr_data_control_source_v1_destroy(wlr_source);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wlr_offer == NULL);
			zwlr_data_control_device_v1_destroy(wlr_device);
		} else if (!strcmp(command, "clipboard\n") || !strcmp(command, "primary\n")) {
			REQUIRE(control && device);
			bool test_primary = !strcmp(command, "primary\n");
			if (test_primary) {
				REQUIRE(primary);
			}
			struct ext_data_control_source_v1 *clip =
			    ext_data_control_manager_v1_create_data_source(control);
			struct ext_data_control_source_v1 *prim =
			    ext_data_control_manager_v1_create_data_source(control);
			ext_data_control_source_v1_add_listener(clip, &source_listener, NULL);
			ext_data_control_source_v1_add_listener(prim, &source_listener, NULL);
			ext_data_control_source_v1_offer(clip, "text/plain");
			ext_data_control_source_v1_offer(prim, "text/plain");
			ext_data_control_device_v1_set_selection(device, clip);
			if (test_primary) {
				ext_data_control_device_v1_set_primary_selection(device, prim);
			}
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(transfer(display, false) == 0);
			if (test_primary) {
				REQUIRE(transfer(display, true) == 0);
			}
		} else if (!strcmp(command, "clipboard-read\n")) {
			REQUIRE(device);
			for (int i = 0; i < 500 && !clipboard_offer; i++) {
				usleep(10000);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			}
			REQUIRE(transfer(display, false) == 0);
		} else if (!strcmp(command, "inhibit\n")) {
			REQUIRE(idle_manager && inhibitor == NULL);
			inhibitor =
			    zwp_idle_inhibit_manager_v1_create_inhibitor(idle_manager, surface);
		} else if (!strcmp(command, "watchidle\n")) {
			REQUIRE(idle_notifier && notification == NULL);
			notification =
			    ext_idle_notifier_v1_get_idle_notification(idle_notifier, 300, seat);
			ext_idle_notification_v1_add_listener(notification, &idle_listener, NULL);
		} else if (!strcmp(command, "uninhibit\n")) {
			REQUIRE(inhibitor != NULL);
			zwp_idle_inhibitor_v1_destroy(inhibitor);
			inhibitor = NULL;
		} else if (!strcmp(command, "fullscreen\n")) {
			xdg_toplevel_set_fullscreen(toplevel, NULL);
		} else if (!strcmp(command, "unfullscreen\n")) {
			xdg_toplevel_unset_fullscreen(toplevel);
		} else if (!strcmp(command, "off\n") || !strcmp(command, "on\n")) {
			REQUIRE(power);
			bool on = command[1] == 'n';
			zwlr_output_power_v1_set_mode(power, on ? ZWLR_OUTPUT_POWER_V1_MODE_ON
								: ZWLR_OUTPUT_POWER_V1_MODE_OFF);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			/* Power-off completes after the compositor fades to
			 * black. */
			for (int i = 0; i < 200 && !power_failed && power_state != (int)on; i++) {
				usleep(10000);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			}
			REQUIRE(!power_failed && power_state == (int)on);

		} else if (!strcmp(command, "subsurface\n")) {
			REQUIRE(subcompositor);
			struct wl_surface *child_surface = wl_compositor_create_surface(compositor);
			struct wl_subsurface *sub =
			    wl_subcompositor_get_subsurface(subcompositor, child_surface, surface);
			struct wl_buffer *child_buffer = make_buffer(20, 20);
			wl_subsurface_set_position(sub, 10, 10);
			wl_surface_attach(child_surface, child_buffer, 0, 0);
			wl_surface_commit(child_surface);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_subsurface_set_desync(sub);
			wl_subsurface_place_above(sub, surface);
			wl_surface_commit(child_surface);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_subsurface_destroy(sub);
			wl_surface_destroy(child_surface);
			wl_buffer_destroy(child_buffer);
		} else if (!strcmp(command, "viewport\n")) {
			REQUIRE(viewporter);
			struct wp_viewport *viewport =
			    wp_viewporter_get_viewport(viewporter, surface);
			wp_viewport_set_source(viewport, wl_fixed_from_int(10),
					       wl_fixed_from_int(10), wl_fixed_from_int(80),
					       wl_fixed_from_int(80));
			wp_viewport_set_destination(viewport, 100, 100);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			// gpui at a fractional scale: a buffer scale of 2, an odd-sized buffer and
			// a destination but no source. The buffer scale has no effect on the size
			// then.
			struct wl_buffer *odd = make_buffer(101, 101);
			wp_viewport_set_source(viewport, wl_fixed_from_int(-1),
					       wl_fixed_from_int(-1), wl_fixed_from_int(-1),
					       wl_fixed_from_int(-1));
			wl_surface_set_buffer_scale(surface, 2);
			wl_surface_attach(surface, odd, 0, 0);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_surface_set_buffer_scale(surface, 1);
			wp_viewport_destroy(viewport);
			wl_surface_commit(surface);
		} else if (!strcmp(command, "fractional-scale\n")) {
			REQUIRE(fractional_manager);
			struct wp_fractional_scale_v1 *scale =
			    wp_fractional_scale_manager_v1_get_fractional_scale(fractional_manager,
										surface);
			wp_fractional_scale_v1_add_listener(scale, &scale_listener, NULL);
			wl_surface_damage(surface, 0, 0, 100, 100);
			wl_surface_commit(surface);
			for (int i = 0; i < 100 && !preferred_scale; i++) {
				REQUIRE(wl_display_roundtrip(display) >= 0);
				usleep(10000);
			}
			REQUIRE(preferred_scale >= 60);
			printf("preferred-scale=%u\n", preferred_scale);
			fflush(stdout);
			wp_fractional_scale_v1_destroy(scale);
		} else if (!strcmp(command, "single-pixel\n")) {
			REQUIRE(pixel_manager && viewporter);
			struct wl_buffer *pixel =
			    wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(
				pixel_manager, UINT32_MAX, 0, 0, UINT32_MAX);
			struct wp_viewport *viewport =
			    wp_viewporter_get_viewport(viewporter, surface);
			wp_viewport_set_destination(viewport, 100, 100);
			wl_surface_attach(surface, pixel, 0, 0);
			wl_surface_damage(surface, 0, 0, 100, 100);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_surface_attach(surface, buffer, 0, 0);
			wp_viewport_destroy(viewport);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_buffer_destroy(pixel);
		} else if (!strcmp(command, "alpha\n")) {
			REQUIRE(alpha_manager);
			struct wp_alpha_modifier_surface_v1 *alpha =
			    wp_alpha_modifier_v1_get_surface(alpha_manager, surface);
			wp_alpha_modifier_surface_v1_set_multiplier(alpha, UINT32_MAX / 2);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wp_alpha_modifier_surface_v1_destroy(alpha);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
		} else if (!strcmp(command, "presentation\n")) {
			REQUIRE(presentation);
			struct wp_presentation_feedback *feedback =
			    wp_presentation_feedback(presentation, surface);
			wp_presentation_feedback_add_listener(feedback, &feedback_listener, NULL);
			wl_surface_damage(surface, 0, 0, 100, 100);
			wl_surface_commit(surface);
			for (int i = 0; i < 100 && !feedback_done; i++) {
				REQUIRE(wl_display_roundtrip(display) >= 0);
				usleep(10000);
			}
			REQUIRE(feedback_done && feedback_presented);
			wp_presentation_feedback_destroy(feedback);
		} else if (!strcmp(command, "decoration\n")) {
			REQUIRE(initial_decoration);
			REQUIRE(decoration_mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
			zxdg_toplevel_decoration_v1_set_mode(
			    initial_decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(decoration_mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
			zxdg_toplevel_decoration_v1_destroy(initial_decoration);
			initial_decoration = NULL;
		} else if (!strcmp(command, "kde-decoration\n")) {
			REQUIRE(kde_manager);
			REQUIRE(kde_mode == ORG_KDE_KWIN_SERVER_DECORATION_MANAGER_MODE_SERVER);
			struct org_kde_kwin_server_decoration *decoration =
			    org_kde_kwin_server_decoration_manager_create(kde_manager, surface);
			org_kde_kwin_server_decoration_add_listener(decoration, &kde_listener,
								    NULL);
			org_kde_kwin_server_decoration_request_mode(
			    decoration, ORG_KDE_KWIN_SERVER_DECORATION_MODE_CLIENT);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(kde_mode == ORG_KDE_KWIN_SERVER_DECORATION_MODE_SERVER);
			org_kde_kwin_server_decoration_release(decoration);
		} else if (!strcmp(command, "foreign-parent\n")) {
			REQUIRE(foreign_manager);
			struct wl_surface *child_surface = wl_compositor_create_surface(compositor);
			struct xdg_surface *child_xdg =
			    xdg_wm_base_get_xdg_surface(wm_base, child_surface);
			bool child_configured = false;
			xdg_surface_add_listener(child_xdg, &xdg_surface_listener,
						 &child_configured);
			struct xdg_toplevel *child_top = xdg_surface_get_toplevel(child_xdg);
			xdg_toplevel_add_listener(child_top, &xdg_toplevel_listener, NULL);
			xdg_toplevel_set_parent(child_top, toplevel);
			wl_surface_commit(child_surface);
			while (!child_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			struct wl_buffer *child_buffer = make_buffer(100, 100);
			wl_surface_attach(child_surface, child_buffer, 0, 0);
			wl_surface_commit(child_surface);
			for (int i = 0; i < 100 && !foreign_has_parent; i++) {
				REQUIRE(wl_display_roundtrip(display) >= 0);
				usleep(1000);
			}
			REQUIRE(foreign_has_parent);
			unsigned parent_events = foreign_parent_events;
			xdg_toplevel_set_parent(child_top, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(!foreign_has_parent && foreign_parent_events > parent_events);
			xdg_toplevel_destroy(child_top);
			xdg_surface_destroy(child_xdg);
			wl_surface_destroy(child_surface);
			wl_buffer_destroy(child_buffer);
		} else if (!strcmp(command, "foreign-idle\n")) {
			/* Rendering frames with no window changes must not
			 * re-send foreign-toplevel title/app_id/done. */
			REQUIRE(foreign_manager && foreign_handle);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			unsigned titles = foreign_title_events, app_ids = foreign_app_id_events,
				 dones = foreign_done_events;
			for (int round = 0; round < 2; round++) {
				for (int i = 0; i < 30; i++) {
					struct pacing_frame frame = {0};
					struct wl_callback *cb = wl_surface_frame(surface);
					wl_callback_add_listener(cb, &pacing_frame_listener,
								 &frame);
					wl_surface_attach(surface, buffer, 0, 0);
					wl_surface_damage(surface, 0, 0, 100, 100);
					wl_surface_commit(surface);
					while (!frame.done) {
						REQUIRE(wl_display_dispatch(display) >= 0);
					}
				}
				REQUIRE(wl_display_roundtrip(display) >= 0);
				printf("foreign-idle: round %d title=%u "
				       "app_id=%u done=%u over 30 frames\n",
				       round, foreign_title_events - titles,
				       foreign_app_id_events - app_ids,
				       foreign_done_events - dones);
				REQUIRE(foreign_title_events == titles &&
					foreign_app_id_events == app_ids &&
					foreign_done_events == dones);
				if (round > 0) {
					break;
				}
				/* A real title change is still reported,
				 * exactly once. */
				xdg_toplevel_set_title(toplevel, "foreign-idle-title");
				wl_surface_commit(surface);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				REQUIRE(foreign_title_events == titles + 1 &&
					foreign_app_id_events == app_ids &&
					foreign_done_events > dones);
				titles = foreign_title_events;
				dones = foreign_done_events;
			}
		} else if (!strcmp(command, "foreign-activate\n")) {
			REQUIRE(foreign_manager && foreign_handle);
			zwlr_foreign_toplevel_handle_v1_activate(foreign_handle, seat);
			REQUIRE(wl_display_roundtrip(display) >= 0);
		} else if (!strcmp(command, "foreign-controls\n")) {
			REQUIRE(foreign_manager && foreign_handle);
			zwlr_foreign_toplevel_handle_v1_set_maximized(foreign_handle);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(foreign_states &
				(1u << ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED));
			REQUIRE(window_maximized);
			zwlr_foreign_toplevel_handle_v1_unset_maximized(foreign_handle);
			zwlr_foreign_toplevel_handle_v1_set_minimized(foreign_handle);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(foreign_states &
				(1u << ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED));
			zwlr_foreign_toplevel_handle_v1_activate(foreign_handle, seat);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(!(foreign_states &
				  (1u << ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED)));
			zwlr_foreign_toplevel_handle_v1_set_fullscreen(foreign_handle, output);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(fullscreen &&
				(foreign_states &
				 (1u << ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_FULLSCREEN)));
			zwlr_foreign_toplevel_handle_v1_unset_fullscreen(foreign_handle);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(!fullscreen);
		} else if (!strcmp(command, "foreign\n")) {
			REQUIRE(exporter && importer);
			struct zxdg_exported_v2 *e =
			    zxdg_exporter_v2_export_toplevel(exporter, surface);
			zxdg_exported_v2_add_listener(e, &export_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(exported_handle[0]);
			struct zxdg_imported_v2 *i =
			    zxdg_importer_v2_import_toplevel(importer, exported_handle);
			zxdg_imported_v2_add_listener(i, &import_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(!import_destroyed);
			zxdg_exported_v2_destroy(e);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(import_destroyed);
			zxdg_imported_v2_destroy(i);
		} else if (!strcmp(command, "bell\n")) {
			REQUIRE(bell);
			xdg_system_bell_v1_ring(bell, surface);
		} else if (!strcmp(command, "virtual-pointer\n") ||
			   !strcmp(command, "cursor-shape\n") || !strcmp(command, "drag-drop\n") ||
			   !strcmp(command, "drag-invalid\n") ||
			   !strcmp(command, "toplevel-drag\n") ||
			   !strcmp(command, "toplevel-drag-drop\n") ||
			   !strcmp(command, "toplevel-drag-refused\n") ||
			   !strcmp(command, "toplevel-drag-cancel\n")) {
			bool refused = !strcmp(command, "toplevel-drag-refused\n");
			bool cancels = refused || !strcmp(command, "drag-invalid\n") ||
				       !strcmp(command, "toplevel-drag-cancel\n");
			REQUIRE(virtual_pointer_manager);
			unsigned enters = pointer_enters, buttons = pointer_buttons;
			struct zwlr_virtual_pointer_v1 *virtual =
			    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				virtual_pointer_manager, seat);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			struct wl_pointer *pointer = wl_seat_get_pointer(seat);
			wl_pointer_add_listener(pointer, &pointer_listener, NULL);
			/* HEADLESS-1 occupies the right half of the test
			 * layout. The test client's small committed surface
			 * sits at its origin. */
			for (uint32_t y = 20; y < 720 && pointer_enters == enters; y += 64) {
				for (uint32_t x = 20; x < 2560 && pointer_enters == enters;
				     x += 64) {
					zwlr_virtual_pointer_v1_motion_absolute(virtual, 1, x, y,
										2560, 720);
					zwlr_virtual_pointer_v1_frame(virtual);
					REQUIRE(wl_display_roundtrip(display) >= 0);
				}
			}
			if (!strcmp(command, "cursor-shape\n")) {
				REQUIRE(shape_manager && pointer_enter_serial);
				struct wp_cursor_shape_device_v1 *shape_device =
				    wp_cursor_shape_manager_v1_get_pointer(shape_manager, pointer);
				wp_cursor_shape_device_v1_set_shape(
				    shape_device, pointer_enter_serial,
				    WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				wp_cursor_shape_device_v1_destroy(shape_device);
			}
			bool is_drag = strcmp(command, "virtual-pointer\n") != 0 &&
				       strcmp(command, "cursor-shape\n") != 0;
			struct wl_data_source *source = NULL;
			struct xdg_toplevel_drag_v1 *top_drag = NULL;
			struct wl_surface *target_surface = NULL;
			struct xdg_surface *target_xdg = NULL;
			struct xdg_toplevel *target_top = NULL;
			struct wl_buffer *target_buffer = NULL;
			zwlr_virtual_pointer_v1_button(virtual, 2, 272,
						       WL_POINTER_BUTTON_STATE_PRESSED);
			zwlr_virtual_pointer_v1_frame(virtual);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			if (is_drag) {
				REQUIRE(data_manager && pointer_press_serial);
				data_device =
				    wl_data_device_manager_get_data_device(data_manager, seat);
				wl_data_device_add_listener(data_device, &drag_device_listener,
							    NULL);
				source = wl_data_device_manager_create_data_source(data_manager);
				wl_data_source_add_listener(source, &drag_source_listener, NULL);
				wl_data_source_offer(source, "text/plain");
				wl_data_source_set_actions(source,
							   WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
				if (!strncmp(command, "toplevel-drag", 13)) {
					REQUIRE(toplevel_drag_manager);
					top_drag =
					    xdg_toplevel_drag_manager_v1_get_xdg_toplevel_drag(
						toplevel_drag_manager, source);
					xdg_toplevel_drag_v1_attach(top_drag, toplevel, 8, 8);
				}
				if (top_drag && !cancels) {
					target_surface = wl_compositor_create_surface(compositor);
					target_xdg =
					    xdg_wm_base_get_xdg_surface(wm_base, target_surface);
					xdg_surface_add_listener(target_xdg, &xdg_surface_listener,
								 NULL);
					target_top = xdg_surface_get_toplevel(target_xdg);
					xdg_toplevel_add_listener(target_top,
								  &xdg_toplevel_listener, NULL);
					xdg_toplevel_set_app_id(target_top, "drag-target");
					configured = false;
					wl_surface_commit(target_surface);
					while (!configured) {
						REQUIRE(wl_display_dispatch(display) >= 0);
					}
					target_buffer = make_buffer(100, 100);
					wl_surface_attach(target_surface, target_buffer, 0, 0);
					wl_surface_commit(target_surface);
					REQUIRE(wl_display_roundtrip(display) >= 0);
				}
				wl_data_device_start_drag(
				    data_device, source, surface, NULL,
				    !strcmp(command, "drag-invalid\n") ? 0 : pointer_press_serial);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				zwlr_virtual_pointer_v1_motion(virtual, 3, wl_fixed_from_int(1), 0);
				zwlr_virtual_pointer_v1_frame(virtual);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			}
			bool holds = top_drag && strcmp(command, "toplevel-drag\n") != 0;
			if (holds) {
				printf("held %s", command);
				fflush(stdout);
				/* The same command again goes on with the drag. */
				REQUIRE(fgets(command, sizeof(command), stdin));
				drag_enters = 0;
				drag_dropped = drag_drop_performed = false;
				drag_cancelled = drag_finished = false;
			}
			if (top_drag && cancels) {
				if (!refused) {
					wl_data_source_destroy(source);
					source = NULL;
				}
				zwlr_virtual_pointer_v1_motion_absolute(virtual, 3, 20, 20, 2560,
									720);
				zwlr_virtual_pointer_v1_frame(virtual);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			} else if (top_drag) {
				/* Floating the dragged window reflows drag-target with a geometry
				 * animation. Until it ends, only its rest content takes input, and
				 * one pass can end first (shale-emq), so scan again until the drag
				 * enters. */
				SCAN_POINTER_UNTIL(display, virtual, 3, 20, 20, 720, drag_enters);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			}
			zwlr_virtual_pointer_v1_button(virtual, 4, 272,
						       WL_POINTER_BUTTON_STATE_RELEASED);
			zwlr_virtual_pointer_v1_frame(virtual);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			if (is_drag && cancels) {
				REQUIRE((drag_cancelled || !source) && !drag_enters &&
					!drag_dropped && drag_drop_performed == refused);
			} else if (is_drag) {
				printf("drag: enters=%u drop=%d performed=%d "
				       "cancelled=%d\n",
				       drag_enters, drag_dropped, drag_drop_performed,
				       drag_cancelled);
				fflush(stdout);
				REQUIRE(drag_enters && drag_dropped && drag_drop_performed &&
					!drag_cancelled && drag_offer);
				int drag_fds[2];
				REQUIRE(pipe2(drag_fds, O_CLOEXEC | O_NONBLOCK) == 0);
				wl_data_offer_receive(drag_offer, "text/plain", drag_fds[1]);
				close(drag_fds[1]);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				char bytes[64] = {0};
				REQUIRE(read(drag_fds[0], bytes, sizeof(bytes)) ==
					sizeof("shale drag payload"));
				close(drag_fds[0]);
				REQUIRE(!strcmp(bytes, "shale drag payload"));
				wl_data_offer_finish(drag_offer);
				REQUIRE(wl_display_roundtrip(display) >= 0 && drag_finished);
				wl_data_offer_destroy(drag_offer);
				/* The focus came back from the target in the drag. */
				REQUIRE(!holds || keyboard_focused_surface == surface);
			}
			if (top_drag) {
				xdg_toplevel_drag_v1_destroy(top_drag);
			}
			if (target_top) {
				xdg_toplevel_destroy(target_top);
				xdg_surface_destroy(target_xdg);
				wl_surface_destroy(target_surface);
				wl_buffer_destroy(target_buffer);
			}
			if (source) {
				wl_data_source_destroy(source);
			}
			if (is_drag) {
				wl_data_device_release(data_device);
			}
			REQUIRE(pointer_enters > enters && pointer_buttons >= buttons + 1);
			if (!is_drag) {
				REQUIRE(pointer_buttons == buttons + 2);
			}
			zwlr_virtual_pointer_v1_destroy(virtual);
		} else if (!strcmp(command, "virtual-keyboard\n") ||
			   !strcmp(command, "keyboard-keepalive\n") ||
			   !strcmp(command, "ime-keyboard\n") || !strcmp(command, "shortcuts\n")) {
			REQUIRE(virtual_keyboard_manager);
			struct zwp_keyboard_shortcuts_inhibitor_v1 *shortcut_inhibitor = NULL;
			if (!strcmp(command, "shortcuts\n")) {
				REQUIRE(shortcuts_manager);
				shortcut_inhibitor =
				    zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(
					shortcuts_manager, surface, seat);
				zwp_keyboard_shortcuts_inhibitor_v1_add_listener(
				    shortcut_inhibitor, &shortcuts_listener, NULL);
				REQUIRE(wl_display_roundtrip(display) >= 0 && shortcuts_active);
			}
			struct zwp_virtual_keyboard_v1 *virtual =
			    zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
				virtual_keyboard_manager, seat);
			struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
			REQUIRE(context);
			struct xkb_rule_names names = {.layout = "us"};
			struct xkb_keymap *keymap =
			    xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
			REQUIRE(keymap);
			uint32_t escape_mods =
			    (1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_CTRL)) |
			    (1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_ALT));
			char *text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
			REQUIRE(text);
			size_t size = strlen(text) + 1;
			int fd = memfd_create("virtual-keymap", MFD_CLOEXEC);
			REQUIRE(fd >= 0 && write(fd, text, size) == (ssize_t)size);
			zwp_virtual_keyboard_v1_keymap(virtual, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1,
						       fd, size);
			close(fd);
			free(text);
			xkb_keymap_unref(keymap);
			xkb_context_unref(context);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			struct wl_keyboard *keyboard = wl_seat_get_keyboard(seat);
			wl_keyboard_add_listener(keyboard, &keyboard_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			unsigned keys = keyboard_keys;
			zwp_virtual_keyboard_v1_modifiers(virtual, 0, 0, 0, 0);
			zwp_virtual_keyboard_v1_key(virtual, 100, 30,
						    WL_KEYBOARD_KEY_STATE_PRESSED);
			zwp_virtual_keyboard_v1_key(virtual, 101, 30,
						    WL_KEYBOARD_KEY_STATE_RELEASED);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(keyboard_maps > 0 &&
				keyboard_keys ==
				    keys + (!strcmp(command, "ime-keyboard\n") ? 0 : 2));
			if (shortcut_inhibitor) {
				unsigned inactive = shortcuts_inactive;
				zwp_virtual_keyboard_v1_modifiers(virtual, escape_mods, 0, 0, 0);
				zwp_virtual_keyboard_v1_key(virtual, 102, 1,
							    WL_KEYBOARD_KEY_STATE_PRESSED);
				zwp_virtual_keyboard_v1_key(virtual, 103, 1,
							    WL_KEYBOARD_KEY_STATE_RELEASED);
				zwp_virtual_keyboard_v1_modifiers(virtual, 0, 0, 0, 0);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				REQUIRE(!shortcuts_active && shortcuts_inactive == inactive + 1);
				zwp_keyboard_shortcuts_inhibitor_v1_destroy(shortcut_inhibitor);
			}
			if (!strcmp(command, "keyboard-keepalive\n")) {
				kept_keyboard = virtual;
			} else {
				zwp_virtual_keyboard_v1_destroy(virtual);
			}
		} else if (!strcmp(command, "keyboard-release\n")) {
			REQUIRE(kept_keyboard);
			zwp_virtual_keyboard_v1_destroy(kept_keyboard);
			kept_keyboard = NULL;
		} else if (!strcmp(command, "bare-dialog\n")) {
			REQUIRE(dialog_manager && test_dialog == NULL);
			test_dialog = xdg_wm_dialog_v1_get_xdg_dialog(dialog_manager, toplevel);
		} else if (!strcmp(command, "dialog\n")) {
			REQUIRE(dialog_manager && test_dialog == NULL);
			test_dialog = xdg_wm_dialog_v1_get_xdg_dialog(dialog_manager, toplevel);
			xdg_dialog_v1_set_modal(test_dialog);
		} else if (!strcmp(command, "dialog-parent\n")) {
			REQUIRE(new_top);
			xdg_toplevel_set_parent(toplevel, new_top);
			REQUIRE(wl_display_roundtrip(display) >= 0);
		} else if (!strcmp(command, "undialog\n")) {
			REQUIRE(test_dialog);
			xdg_dialog_v1_unset_modal(test_dialog);
			xdg_dialog_v1_destroy(test_dialog);
			test_dialog = NULL;
		} else if (!strcmp(command, "icon\n")) {
			REQUIRE(icon_manager && icon_sizes);
			struct xdg_toplevel_icon_v1 *icon =
			    xdg_toplevel_icon_manager_v1_create_icon(icon_manager);
			struct wl_buffer *icon_buffer = make_buffer(32, 32);
			xdg_toplevel_icon_v1_set_name(icon, "utilities-terminal");
			xdg_toplevel_icon_v1_add_buffer(icon, icon_buffer, 1);
			xdg_toplevel_icon_manager_v1_set_icon(icon_manager, toplevel, icon);
			xdg_toplevel_icon_v1_destroy(icon);
			wl_buffer_destroy(icon_buffer);
		} else if (!strcmp(command, "unicon\n")) {
			xdg_toplevel_icon_manager_v1_set_icon(icon_manager, toplevel, NULL);
		} else if (!strcmp(command, "registry\n")) {
			REQUIRE(relative_count == 1);
		} else if (!strcmp(command, "output-scale\n")) {
			REQUIRE(configure_scale(display, 0.25, false, -1) == 0);
			REQUIRE(configure_scale(display, 1.5, false, 1) == 0);
			REQUIRE(configure_scale(display, 1.5, true, 1) == 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(heads[0].scale == wl_fixed_from_double(1.5));
			REQUIRE(configure_scale(display, 2, false, 1) == 0);
			REQUIRE(configure_scale(display, 2, true, 1) == 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(heads[0].scale == wl_fixed_from_int(2));
			REQUIRE(configure_scale(display, 1, true, 1) == 0);
		} else if (!strcmp(command, "content-type\n")) {
			REQUIRE(content_manager);
			struct wp_content_type_v1 *content =
			    wp_content_type_manager_v1_get_surface_content_type(content_manager,
										surface);
			const uint32_t types[] = {
			    WP_CONTENT_TYPE_V1_TYPE_PHOTO, WP_CONTENT_TYPE_V1_TYPE_VIDEO,
			    WP_CONTENT_TYPE_V1_TYPE_GAME, WP_CONTENT_TYPE_V1_TYPE_NONE};
			for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
				wp_content_type_v1_set_content_type(content, types[i]);
				wl_surface_commit(surface);
				REQUIRE(wl_display_roundtrip(display) >= 0);
			}
			wp_content_type_v1_destroy(content);
			wl_surface_commit(surface);
		} else if (!strcmp(command, "export-dmabuf\n")) {
			REQUIRE(export_dmabuf && output);
			struct zwlr_export_dmabuf_frame_v1 *frame =
			    zwlr_export_dmabuf_manager_v1_capture_output(export_dmabuf, 1, output);
			zwlr_export_dmabuf_frame_v1_add_listener(frame, &dmabuf_export_listener,
								 NULL);
			while (!export_done) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			REQUIRE(export_valid);
			printf("DMA-BUF export: %s, %u valid plane FDs closed\n",
			       export_ready ? "ready" : "backend cancellation", export_objects);
			zwlr_export_dmabuf_frame_v1_destroy(frame);
		} else if (!strcmp(command, "color-management\n")) {
			REQUIRE(color_manager && color_done && color_parametric && color_gamma22 &&
				color_srgb && color_perceptual);
			struct wp_image_description_creator_params_v1 *params =
			    wp_color_manager_v1_create_parametric_creator(color_manager);
			wp_image_description_creator_params_v1_set_tf_named(
			    params, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22);
			wp_image_description_creator_params_v1_set_primaries_named(
			    params, WP_COLOR_MANAGER_V1_PRIMARIES_SRGB);
			struct wp_image_description_v1 *desc =
			    wp_image_description_creator_params_v1_create(params);
			wp_image_description_v1_add_listener(desc, &color_description_listener,
							     NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(color_description_ready && !color_description_failed);
			struct wp_color_management_surface_v1 *cs =
			    wp_color_manager_v1_get_surface(color_manager, surface);
			wp_color_management_surface_v1_set_image_description(
			    cs, desc, WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wp_color_management_surface_v1_unset_image_description(cs);
			wl_surface_commit(surface);
			wp_color_management_surface_v1_destroy(cs);
			wp_image_description_v1_destroy(desc);
		} else if (!strcmp(command, "text-input\n")) {
			REQUIRE(text_manager && seat);
			text_input = zwp_text_input_manager_v3_get_text_input(text_manager, seat);
			zwp_text_input_v3_add_listener(text_input, &text_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(text_enters == 1);
			zwp_text_input_v3_enable(text_input);
			zwp_text_input_v3_set_surrounding_text(text_input, "hello 世界", 6, 6);
			zwp_text_input_v3_set_content_type(
			    text_input, ZWP_TEXT_INPUT_V3_CONTENT_HINT_COMPLETION,
			    ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
			zwp_text_input_v3_set_cursor_rectangle(text_input, 10, 20, 1, 20);
			zwp_text_input_v3_commit(text_input);
		} else if (!strcmp(command, "text-focus\n")) {
			printf("text-focus enters=%u leaves=%u\n", text_enters, text_leaves);
		} else if (!strcmp(command, "untext-input\n")) {
			zwp_text_input_v3_disable(text_input);
			zwp_text_input_v3_commit(text_input);
			zwp_text_input_v3_destroy(text_input);
			text_input = NULL;
		} else if (!strcmp(command, "tearing\n")) {
			REQUIRE(tearing_manager);
			struct wp_tearing_control_v1 *hint =
			    wp_tearing_control_manager_v1_get_tearing_control(tearing_manager,
									      surface);
			wp_tearing_control_v1_set_presentation_hint(
			    hint, WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wp_tearing_control_v1_set_presentation_hint(
			    hint, WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wp_tearing_control_v1_destroy(hint);
			wl_surface_commit(surface);
		} else if (!strcmp(command, "workspace-create\n")) {
			REQUIRE(workspace_manager && workspace_group_count == 2 &&
				workspace_count >= 2 && workspace_done_count);
			unsigned before = workspace_count;
			ext_workspace_group_handle_v1_create_workspace(workspace_groups[0],
								       "protocol-workspace");
			REQUIRE(wl_display_roundtrip(display) >= 0 && workspace_count == before);
			ext_workspace_manager_v1_commit(workspace_manager);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			for (unsigned i = 0; i < workspace_count; i++) {
				if (!strcmp(workspaces[i].name, "protocol-workspace")) {
					workspace_target = &workspaces[i];
				}
			}
			REQUIRE(workspace_target && workspace_target->group == workspace_groups[0]);
		} else if (!strcmp(command, "workspace-activate\n")) {
			REQUIRE(workspace_target);
			ext_workspace_handle_v1_activate(workspace_target->handle);
			ext_workspace_manager_v1_commit(workspace_manager);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(workspace_target->state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE);
		} else if (!strcmp(command, "workspace-assign\n")) {
			ext_workspace_handle_v1_assign(workspace_target->handle,
						       workspace_groups[1]);
			ext_workspace_manager_v1_commit(workspace_manager);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(workspace_target->group == workspace_groups[1]);
		} else if (!strcmp(command, "workspace-remove\n")) {
			ext_workspace_handle_v1_remove(workspace_target->handle);
			ext_workspace_manager_v1_commit(workspace_manager);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(workspace_target->removed);
			ext_workspace_handle_v1_destroy(workspace_target->handle);
		} else if (!strcmp(command, "workspace-assert-urgent\n") ||
			   !strcmp(command, "workspace-assert-not-urgent\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			bool found = false;
			for (unsigned i = 0; i < workspace_count; i++) {
				if (!workspaces[i].removed &&
				    (workspaces[i].state & EXT_WORKSPACE_HANDLE_V1_STATE_URGENT)) {
					found = true;
				}
			}
			REQUIRE(found == !strcmp(command, "workspace-assert-urgent\n"));
		} else if (!strcmp(command, "pacing\n")) {
			REQUIRE(fifo_manager && timing_manager);
			struct wp_fifo_v1 *fifo =
			    wp_fifo_manager_v1_get_fifo(fifo_manager, surface);
			struct pacing_frame first = {0}, second = {0}, timed = {0};
			struct wl_callback *cb = wl_surface_frame(surface);
			wl_callback_add_listener(cb, &pacing_frame_listener, &first);
			wp_fifo_v1_set_barrier(fifo);
			wl_surface_commit(surface);
			wp_fifo_v1_wait_barrier(fifo);
			cb = wl_surface_frame(surface);
			wl_callback_add_listener(cb, &pacing_frame_listener, &second);
			wl_surface_commit(surface);
			/* Destroying an object must not erase committed
			 * constraints. */
			wp_fifo_v1_destroy(fifo);
			while (!second.done) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			REQUIRE(first.done && (uint32_t)(second.time - first.time) >= 8);
			struct wp_commit_timer_v1 *timer =
			    wp_commit_timing_manager_v1_get_timer(timing_manager, surface);
			struct timespec target;
			clock_gettime(CLOCK_MONOTONIC, &target);
			target.tv_nsec += 120000000;
			if (target.tv_nsec >= 1000000000) {
				target.tv_sec++;
				target.tv_nsec -= 1000000000;
			}
			wp_commit_timer_v1_set_timestamp(timer, (uint64_t)target.tv_sec >> 32,
							 target.tv_sec, target.tv_nsec);
			cb = wl_surface_frame(surface);
			wl_callback_add_listener(cb, &pacing_frame_listener, &timed);
			wl_surface_commit(surface);
			wp_commit_timer_v1_destroy(timer);
			while (!timed.done) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			REQUIRE(timed.received.tv_sec > target.tv_sec ||
				(timed.received.tv_sec == target.tv_sec &&
				 timed.received.tv_nsec >= target.tv_nsec));
			printf("pacing: FIFO callbacks separated by %u ms; future "
			       "timestamp honored after object destruction\n",
			       second.time - first.time);
			/* Protocol state stays registered until surface
			 * destruction. Ordinary commits after destroying the
			 * objects must still receive callbacks without
			 * acquiring a pacing constraint. */
			for (unsigned i = 0; i < 30; i++) {
				struct pacing_frame plain = {0};
				cb = wl_surface_frame(surface);
				wl_callback_add_listener(cb, &pacing_frame_listener, &plain);
				wl_surface_commit(surface);
				while (!plain.done) {
					REQUIRE(wl_display_dispatch(display) >= 0);
				}
			}
		} else if (!strcmp(command, "transient-seat\n")) {
			REQUIRE(transient_manager && virtual_pointer_manager &&
				virtual_keyboard_manager);
			uint32_t original_caps = main_caps;
			unsigned original_keys = keyboard_keys, original_enters = pointer_enters;
			struct ext_transient_seat_v1 *handle =
			    ext_transient_seat_manager_v1_create(transient_manager);
			ext_transient_seat_v1_add_listener(handle, &transient_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0 && transient_id &&
				!transient_denied);
			struct wl_seat *remote_seat =
			    wl_registry_bind(registry, transient_id, &wl_seat_interface, 1);
			struct seat_probe probe = {0};
			wl_seat_add_listener(remote_seat, &seat_listener, &probe);
			REQUIRE(wl_display_roundtrip(display) >= 0 && probe.caps == 0);
			struct zwlr_virtual_pointer_v1 *remote_pointer =
			    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				virtual_pointer_manager, remote_seat);
			REQUIRE(wl_display_roundtrip(display) >= 0 &&
				probe.caps == WL_SEAT_CAPABILITY_POINTER);
			struct wl_pointer *pointer = wl_seat_get_pointer(remote_seat);
			wl_pointer_add_listener(pointer, &pointer_listener, &probe);
			SCAN_POINTER_UNTIL(display, remote_pointer, 1, 20, 20, 720, probe.enters);
			/* Lets the window's open animation end between the enter and the click. */
			const char *click_delay = getenv("SHALE_TRANSIENT_CLICK_DELAY_MS");
			if (click_delay != NULL) {
				usleep((useconds_t)atoi(click_delay) * 1000);
			}
			zwlr_virtual_pointer_v1_button(remote_pointer, 2, 272,
						       WL_POINTER_BUTTON_STATE_PRESSED);
			zwlr_virtual_pointer_v1_button(remote_pointer, 3, 272,
						       WL_POINTER_BUTTON_STATE_RELEASED);
			zwlr_virtual_pointer_v1_frame(remote_pointer);
			struct zwp_virtual_keyboard_v1 *remote_keyboard =
			    zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
				virtual_keyboard_manager, remote_seat);
			struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
			struct xkb_rule_names names = {.layout = "us"};
			struct xkb_keymap *keymap =
			    xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
			REQUIRE(keymap);
			char *text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
			int map_fd = memfd_create("transient-keymap", MFD_CLOEXEC);
			REQUIRE(map_fd >= 0 &&
				write(map_fd, text, strlen(text) + 1) == (ssize_t)strlen(text) + 1);
			zwp_virtual_keyboard_v1_keymap(remote_keyboard,
						       WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, map_fd,
						       strlen(text) + 1);
			close(map_fd);
			free(text);
			xkb_keymap_unref(keymap);
			xkb_context_unref(context);
			REQUIRE(wl_display_roundtrip(display) >= 0 &&
				probe.caps ==
				    (WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD));
			struct wl_keyboard *keyboard = wl_seat_get_keyboard(remote_seat);
			wl_keyboard_add_listener(keyboard, &keyboard_listener, &probe);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			zwp_virtual_keyboard_v1_key(remote_keyboard, 4, 30,
						    WL_KEYBOARD_KEY_STATE_PRESSED);
			zwp_virtual_keyboard_v1_key(remote_keyboard, 5, 30,
						    WL_KEYBOARD_KEY_STATE_RELEASED);
			REQUIRE(wl_display_roundtrip(display) >= 0 && probe.enters &&
				probe.buttons == 2 && probe.maps && probe.keys == 2);
			REQUIRE(main_caps == original_caps && keyboard_keys == original_keys &&
				pointer_enters == original_enters);
			zwp_virtual_keyboard_v1_destroy(remote_keyboard);
			REQUIRE(wl_display_roundtrip(display) >= 0 &&
				probe.caps == WL_SEAT_CAPABILITY_POINTER);
			zwlr_virtual_pointer_v1_destroy(remote_pointer);
			REQUIRE(wl_display_roundtrip(display) >= 0 && probe.caps == 0);
			ext_transient_seat_v1_destroy(handle);
			REQUIRE(wl_display_roundtrip(display) >= 0 && transient_removed);
			wl_keyboard_destroy(keyboard);
			wl_pointer_destroy(pointer);
			wl_seat_destroy(remote_seat);
			printf("transient seat: independent pointer/keyboard "
			       "focus, capabilities and destruction; seat0 "
			       "untouched\n");
		} else if (!strcmp(command, "transient-cursor\n")) {
			/* The pointer of a transient seat stays on the window. */
			struct ext_transient_seat_v1 *handle =
			    ext_transient_seat_manager_v1_create(transient_manager);
			ext_transient_seat_v1_add_listener(handle, &transient_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0 && transient_id);
			struct wl_seat *remote_seat =
			    wl_registry_bind(registry, transient_id, &wl_seat_interface, 1);
			struct zwlr_virtual_pointer_v1 *remote_pointer =
			    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				virtual_pointer_manager, remote_seat);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			unsigned enters = pointer_enters;
			cursor_pointer = wl_seat_get_pointer(remote_seat);
			wl_pointer_add_listener(cursor_pointer, &pointer_listener, NULL);
			/* The buffer is in the middle of HEADLESS-1. */
			zwlr_virtual_pointer_v1_motion_absolute(remote_pointer, 1, 600, 320, 2560,
								720);
			zwlr_virtual_pointer_v1_frame(remote_pointer);
			REQUIRE(wl_display_roundtrip(display) >= 0 && pointer_enters > enters);
		} else if (!strcmp(command, "transient-cursor-hide\n")) {
			wl_pointer_set_cursor(cursor_pointer, pointer_enter_serial, NULL, 0, 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
		} else if (!strcmp(command, "activated-window\n")) {
			/* A launcher gives a new application its token: active before it maps. */
			struct wl_surface *new_surface = wl_compositor_create_surface(compositor);
			struct xdg_surface *new_xdg =
			    xdg_wm_base_get_xdg_surface(wm_base, new_surface);
			static bool new_configured; /* the window outlives this block */
			new_configured = false;
			xdg_surface_add_listener(new_xdg, &xdg_surface_listener, &new_configured);
			new_top = xdg_surface_get_toplevel(new_xdg);
			xdg_toplevel_add_listener(new_top, &xdg_toplevel_listener, NULL);
			xdg_toplevel_set_app_id(new_top, "activated");
			xdg_activation_v1_activate(activation_manager, activation_token,
						   new_surface);
			wl_surface_commit(new_surface);
			while (!new_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			wl_surface_attach(new_surface, make_buffer(100, 100), 0, 0);
			wl_surface_commit(new_surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
		} else if (!strcmp(command, "activation-token\n") ||
			   !strcmp(command, "activation-no-serial\n")) {
			REQUIRE(activation_manager);
			activation_token[0] = 0;
			struct xdg_activation_token_v1 *token =
			    xdg_activation_v1_get_activation_token(activation_manager);
			xdg_activation_token_v1_add_listener(token, &activation_listener, NULL);
			if (!strcmp(command, "activation-token\n")) {
				REQUIRE(pointer_press_serial);
				xdg_activation_token_v1_set_serial(token, pointer_press_serial,
								   seat);
				xdg_activation_token_v1_set_surface(token, surface);
			}
			xdg_activation_token_v1_commit(token);
			REQUIRE(wl_display_roundtrip(display) >= 0 && activation_token[0]);
			xdg_activation_token_v1_destroy(token);
		} else if (!strcmp(command, "activate\n")) {
			REQUIRE(activation_manager && activation_token[0]);
			xdg_activation_v1_activate(activation_manager, activation_token, surface);
		} else if (!strcmp(command, "fullscreen-output\n")) {
			xdg_toplevel_set_fullscreen(toplevel, output);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0 && fullscreen);
			printf("fullscreen-output-origin=%d,%d\n", first_output_x, first_output_y);
		} else if (!strcmp(command, "maximize-refused\n")) {
			int before = window_configures;
			xdg_toplevel_set_maximized(toplevel);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(window_configures > before && !window_maximized);
		} else if (!strcmp(command, "maximized\n") || !strcmp(command, "restored\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(window_maximized == (command[0] == 'm'));
		} else if (!strcmp(command, "foreign-maximize\n")) {
			REQUIRE(foreign_manager && foreign_handle);
			zwlr_foreign_toplevel_handle_v1_set_maximized(foreign_handle);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0 && window_maximized);
		} else if (!strcmp(command, "maximize\n")) {
			xdg_toplevel_set_maximized(toplevel);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(
			    window_maximized && bounds_width > 0 && bounds_height > 0 &&
			    (window_capabilities & (1u << XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE)));
		} else if (!strcmp(command, "unmaximize\n")) {
			xdg_toplevel_unset_maximized(toplevel);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0 && !window_maximized);
		} else if (!strcmp(command, "minimize\n")) {
			xdg_toplevel_set_minimized(toplevel);
		} else if (!strcmp(command, "toplevel-drag-unmapped\n")) {
			/* A browser attaches the new window of a torn-off tab before it maps it. */
			REQUIRE(data_manager && toplevel_drag_manager);
			struct wl_data_source *source =
			    wl_data_device_manager_create_data_source(data_manager);
			struct xdg_toplevel_drag_v1 *drag =
			    xdg_toplevel_drag_manager_v1_get_xdg_toplevel_drag(
				toplevel_drag_manager, source);
			struct wl_surface *tab = wl_compositor_create_surface(compositor);
			struct xdg_surface *tab_xdg = xdg_wm_base_get_xdg_surface(wm_base, tab);
			struct xdg_toplevel *tab_top = xdg_surface_get_toplevel(tab_xdg);
			xdg_toplevel_drag_v1_attach(drag, tab_top, 8, 8);
			xdg_toplevel_destroy(tab_top);
			xdg_surface_destroy(tab_xdg);
			wl_surface_destroy(tab);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			wl_data_source_destroy(source);
			xdg_toplevel_drag_v1_destroy(drag);
		} else if (!strcmp(command, "popup\n")) {
			xdg_toplevel_set_fullscreen(toplevel, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0 && configured_width > 0 &&
				configured_height > 0);
			int parent_w = configured_width, parent_h = configured_height;
			struct wl_buffer *large_buffer = make_buffer(parent_w, parent_h);
			xdg_surface_set_window_geometry(xdg_surface, 0, 0, parent_w, parent_h);
			wl_surface_attach(surface, large_buffer, 0, 0);
			wl_surface_commit(surface);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
			xdg_positioner_set_size(positioner, 240, 160);
			xdg_positioner_set_anchor_rect(positioner, parent_w - 12, parent_h - 12, 8,
						       8);
			xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
			xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
			xdg_positioner_set_constraint_adjustment(
			    positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X |
					    XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y |
					    XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X |
					    XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
			struct wl_surface *ps = wl_compositor_create_surface(compositor);
			struct xdg_surface *px = xdg_wm_base_get_xdg_surface(wm_base, ps);
			xdg_surface_add_listener(px, &xdg_surface_listener, NULL);
			struct xdg_popup *popup =
			    xdg_surface_get_popup(px, xdg_surface, positioner);
			xdg_popup_add_listener(popup, &popup_listener, &popup_configured);
			wl_surface_commit(ps);
			while (!popup_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			REQUIRE(popup_x >= 0 && popup_y >= 0 && popup_x + popup_width <= parent_w &&
				popup_y + popup_height <= parent_h);
			xdg_popup_reposition(popup, positioner, 42);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(wl_display_roundtrip(display) >= 0 && popup_repositioned_seen);
			/* An xdg_surface outlives its role object. Then a popup can name a parent
			 * whose popup or window is gone, and an xdg_surface that gets a new popup
			 * shows again. */
			struct xdg_positioner *corner = xdg_wm_base_create_positioner(wm_base);
			xdg_positioner_set_size(corner, 40, 40);
			xdg_positioner_set_anchor_rect(corner, 0, 0, 1, 1);
			xdg_positioner_set_anchor(corner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
			xdg_positioner_set_gravity(corner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
			struct wl_surface *surfaces[2]; /* a nested popup, a window */
			struct xdg_surface *xdgs[2];
			for (int i = 0; i < 2; i++) {
				surfaces[i] = wl_compositor_create_surface(compositor);
				xdgs[i] = xdg_wm_base_get_xdg_surface(wm_base, surfaces[i]);
				xdg_surface_add_listener(xdgs[i], &xdg_surface_listener, NULL);
			}
			struct xdg_popup *nested = xdg_surface_get_popup(xdgs[0], px, corner);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			xdg_popup_destroy(nested);
			xdg_popup_destroy(popup);
			xdg_surface_set_user_data(px, &role_gone);
			xdg_toplevel_destroy(xdg_surface_get_toplevel(xdgs[1]));
			struct xdg_surface *gone[] = {px, xdgs[1]};
			for (int i = 0; i < 2; i++) {
				nested = xdg_surface_get_popup(xdgs[0], gone[i], corner);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				xdg_popup_destroy(nested);
			}
			popup = xdg_surface_get_popup(px, xdg_surface, positioner);
			xdg_surface_set_user_data(px, NULL);
			nested = xdg_surface_get_popup(xdgs[0], px, corner);
			struct wl_surface *shown[] = {ps, surfaces[0]};
			struct xdg_popup *popups[] = {popup, nested};
			bool popups_done[2] = {false, false};
			struct wl_buffer *greys[] = {make_buffer(240, 160), make_buffer(40, 40)};
			for (int i = 0; i < 2; i++) {
				xdg_popup_add_listener(popups[i], &popup_listener, &popups_done[i]);
				wl_surface_commit(shown[i]);
				while (!popups_done[i]) {
					REQUIRE(wl_display_dispatch(display) >= 0);
				}
				wl_surface_attach(shown[i], greys[i], 0, 0);
				wl_surface_commit(shown[i]);
			}
			REQUIRE(wl_display_roundtrip(display) >= 0);
			puts("popup-again");
			fflush(stdout);
			REQUIRE(fgets(command, sizeof(command), stdin));
			xdg_popup_destroy(nested);
			xdg_popup_destroy(popup);
			xdg_surface_destroy(px);
			wl_surface_destroy(ps);
			for (int i = 0; i < 2; i++) {
				wl_buffer_destroy(greys[i]);
				xdg_surface_destroy(xdgs[i]);
				wl_surface_destroy(surfaces[i]);
			}
			xdg_positioner_destroy(corner);
			xdg_positioner_destroy(positioner);
			xdg_surface_set_window_geometry(xdg_surface, 0, 0, 100, 100);
			wl_surface_attach(surface, buffer, 0, 0);
			wl_surface_commit(surface);
			wl_buffer_destroy(large_buffer);
			xdg_toplevel_unset_fullscreen(toplevel);
		} else if (!strcmp(command, "layer-demand\n") ||
			   !strcmp(command, "layer-picker\n") ||
			   sscanf(command, "layer-animated %d", &layer_origin_x) == 1) {
			bool picker = !strcmp(command, "layer-picker\n");
			bool animated = !strncmp(command, "layer-animated ", 15);
			layer_configured = false;
			REQUIRE(layer_manager && keyboard_focused_surface == surface);
			test_layer_surface = wl_compositor_create_surface(compositor);
			test_layer = zwlr_layer_shell_v1_get_layer_surface(
			    layer_manager, test_layer_surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_TOP,
			    "protocol-layer-test");
			zwlr_layer_surface_v1_add_listener(test_layer, &layer_listener, NULL);
			zwlr_layer_surface_v1_set_size(test_layer, 0, 40);
			zwlr_layer_surface_v1_set_anchor(test_layer,
							 ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
							     ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
							     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
			zwlr_layer_surface_v1_set_exclusive_zone(test_layer, 40);
			zwlr_layer_surface_v1_set_keyboard_interactivity(
			    test_layer,
			    picker ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
				   : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
			wl_surface_commit(test_layer_surface);
			while (!layer_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			layer_buffer = make_buffer((int)layer_width, (int)layer_height);
			wl_surface_attach(test_layer_surface, layer_buffer, 0, 0);
			struct pacing_frame first_frame = {0};
			if (animated) {
				wl_callback_add_listener(wl_surface_frame(test_layer_surface),
							 &pacing_frame_listener, &first_frame);
			}
			wl_surface_commit(test_layer_surface);
			if (picker) {
				REQUIRE(wl_display_roundtrip(display) >= 0 &&
					keyboard_focused_surface == test_layer_surface);
			} else {
				REQUIRE(wl_display_roundtrip(display) >= 0 &&
					keyboard_focused_surface == surface);
				struct zwlr_virtual_pointer_v1 *vp =
				    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
					virtual_pointer_manager, seat);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				struct wl_pointer *pointer = wl_seat_get_pointer(seat);
				wl_pointer_add_listener(pointer, &pointer_listener, NULL);
				/* Animated: the first frame applied the scaled box; click its
				 * centre, which maps to the centre of the unscaled surface. */
				while (animated && !first_frame.done) {
					REQUIRE(wl_display_dispatch(display) >= 0);
				}
				uint32_t center_x = (uint32_t)layer_origin_x + layer_width / 2;
				SCAN_POINTER_UNTIL(display, vp, 1, animated ? center_x : 20, 20, 21,
						   pointer_focused_surface == test_layer_surface);
				REQUIRE(pointer_focused_surface == test_layer_surface);
				zwlr_virtual_pointer_v1_button(vp, 2, 272,
							       WL_POINTER_BUTTON_STATE_PRESSED);
				zwlr_virtual_pointer_v1_button(vp, 3, 272,
							       WL_POINTER_BUTTON_STATE_RELEASED);
				zwlr_virtual_pointer_v1_frame(vp);
				REQUIRE(wl_display_roundtrip(display) >= 0 &&
					keyboard_focused_surface == test_layer_surface);
				printf("layer-pointer=%.2f,%.2f\n", pointer_sx, pointer_sy);
				REQUIRE(!animated ||
					(fabs(pointer_sx - layer_width / 2.0) <= 1.0 &&
					 fabs(pointer_sy - layer_height / 2.0) <= 1.0));
				zwlr_virtual_pointer_v1_destroy(vp);
			}
		} else if (!strcmp(command, "layer-push\n")) {
			/* A newer exclusive surface moves the opening test layer down by 40
			 * (shale-agg); it must end there, input box included. */
			struct wl_surface *push_surface = wl_compositor_create_surface(compositor);
			struct zwlr_layer_surface_v1 *push = zwlr_layer_shell_v1_get_layer_surface(
			    layer_manager, push_surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_TOP,
			    "protocol-layer-push");
			layer_configured = false;
			zwlr_layer_surface_v1_add_listener(push, &layer_listener, NULL);
			zwlr_layer_surface_v1_set_size(push, 0, 40);
			zwlr_layer_surface_v1_set_anchor(push,
							 ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
							     ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
							     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
			zwlr_layer_surface_v1_set_exclusive_zone(push, 40);
			wl_surface_commit(push_surface);
			while (!layer_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			struct wl_buffer *push_buffer = make_buffer((int)layer_width, 40);
			wl_surface_attach(push_surface, push_buffer, 0, 0);
			struct zwlr_virtual_pointer_v1 *vp =
			    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				virtual_pointer_manager, seat);
			struct wl_pointer *pointer = wl_seat_get_pointer(seat);
			wl_pointer_add_listener(pointer, &pointer_listener, NULL);
			uint32_t center_x = (uint32_t)layer_origin_x + layer_width / 2;
			/* One rendered frame per probe: the first runs the animation tick after
			 * the move, so a hit is never the configure before that tick. */
			bool settled = false;
			for (int frame = 0; frame < 180 && !settled; frame++) {
				struct pacing_frame tick = {0};
				wl_callback_add_listener(wl_surface_frame(push_surface),
							 &pacing_frame_listener, &tick);
				wl_surface_commit(push_surface);
				while (!tick.done) {
					REQUIRE(wl_display_dispatch(display) >= 0);
				}
				zwlr_virtual_pointer_v1_motion_absolute(
				    vp, 1, center_x + (uint32_t)(frame & 1), 60, 2560, 720);
				zwlr_virtual_pointer_v1_frame(vp);
				REQUIRE(wl_display_roundtrip(display) >= 0);
				settled = pointer_focused_surface == test_layer_surface &&
					  fabs(pointer_sy - 20.0) <= 1.0;
			}
			printf("layer-push-pointer=%.2f,%.2f\n", pointer_sx, pointer_sy);
			REQUIRE(settled);
			zwlr_virtual_pointer_v1_destroy(vp);
			zwlr_layer_surface_v1_destroy(push);
			wl_surface_destroy(push_surface);
			wl_buffer_destroy(push_buffer);
		} else if (!strcmp(command, "layer-exclusive\n")) {
			zwlr_layer_surface_v1_set_keyboard_interactivity(
			    test_layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
			wl_surface_commit(test_layer_surface);
			REQUIRE(wl_display_roundtrip(display) >= 0 &&
				keyboard_focused_surface == test_layer_surface);
		} else if (!strcmp(command, "layer-assert-self\n")) {
			REQUIRE(keyboard_focused_surface == test_layer_surface);
		} else if (!strcmp(command, "layer-assert-main\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(keyboard_focused_surface == surface);
		} else if (!strcmp(command, "keyboard-assert-none\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(keyboard_focused_surface == NULL);
		} else if (!strcmp(command, "layer-none\n")) {
			zwlr_layer_surface_v1_set_keyboard_interactivity(
			    test_layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
			wl_surface_commit(test_layer_surface);
			REQUIRE(wl_display_roundtrip(display) >= 0 &&
				keyboard_focused_surface == surface);
			zwlr_layer_surface_v1_destroy(test_layer);
			wl_surface_destroy(test_layer_surface);
			wl_buffer_destroy(layer_buffer);
		} else if (!strcmp(command, "legacy-drm\n")) {
			REQUIRE(legacy_drm && drm_device_seen && drm_prime && drm_formats);
			wl_drm_authenticate(legacy_drm, 0);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(drm_authenticated);
			printf("legacy DRM: PRIME capability, render node, %u "
			       "formats and authentication PASS\n",
			       drm_formats);
		} else if (!strcmp(command, "dmabuf\n")) {
			REQUIRE(dmabuf_count <= 1);
			printf("dmabuf-globals=%d\n", dmabuf_count);
		} else if (!strcmp(command, "geometry-pattern\n")) {
			struct wl_buffer *pattern = make_geometry_pattern();
			xdg_surface_set_window_geometry(xdg_surface, 20, 20, 320, 200);
			wl_surface_attach(surface, pattern, 0, 0);
			wl_surface_damage_buffer(surface, 0, 0, 360, 240);
			wl_surface_commit(surface);
			wl_buffer_destroy(pattern);
		} else if (!strcmp(command, "geometry-popup\n") || !strcmp(command, "menu\n")) {
			/* A grey popup at the geometry origin. A menu has a grab and closes with
			 * menu-closed, the other stays mapped until exit. */
			struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
			xdg_positioner_set_size(positioner, 40, 40);
			xdg_positioner_set_anchor_rect(positioner, 0, 0, 1, 1);
			xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
			xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
			struct wl_surface *ps = wl_compositor_create_surface(compositor);
			struct xdg_surface *px = xdg_wm_base_get_xdg_surface(wm_base, ps);
			xdg_surface_add_listener(px, &xdg_surface_listener, NULL);
			struct xdg_popup *popup =
			    xdg_surface_get_popup(px, xdg_surface, positioner);
			popup_configured = popup_dismissed = false;
			xdg_popup_add_listener(popup, &popup_listener, &popup_configured);
			if (!strcmp(command, "menu\n")) {
				xdg_popup_grab(popup, seat, 0);
				menu = popup;
				menu_xdg = px;
				menu_surface = ps;
			}
			wl_surface_commit(ps);
			while (!popup_configured) {
				REQUIRE(wl_display_dispatch(display) >= 0);
			}
			struct wl_buffer *grey = make_buffer(40, 40);
			wl_surface_attach(ps, grey, 0, 0);
			wl_surface_commit(ps);
			xdg_positioner_destroy(positioner);
		} else if (!strcmp(command, "menu-open\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0 && !popup_dismissed);
		} else if (!strcmp(command, "menu-closed\n")) {
			REQUIRE(wl_display_roundtrip(display) >= 0 && popup_dismissed);
			xdg_popup_destroy(menu);
			xdg_surface_destroy(menu_xdg);
			wl_surface_destroy(menu_surface);
		} else if (!strcmp(command, "geometry-redraw\n")) {
			wl_surface_damage_buffer(surface, 0, 0, 360, 240);
			wl_surface_commit(surface);
		} else if (!strcmp(command, "pointer-lock\n") ||
			   !strcmp(command, "pointer-confine\n")) {
			REQUIRE(constraints_manager && virtual_pointer_manager && !pointer_lock &&
				!pointer_confine);
			/* It stays: the last pointer device leaving clears pointer focus. */
			static struct zwlr_virtual_pointer_v1 *virtual;
			if (!virtual) {
				virtual = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				    virtual_pointer_manager, seat);
			}
			struct wl_pointer *pointer = wl_seat_get_pointer(seat);
			wl_pointer_add_listener(pointer, &pointer_listener, NULL);
			REQUIRE(wl_display_roundtrip(display) >= 0);
			SCAN_POINTER_UNTIL(display, virtual, 1, 20, 20, 720,
					   pointer_focused_surface == surface);
			REQUIRE(pointer_focused_surface == surface);
			if (!strcmp(command, "pointer-lock\n")) {
				pointer_lock = zwp_pointer_constraints_v1_lock_pointer(
				    constraints_manager, surface, pointer, NULL,
				    ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
				zwp_locked_pointer_v1_add_listener(pointer_lock,
								   &constraint_lock_listener, NULL);
			} else {
				pointer_confine = zwp_pointer_constraints_v1_confine_pointer(
				    constraints_manager, surface, pointer, NULL,
				    ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
				zwp_confined_pointer_v1_add_listener(
				    pointer_confine, &constraint_confine_listener, NULL);
			}
			REQUIRE(wl_display_roundtrip(display) >= 0);
			REQUIRE(constraint_active);
		} else if (!strcmp(command, "pointer-status\n")) {
			printf("constraint active=%d\n", constraint_active);
		} else if (!strcmp(command, "pointer-release\n")) {
			REQUIRE(!constraint_active && (pointer_lock || pointer_confine));
			if (pointer_lock) {
				zwp_locked_pointer_v1_destroy(pointer_lock);
			} else {
				zwp_confined_pointer_v1_destroy(pointer_confine);
			}
			pointer_lock = NULL;
			pointer_confine = NULL;
		} else if (!strcmp(command, "status\n")) {
			printf("state fullscreen=%d close=%d\n", fullscreen, close_seen);
		} else if (!strcmp(command, "quit\n")) {
			break;
		} else {
			REQUIRE(false);
		}
		REQUIRE(wl_display_roundtrip(display) >= 0);
		printf("done %s", command);
		fflush(stdout);
	}
	wl_display_disconnect(display);
	return 0;
}
