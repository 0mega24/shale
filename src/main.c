// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_drm.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_security_context_v1.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/util/log.h>
#include <wlr/version.h>

#include "shale.h"
#include "render/fx/scene.h"

static int handle_sigchld(int signal_number, void *data) {
	(void)signal_number;
	struct shale_server *server = data;
	shale_child_reap(&server->children);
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
	bool busy = errno == EBUSY && strstr(fmt, "Atomic commit failed") != NULL;
	switch (importance) {
	case WLR_ERROR:
		/* The retry tells whether a busy monitor is an error (shale_output_retry_frame). */
		level = busy ? SHALE_LOG_DEBUG : SHALE_LOG_ERROR;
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
	if (busy && importance == WLR_ERROR) {
		shale_output_log_busy();
	}
}

static void print_usage(FILE *out, const char *argv0) {
	fprintf(out,
		"usage: %s [options]\n"
		"       %s --check-config [<directory or init.lua>]\n"
		"  -d                 enable debug logging\n"
		"  -s <command>       run a command once the session starts\n"
		"  -l <file>          also log to <file> (rotated at 5 MiB)\n"
		"      --check-config print the errors in a config and exit (status 1 if any)\n"
		"      --no-hooks     do not run the on() and shale.after() functions of the config\n"
		"  -h, --help         show this help\n"
		"  -v, --version      show the version\n",
		argv0, argv0);
}

struct options {
	const char *startup_cmd, *log_path, *check_path;
	bool check_config, hooks_off;
	int status; /* when there is nothing to run */
};

/* False: main() returns the status. */
static bool parse_options(int argc, char *argv[], struct options *options) {
	static const struct option long_options[] = {
	    {"check-config", no_argument, NULL, 'c'},
	    {"no-hooks", no_argument, NULL, 'n'},
	    {"help", no_argument, NULL, 'h'},
	    {"version", no_argument, NULL, 'v'},
	    {0, 0, 0, 0},
	};
	int c;
	while ((c = getopt_long(argc, argv, "ds:l:hv", long_options, NULL)) != -1) {
		switch (c) {
		case 'd':
			shale_log_init(SHALE_LOG_DEBUG);
			wlr_log_init(WLR_DEBUG, handle_wlr_log);
			break;
		case 's':
			options->startup_cmd = optarg;
			break;
		case 'l':
			options->log_path = optarg;
			break;
		case 'c':
			options->check_config = true;
			break;
		case 'n':
			options->hooks_off = true;
			break;
		case 'h':
			print_usage(stdout, argv[0]);
			return false;
		case 'v':
			printf("shale %s (wlroots %s)\n", SHALE_VERSION, WLR_VERSION_STR);
			return false;
		default:
			print_usage(stderr, argv[0]);
			options->status = 2;
			return false;
		}
	}
	if (options->check_config && optind < argc) {
		options->check_path = argv[optind++];
	}
	if (optind < argc) {
		fprintf(stderr, "%s: unexpected argument '%s'\n", argv[0], argv[optind]);
		print_usage(stderr, argv[0]);
		options->status = 2;
		return false;
	}
	return true;
}

static void create_display(struct shale_server *server) {
	server->wl_display = wl_display_create();
	/* libwayland drops a client when its event buffer is full. The default of 4096 bytes is
	 * full after a moment of pointer motion over an app that is busy. */
	wl_display_set_default_max_buffer_size(server->wl_display, 1 << 20);
	wl_event_loop_add_signal(wl_display_get_event_loop(server->wl_display), SIGCHLD,
				 handle_sigchld, server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server->wl_display), SIGTERM,
				 handle_terminate_signal, server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server->wl_display), SIGINT,
				 handle_terminate_signal, server);
	shale_headless_init(server);
	wl_event_loop_add_signal(wl_display_get_event_loop(server->wl_display), SIGUSR1,
				 handle_lua_reload, server);
}

static bool create_renderer(struct shale_server *server) {
	server->backend =
	    wlr_backend_autocreate(wl_display_get_event_loop(server->wl_display), &server->session);
	if (server->backend == NULL) {
		shale_log_error("failed to create wlr_backend");
		return false;
	}

	server->renderer = fx_renderer_create(server->backend);
	if (server->renderer == NULL) {
		shale_log_error("shale cannot draw: there is no graphics card that it can use. "
				"WLR_RENDERER_FORCE_SOFTWARE=1 draws without one");
		return false;
	}
	/* The v5 dmabuf global below owns advertisement; the combined helper
	 * would additionally create a renderer-backed v4 global. */
	if (!wlr_renderer_init_wl_shm(server->renderer, server->wl_display)) {
		shale_log_error("failed to initialize shared-memory buffers");
		return false;
	}

	/* Legacy Mesa clients use PRIME render-node buffers. Modern clients
	 * continue to use the single linux-dmabuf global. */
	if (wlr_renderer_get_drm_fd(server->renderer) >= 0 &&
	    !wlr_drm_create(server->wl_display, server->renderer)) {
		shale_log_error("failed to initialize legacy DRM PRIME buffers");
		return false;
	}

	server->allocator = wlr_allocator_autocreate(server->backend, server->renderer);
	if (server->allocator == NULL) {
		shale_log_error("shale cannot draw: there is no memory for pictures. Without a "
				"graphics card it needs /dev/udmabuf");
		return false;
	}
	return true;
}

static bool create_globals(struct shale_server *server) {
	server->compositor = wlr_compositor_create(server->wl_display, 5, server->renderer);
	shale_context_init(server);
	wlr_subcompositor_create(server->wl_display);
	wlr_data_device_manager_create(server->wl_display);
	wlr_viewporter_create(server->wl_display);
	wlr_presentation_create(server->wl_display, server->backend, 2);
	wlr_fractional_scale_manager_v1_create(server->wl_display, 1);
	wlr_alpha_modifier_v1_create(server->wl_display);
	server->linux_dmabuf =
	    wlr_linux_dmabuf_v1_create_with_renderer(server->wl_display, 5, server->renderer);
	server->screencopy_manager = wlr_screencopy_manager_v1_create(server->wl_display);
	server->foreign_toplevel_manager =
	    wlr_foreign_toplevel_manager_v1_create(server->wl_display);
	server->ext_foreign_toplevel_list =
	    wlr_ext_foreign_toplevel_list_v1_create(server->wl_display, 1);
	shale_capture_init(server);
	server->security_context_manager =
	    wlr_security_context_manager_v1_create(server->wl_display);
	if (server->security_context_manager == NULL) {
		shale_log_error("failed to create security context manager");
		return false;
	}
	shale_global_filter_init(server);
	wlr_single_pixel_buffer_manager_v1_create(server->wl_display);
	server->gamma_control_manager = wlr_gamma_control_manager_v1_create(server->wl_display);
	server->session_lock_manager = wlr_session_lock_manager_v1_create(server->wl_display);
	wlr_data_control_manager_v1_create(server->wl_display);
	server->idle_notifier = wlr_idle_notifier_v1_create(server->wl_display);
	server->cursor_shape_manager = wlr_cursor_shape_manager_v1_create(server->wl_display, 1);
	server->tablet_manager = wlr_tablet_v2_create(server->wl_display);

	server->output_layout = wlr_output_layout_create(server->wl_display);
	server->xdg_output_manager =
	    wlr_xdg_output_manager_v1_create(server->wl_display, server->output_layout);
	server->xwayland_layout = wlr_output_layout_create(server->wl_display);
	server->xwayland_xdg_output_manager =
	    wlr_xdg_output_manager_v1_create(server->wl_display, server->xwayland_layout);
	return true;
}

static void init_parts(struct shale_server *server) {
	shale_config_init(server);
	shale_fx_blur_configure(server);
	shale_anim_profile_store_init(server);
	shale_rule_init(server);
	shale_bindings_init(server);
	shale_bindings_add_defaults(server);
	shale_overview_init(server);
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->outputs);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	shale_events_init(server);
	shale_output_init(server);
	shale_output_management_init(server);
	shale_layer_shell_init(server);
	shale_session_lock_init(server);
	shale_surface_init(server);
	shale_animation_init(server);
	shale_resizes_init(server);
	shale_idle_init(server);
	shale_battery_init(server);
	shale_seat_init(server);
	shale_input_init(server);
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

	shale_headless_start(server);
	if (shale_output_none_draws(server)) {
		shale_log_error(
		    "shale cannot draw in a window of this session: that needs a graphics card");
		return false;
	}

	shale_lua_init(server);
	/* No client has seen the globals yet. */
	if (!shale_scene_colors_init(server)) {
		return false;
	}
	shale_input_apply_startup_numlock(server);
	/* The first output to bind took focus; with the config applied, start on the primary. */
	shale_focus_monitor(server, shale_primary_monitor(server));
	shale_output_put_primary_first(server);
	if (!shale_stream_init(server)) {
		shale_log_error("failed to start the event stream socket");
		return false;
	}
	return true;
}

static void finish(struct shale_server *server) {
	shale_child_terminate_all(&server->children);

	shale_events_finish(server);
	shale_lua_finish(server);
	shale_battery_finish(server);
	shale_idle_finish(server);
	shale_overview_finish(server);
	shale_bindings_finish(server);
	shale_xwayland_finish(server);
	/* Destroy clients while protocol state is live; detach listeners before
	 * destroying their protocol and backend owners. */
	wl_display_destroy_clients(server->wl_display);
	shale_protocols_finish(server);
	shale_input_finish(server);
	shale_output_finish(server);
	wlr_backend_destroy(server->backend);
	shale_scene_finish(server);
	wlr_xcursor_manager_destroy(server->cursor_mgr);
	shale_seat_finish(server);
	wlr_cursor_destroy(server->cursor);
	wlr_allocator_destroy(server->allocator);
	shale_context_finish(server);
	wlr_renderer_destroy(server->renderer);
	/* Remaining wlroots global listeners must be removed before display
	 * destroy. */
	shale_surface_finish(server);
	shale_layer_shell_finish(server);
	shale_session_lock_finish(server);
	shale_capture_finish(server);
	shale_resizes_finish(server);
	wl_display_destroy(server->wl_display);
	/* Last, so that nothing above can read a monitor or a subspace that is gone. */
	shale_placement_finish(server);
}

int main(int argc, char *argv[]) {
	shale_log_init(SHALE_LOG_INFO);
	wlr_log_init(WLR_INFO, handle_wlr_log);
	struct options options = {.log_path = getenv("SHALE_LOG_FILE")};
	if (!parse_options(argc, argv, &options)) {
		return options.status;
	}
	if (options.check_config) {
		return shale_lua_check(options.check_path);
	}
	/* -l/SHALE_LOG_FILE mirrors all log output (shale's own plus
	 * wlroots', via handle_wlr_log above) into a size-rotated file; see
	 * shale_log_set_file(). Stderr output is unaffected either way. */
	if (options.log_path != NULL) {
		shale_log_set_file(options.log_path);
	}

	struct shale_server server = {.hooks_off = options.hooks_off};
	const char *check_model = getenv("SHALE_CHECK_MODEL");
	server.check_model = check_model != NULL && strcmp(check_model, "1") == 0;

	create_display(&server);
	if (!create_renderer(&server) || !create_globals(&server) || !shale_scene_init(&server)) {
		return 1;
	}
	init_parts(&server);
	bool started = start(&server);
	if (started) {
		shale_xwayland_update(&server);
		shale_session_start();
		if (options.startup_cmd != NULL) {
			shale_spawn_command(&server.children, options.startup_cmd);
		}
		shale_autostart_run(&server);

		shale_log_info("Running shale on WAYLAND_DISPLAY=%s", getenv("WAYLAND_DISPLAY"));
		wl_display_run(server.wl_display);
		shale_lua_run_exit(&server);
	}
	finish(&server);
	return started ? 0 : 1;
}
