// SPDX-License-Identifier: BSD-2-Clause
#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/version.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/render/wlr_renderer.h>
#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_security_context_v1.h>
#include <wlr/types/wlr_drm.h>
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_export_dmabuf_v1.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/util/log.h>

#include "shale.h"

struct find_headless_ctx {
	int remaining;
};

static void add_headless_output(struct wlr_backend *backend, void *data) {
	struct find_headless_ctx *ctx = data;
	if (!wlr_backend_is_headless(backend)) {
		return;
	}
	for (; ctx->remaining > 0; ctx->remaining--) {
		wlr_headless_add_output(backend, 1280, 720);
	}
}

static void shale_add_headless_outputs(struct wlr_backend *backend, int count) {
	struct find_headless_ctx ctx = {count};
	wlr_multi_for_each_backend(backend, add_headless_output, &ctx);
}

static void find_headless_backend(struct wlr_backend *backend, void *data) {
	struct wlr_backend **out = (struct wlr_backend **)data;
	if (wlr_backend_is_headless(backend)) {
		*out = backend;
	}
}

struct headless_output_node {
	struct wlr_output *output;
	struct wl_list link;
};

static struct wl_list runtime_headless_outputs;

static int handle_headless_output_add(int signal_number, void *data) {
	(void)signal_number;
	struct shale_server *server = data;
	struct wlr_backend *headless = NULL;
	wlr_multi_for_each_backend(server->backend, find_headless_backend, (void *)&headless);
	if (headless == NULL) {
		return 0;
	}
	struct wlr_output *output = wlr_headless_add_output(headless, 1280, 720);
	if (output == NULL) {
		return 0;
	}
	struct headless_output_node *node = shale_xcalloc(1, sizeof(*node));
	node->output = output;
	wl_list_insert(&runtime_headless_outputs, &node->link);
	return 0;
}

static int handle_headless_output_remove(int signal_number, void *data) {
	(void)signal_number;
	struct shale_server *server = data;
	if (wl_list_empty(&runtime_headless_outputs)) {
		/* Then a startup output, so a test can remove the last output (shale-y9w.6). */
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (wlr_output_is_headless(output->wlr_output)) {
				wlr_output_destroy(output->wlr_output);
				return 0;
			}
		}
		return 0;
	}
	struct headless_output_node *node =
	    wl_container_of(runtime_headless_outputs.next, node, link);
	wl_list_remove(&node->link);
	wlr_output_destroy(node->output);
	free(node);
	return 0;
}

static int handle_sigchld(int signal_number, void *data) {
	(void)signal_number;
	shale_child_reap(data);
	return 0;
}

static int handle_terminate_signal(int signal_number, void *data) {
	(void)signal_number;
	struct shale_server *server = data;
	wl_display_terminate(server->wl_display);
	return 0;
}

static int handle_lua_reload(int signal_number, void *data) {
	(void)signal_number;
	shale_lua_reload(data);
	shale_xwayland_update(data);
	return 0;
}

/* Routes wlroots' own log output through shale_log so it shares stderr
 * formatting and, when configured, the same rotated on-disk file. */
static void handle_wlr_log(enum wlr_log_importance importance, const char *fmt, va_list args)
    __attribute__((format(printf, 2, 0)));

static void handle_wlr_log(enum wlr_log_importance importance, const char *fmt, va_list args) {
	enum shale_log_level level;
	switch (importance) {
	case WLR_ERROR:
		level = SHALE_LOG_ERROR;
		break;
	case WLR_INFO:
		level = SHALE_LOG_INFO;
		break;
	case WLR_DEBUG:
	default:
		level = SHALE_LOG_DEBUG;
		break;
	}
	shale_log_vlog(level, fmt, args);
}

static bool shale_global_is_privileged(struct shale_server *server,
				       const struct wl_global *global) {
	/* Desktop controllers and injection APIs are trusted session services.
	 * Sandboxed applications use portals or their focused seat objects. */
	const char *name = wl_global_get_interface(global)->name;
	const char *privileged[] = {
	    "zwlr_data_control_manager_v1",	"ext_data_control_manager_v1",
	    "zwlr_output_manager_v1",		"zwlr_output_power_manager_v1",
	    "zwlr_gamma_control_manager_v1",	"zwlr_layer_shell_v1",
	    "ext_session_lock_manager_v1",	"zwp_virtual_keyboard_manager_v1",
	    "zwlr_virtual_pointer_manager_v1",	"zwp_input_method_manager_v2",
	    "ext_transient_seat_manager_v1",	"zwlr_export_dmabuf_manager_v1",
	    "wp_drm_lease_device_v1",		"ext_workspace_manager_v1",
	    "zwlr_foreign_toplevel_manager_v1",
	};
	for (size_t i = 0; i < sizeof(privileged) / sizeof(privileged[0]); i++) {
		if (strcmp(name, privileged[i]) == 0) {
			return true;
		}
	}
	return (server->screencopy_manager != NULL &&
		global == server->screencopy_manager->global) ||
	       (server->ext_image_copy_capture_manager != NULL &&
		global == server->ext_image_copy_capture_manager->global) ||
	       (server->ext_output_image_capture_source_manager != NULL &&
		global == server->ext_output_image_capture_source_manager->global) ||
	       (server->ext_foreign_toplevel_image_capture_source_manager != NULL &&
		global == server->ext_foreign_toplevel_image_capture_source_manager->global) ||
	       (server->security_context_manager != NULL &&
		global == server->security_context_manager->global);
}

/* Sandboxed applications must obtain privileged desktop services through
 * portals, including capture through the desktop portal, which remains an
 * unsandboxed Wayland client. Without this filter they can bind the compositor
 * capture globals directly and bypass user consent. */
static bool shale_filter_global(const struct wl_client *client, const struct wl_global *global,
				void *data) {
	struct shale_server *server = data;
	/* Each client sees one xdg-output manager: Xwayland the shifted layout, the rest the real.
	 */
	bool xwayland_client = server->xwayland != NULL && server->xwayland->server != NULL &&
			       client == server->xwayland->server->client;
	if (global == server->xdg_output_manager->global) {
		return !xwayland_client;
	}
	if (global == server->xwayland_xdg_output_manager->global) {
		return xwayland_client;
	}
	if (!shale_global_is_privileged(server, global)) {
		return true;
	}
	if (server->security_context_manager == NULL) {
		return true;
	}
	return wlr_security_context_manager_v1_lookup_client(server->security_context_manager,
							     client) == NULL;
}

static void handle_ext_foreign_toplevel_image_capture_source_request(struct wl_listener *listener,
								     void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, ext_foreign_toplevel_image_capture_source_request);
	struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request *request = data;
	struct shale_toplevel *toplevel = NULL;
	if (request->toplevel_handle != NULL) {
		toplevel = request->toplevel_handle->data;
	}
	struct wlr_ext_image_capture_source_v1 *source = NULL;
	if (!server->session_locked && toplevel != NULL && toplevel->image_capture_scene != NULL) {
		if (toplevel->image_capture_source == NULL) {
			toplevel->image_capture_source =
			    wlr_ext_image_capture_source_v1_create_with_scene_node(
				&toplevel->image_capture_scene->tree.node,
				wl_display_get_event_loop(server->wl_display), server->allocator,
				server->renderer);
		}
		source = toplevel->image_capture_source;
	}
	wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request_accept(request, source);
}

struct capture_session {
	struct shale_toplevel *toplevel;
	struct wl_listener destroy, frame;
};

/* A recording lets a FIFO client go on when no screen does. */
static void capture_session_frame(struct wl_listener *listener, void *data) {
	struct capture_session *session = wl_container_of(listener, session, frame);
	struct wlr_surface *surface = shale_toplevel_surface(session->toplevel);
	if (surface != NULL && shale_capture_answers(surface, data)) {
		shale_pacing_latched(session->toplevel->server, data);
	}
}

/* The window outlives its sessions: it destroys its capture source, which ends them, before it is
 * freed. */
static void capture_session_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct capture_session *session = wl_container_of(listener, session, destroy);
	session->toplevel->capture_sessions--;
	shale_events_mark_window(session->toplevel);
	shale_output_schedule_all_frames(session->toplevel->server);
	wl_list_remove(&session->destroy.link);
	wl_list_remove(&session->frame.link);
	free(session);
}

/* A window that a session captures must keep drawing while it is hidden, so count its sessions. */
static void handle_new_capture_session(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_capture_session);
	struct wlr_ext_image_copy_capture_session_v1 *wlr_session = data;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->image_capture_source != wlr_session->source) {
			continue;
		}
		struct capture_session *session = shale_xcalloc(1, sizeof(*session));
		session->toplevel = toplevel;
		session->destroy.notify = capture_session_destroyed;
		wl_signal_add(&wlr_session->events.destroy, &session->destroy);
		struct wlr_scene_output *capture =
		    wl_container_of(toplevel->image_capture_scene->outputs.next, capture, link);
		session->frame.notify = capture_session_frame;
		wl_signal_add(&capture->output->events.frame, &session->frame);
		toplevel->capture_sessions++;
		shale_events_mark_window(toplevel);
		shale_output_schedule_all_frames(server);
		return;
	}
}

static void shale_image_copy_capture_finish(struct shale_server *server) {
	if (server->ext_image_copy_capture_manager == NULL) {
		return;
	}
	wl_list_remove(&server->new_capture_session.link);
	server->ext_image_copy_capture_manager = NULL;
}

static void shale_ext_foreign_toplevel_image_capture_source_finish(struct shale_server *server) {
	if (server->ext_foreign_toplevel_image_capture_source_manager == NULL) {
		return;
	}
	wl_list_remove(&server->ext_foreign_toplevel_image_capture_source_request.link);
	server->ext_foreign_toplevel_image_capture_source_manager = NULL;
}

static void print_usage(FILE *out, const char *argv0) {
	fprintf(out,
		"Usage: %s [options]\n"
		"       %s --check-config [<directory or init.lua>]\n"
		"  -d                 enable debug logging\n"
		"  -s <command>       run a command once the session starts\n"
		"  -l <file>          also log to <file> (rotated at 5 MiB)\n"
		"      --check-config print the errors of a config and exit (1 if there are any)\n"
		"  -h, --help         show this help\n"
		"  -v, --version      show the version\n",
		argv0, argv0);
}

/* The start steps that can fail once the listeners exist. After an error main() shuts down as after
 * a normal run: wlroots aborts when a listener is left. */
static bool start(struct shale_server *server) {
	if (!shale_protocols_init(server)) {
		shale_log_error("failed to initialize desktop protocols");
		return false;
	}

	const char *socket = wl_display_add_socket_auto(server->wl_display);
	if (!socket) {
		shale_log_error("failed to add a Wayland socket");
		return false;
	}
	setenv("WAYLAND_DISPLAY", socket, true);

	if (!wlr_backend_start(server->backend)) {
		shale_log_error("failed to start the backend");
		return false;
	}

	const char *extra_outputs_env = getenv("SHALE_HEADLESS_EXTRA_OUTPUTS");
	int extra_outputs = 0;
	if (extra_outputs_env != NULL) {
		extra_outputs = atoi(extra_outputs_env);
	}
	if (extra_outputs > 0) {
		shale_add_headless_outputs(server->backend, extra_outputs);
	}

	if (getenv("SHALE_RENDER_TIMER") != NULL && !wlr_renderer_is_pixman(server->renderer)) {
		server->render_timer = wlr_render_timer_create(server->renderer);
	}

	shale_lua_init(server);
	shale_input_apply_startup_numlock(server);
	/* The first output to bind took focus; with the config applied, start on the primary. */
	shale_monitor_focus(server, shale_primary_monitor(server));
	if (!shale_ipc_init(server)) {
		shale_log_error("failed to start IPC socket");
		return false;
	}
	if (!shale_stream_init(server)) {
		shale_log_error("failed to start the event stream socket");
		return false;
	}
	return true;
}

int main(int argc, char *argv[]) {
	shale_log_init(SHALE_LOG_INFO);
	wlr_log_init(WLR_INFO, handle_wlr_log);
	char *startup_cmd = NULL;
	const char *log_path = getenv("SHALE_LOG_FILE");

	static const struct option long_options[] = {
	    {"check-config", no_argument, NULL, 'c'},
	    {"help", no_argument, NULL, 'h'},
	    {"version", no_argument, NULL, 'v'},
	    {0, 0, 0, 0},
	};
	bool check_config = false;
	int c;
	while ((c = getopt_long(argc, argv, "ds:l:hv", long_options, NULL)) != -1) {
		switch (c) {
		case 'd':
			shale_log_init(SHALE_LOG_DEBUG);
			wlr_log_init(WLR_DEBUG, handle_wlr_log);
			break;
		case 's':
			startup_cmd = optarg;
			break;
		case 'l':
			log_path = optarg;
			break;
		case 'c':
			check_config = true;
			break;
		case 'h':
			print_usage(stdout, argv[0]);
			return 0;
		case 'v':
			printf("shale %s (wlroots %s)\n", SHALE_VERSION, WLR_VERSION_STR);
			return 0;
		default:
			print_usage(stderr, argv[0]);
			return 2;
		}
	}
	const char *check_path = NULL;
	if (check_config && optind < argc) {
		check_path = argv[optind++];
	}
	if (optind < argc) {
		fprintf(stderr, "%s: unexpected argument '%s'\n", argv[0], argv[optind]);
		print_usage(stderr, argv[0]);
		return 2;
	}

	if (check_config) {
		return shale_lua_check(check_path);
	}

	/* -l/SHALE_LOG_FILE mirrors all log output (shale's own plus
	 * wlroots', via handle_wlr_log above) into a size-rotated file; see
	 * shale_log_set_file(). Stderr output is unaffected either way. */
	if (log_path != NULL) {
		shale_log_set_file(log_path);
	}

	struct shale_server server = {0};
	server.restart_argv = argv;
	wl_list_init(&server.children);
	/* Hotplug can emit IPC events before shale_ipc_init(); see design
	 * notes. */
	wl_list_init(&server.ipc.connections);
	server.ipc.listen_fd = -1;
	wl_list_init(&runtime_headless_outputs);

	server.wl_display = wl_display_create();
	/* libwayland drops a client when its event buffer is full. The default of 4096 bytes is
	 * full after a moment of pointer motion over an app that is busy. */
	wl_display_set_default_max_buffer_size(server.wl_display, 1 << 20);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGCHLD,
				 handle_sigchld, &server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGTERM,
				 handle_terminate_signal, &server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGINT,
				 handle_terminate_signal, &server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGUSR2,
				 handle_headless_output_add, &server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGHUP,
				 handle_headless_output_remove, &server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display), SIGUSR1,
				 handle_lua_reload, &server);
	server.backend =
	    wlr_backend_autocreate(wl_display_get_event_loop(server.wl_display), &server.session);
	if (server.backend == NULL) {
		shale_log_error("failed to create wlr_backend");
		return 1;
	}

	server.renderer = fx_renderer_create(server.backend);
	if (server.renderer == NULL) {
		shale_log_error("failed to create wlr_renderer");
		return 1;
	}
	/* The v5 dmabuf global below owns advertisement; the combined helper
	 * would additionally create a renderer-backed v4 global. */
	if (!wlr_renderer_init_wl_shm(server.renderer, server.wl_display)) {
		shale_log_error("failed to initialize shared-memory buffers");
		return 1;
	}

	/* Legacy Mesa clients use PRIME render-node buffers. Modern clients
	 * continue to use the single linux-dmabuf global. */
	if (wlr_renderer_get_drm_fd(server.renderer) >= 0 &&
	    !wlr_drm_create(server.wl_display, server.renderer)) {
		shale_log_error("failed to initialize legacy DRM PRIME buffers");
		return 1;
	}

	server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);
	if (server.allocator == NULL) {
		shale_log_error("failed to create wlr_allocator");
		return 1;
	}

	server.compositor = wlr_compositor_create(server.wl_display, 5, server.renderer);
	wlr_subcompositor_create(server.wl_display);
	wlr_data_device_manager_create(server.wl_display);
	wlr_viewporter_create(server.wl_display);
	wlr_presentation_create(server.wl_display, server.backend, 2);
	wlr_fractional_scale_manager_v1_create(server.wl_display, 1);
	wlr_alpha_modifier_v1_create(server.wl_display);
	server.linux_dmabuf =
	    wlr_linux_dmabuf_v1_create_with_renderer(server.wl_display, 5, server.renderer);
	/* Export only the next newly composed output buffer. The session lock
	 * layer therefore covers this path just as it covers screencopy. */
	if (!wlr_export_dmabuf_manager_v1_create(server.wl_display)) {
		shale_log_error("failed to initialize DMA-BUF output export");
		return 1;
	}
	server.screencopy_manager = wlr_screencopy_manager_v1_create(server.wl_display);
	server.foreign_toplevel_manager = wlr_foreign_toplevel_manager_v1_create(server.wl_display);
	server.ext_foreign_toplevel_list =
	    wlr_ext_foreign_toplevel_list_v1_create(server.wl_display, 1);
	server.ext_image_copy_capture_manager =
	    wlr_ext_image_copy_capture_manager_v1_create(server.wl_display, 1);
	if (server.ext_image_copy_capture_manager != NULL) {
		server.new_capture_session.notify = handle_new_capture_session;
		wl_signal_add(&server.ext_image_copy_capture_manager->events.new_session,
			      &server.new_capture_session);
	}
	server.ext_output_image_capture_source_manager =
	    wlr_ext_output_image_capture_source_manager_v1_create(server.wl_display, 1);
	server.ext_foreign_toplevel_image_capture_source_manager =
	    wlr_ext_foreign_toplevel_image_capture_source_manager_v1_create(server.wl_display, 1);
	if (server.ext_foreign_toplevel_image_capture_source_manager != NULL) {
		server.ext_foreign_toplevel_image_capture_source_request.notify =
		    handle_ext_foreign_toplevel_image_capture_source_request;
		wl_signal_add(
		    &server.ext_foreign_toplevel_image_capture_source_manager->events.new_request,
		    &server.ext_foreign_toplevel_image_capture_source_request);
	}
	server.security_context_manager = wlr_security_context_manager_v1_create(server.wl_display);
	if (server.security_context_manager == NULL) {
		shale_log_error("failed to create security context manager");
		return 1;
	}
	wl_display_set_global_filter(server.wl_display, shale_filter_global, &server);
	wlr_single_pixel_buffer_manager_v1_create(server.wl_display);
	server.gamma_control_manager = wlr_gamma_control_manager_v1_create(server.wl_display);
	server.session_lock_manager = wlr_session_lock_manager_v1_create(server.wl_display);
	wlr_data_control_manager_v1_create(server.wl_display);
	server.idle_notifier = wlr_idle_notifier_v1_create(server.wl_display);
	server.cursor_shape_manager = wlr_cursor_shape_manager_v1_create(server.wl_display, 1);
	server.tablet_manager = wlr_tablet_v2_create(server.wl_display);

	server.output_layout = wlr_output_layout_create(server.wl_display);
	server.xdg_output_manager =
	    wlr_xdg_output_manager_v1_create(server.wl_display, server.output_layout);
	server.xwayland_layout = wlr_output_layout_create(server.wl_display);
	server.xwayland_xdg_output_manager =
	    wlr_xdg_output_manager_v1_create(server.wl_display, server.xwayland_layout);

	server.scene = wlr_scene_create();
	if (server.scene == NULL || !shale_fx_scene_init(&server)) {
		shale_log_error("failed to create SceneFX scene layers");
		return 1;
	}
	server.scene->restack_xwayland_surfaces = false; /* shale_xwayland_restack does it */
	/* SceneFX currently renders its default SDR gamma-2.2/sRGB-primary
	 * space. Do not advertise HDR, ICC or transformations it cannot
	 * perform. */
	const enum wp_color_manager_v1_render_intent color_intents[] = {
	    WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL};
	const enum wp_color_manager_v1_transfer_function color_tfs[] = {
	    WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22};
	const enum wp_color_manager_v1_primaries color_primaries[] = {
	    WP_COLOR_MANAGER_V1_PRIMARIES_SRGB};
	struct wlr_color_manager_v1_options color_options = {.features.parametric = true,
							     .render_intents = color_intents,
							     .render_intents_len = 1,
							     .transfer_functions = color_tfs,
							     .transfer_functions_len = 1,
							     .primaries = color_primaries,
							     .primaries_len = 1};
	struct wlr_color_manager_v1 *color_manager =
	    wlr_color_manager_v1_create(server.wl_display, 1, &color_options);
	if (!color_manager) {
		shale_log_error("failed to initialize SDR color management");
		return 1;
	}
	wlr_scene_set_color_manager_v1(server.scene, color_manager);

	if (server.linux_dmabuf != NULL) {
		wlr_scene_set_linux_dmabuf_v1(server.scene, server.linux_dmabuf);
	}
	if (server.gamma_control_manager != NULL) {
		wlr_scene_set_gamma_control_manager_v1(server.scene, server.gamma_control_manager);
	}
	server.scene_layout = wlr_scene_attach_output_layout(server.scene, server.output_layout);

	shale_config_init(&server);
	shale_fx_blur_configure(&server);
	shale_anim_profile_store_init(&server);
	shale_monitor_profile_store_init(&server);
	shale_workspace_group_store_init(&server);
	wl_list_init(&server.autostart_commands);
	wl_list_init(&server.lua_modules);
	shale_rule_init(&server);
	shale_bindings_init(&server);
	shale_bindings_add_defaults(&server);
	shale_easymotion_init(&server);
	shale_overview_init(&server);
	wl_list_init(&server.floating.entries);
	wl_list_init(&server.capture_toplevels);
	shale_monitor_init_single(&server);
	shale_events_init(&server);
	shale_output_init(&server);
	shale_output_management_init(&server);
	shale_scratchpad_init(&server);
	shale_layer_shell_init(&server);
	shale_session_lock_init(&server);
	shale_surface_init(&server);
	shale_animation_init(&server);
	shale_idle_init(&server);
	shale_seat_init(&server);
	shale_input_init(&server);
	bool started = start(&server);
	if (started) {
		shale_xwayland_update(&server);
		shale_session_start();
		if (startup_cmd) {
			shale_spawn_command(&server, startup_cmd);
		}
		shale_autostart_run(&server);

		shale_log_info("Running shale on WAYLAND_DISPLAY=%s", getenv("WAYLAND_DISPLAY"));
		wl_display_run(server.wl_display);
	}

	shale_child_terminate_all(&server);

	shale_events_finish(&server);
	shale_lua_finish(&server);
	shale_idle_finish(&server);
	shale_ipc_finish(&server);
	shale_easymotion_finish(&server);
	shale_overview_finish(&server);
	shale_bindings_finish(&server);
	shale_xwayland_finish(&server);
	/* Destroy clients while protocol state is live; detach listeners before
	 * destroying their protocol and backend owners. */
	wl_display_destroy_clients(server.wl_display);
	shale_protocols_finish(&server);
	shale_input_finish(&server);
	shale_output_finish(&server);
	wlr_backend_destroy(server.backend);
	/* Pinned SceneFX omits this listener from its scene destructor. Detach
	 * before freeing the scene so display teardown cannot call freed
	 * memory. */
	if (server.scene->color_manager_v1) {
		wl_list_remove(&server.scene->WLR_PRIVATE.color_manager_v1_destroy.link);
		server.scene->color_manager_v1 = NULL;
	}
	shale_scene_close_snapshots_finish(&server);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wlr_xcursor_manager_destroy(server.cursor_mgr);
	shale_seat_finish(&server);
	wlr_cursor_destroy(server.cursor);
	wlr_allocator_destroy(server.allocator);
	if (server.render_timer != NULL) {
		wlr_render_timer_destroy(server.render_timer);
	}
	wlr_renderer_destroy(server.renderer);
	/* Remaining wlroots global listeners must be removed before display
	 * destroy. */
	shale_surface_finish(&server);
	shale_layer_shell_finish(&server);
	shale_session_lock_finish(&server);
	shale_image_copy_capture_finish(&server);
	shale_ext_foreign_toplevel_image_capture_source_finish(&server);
	wl_display_destroy(server.wl_display);
	return started ? 0 : 1;
}
