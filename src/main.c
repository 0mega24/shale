#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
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

/* Reap every hotkey/scratchpad/-s child we fork-exec but never wait() on directly. */
static int handle_sigchld(int signal_number, void *data) {
	(void)signal_number;
	(void)data;
	while (waitpid(-1, NULL, WNOHANG) > 0) {
	}
	return 0;
}

int main(int argc, char *argv[]) {
	wlr_log_init(WLR_DEBUG, NULL);
	char *startup_cmd = NULL;

	int c;
	while ((c = getopt(argc, argv, "s:h")) != -1) {
		switch (c) {
		case 's':
			startup_cmd = optarg;
			break;
		default:
			printf("Usage: %s [-s startup command]\n", argv[0]);
			return 0;
		}
	}
	if (optind < argc) {
		printf("Usage: %s [-s startup command]\n", argv[0]);
		return 0;
	}

	struct shale_server server = {0};
	server.restart_argv = argv;

	server.wl_display = wl_display_create();
	wl_event_loop_add_signal(wl_display_get_event_loop(server.wl_display),
		SIGCHLD, handle_sigchld, NULL);
	server.backend = wlr_backend_autocreate(
		wl_display_get_event_loop(server.wl_display), &server.session);
	if (server.backend == NULL) {
		wlr_log(WLR_ERROR, "failed to create wlr_backend");
		return 1;
	}

	server.renderer = wlr_renderer_autocreate(server.backend);
	if (server.renderer == NULL) {
		wlr_log(WLR_ERROR, "failed to create wlr_renderer");
		return 1;
	}
	wlr_renderer_init_wl_display(server.renderer, server.wl_display);

	server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);
	if (server.allocator == NULL) {
		wlr_log(WLR_ERROR, "failed to create wlr_allocator");
		return 1;
	}

	server.compositor = wlr_compositor_create(server.wl_display, 5, server.renderer);
	wlr_subcompositor_create(server.wl_display);
	wlr_data_device_manager_create(server.wl_display);

	server.output_layout = wlr_output_layout_create(server.wl_display);

	server.scene = wlr_scene_create();
	server.scene_layout = wlr_scene_attach_output_layout(server.scene, server.output_layout);

	shale_config_init(&server);
	shale_rule_init(&server);
	shale_bindings_init(&server);
	wl_list_init(&server.floating.entries);
	shale_monitor_init_single(&server);
	shale_output_init(&server);
	shale_output_management_init(&server);
	shale_scratchpad_init(&server);
	shale_surface_init(&server);
	shale_seat_init(&server);
	shale_input_init(&server);
	shale_xwayland_update(&server);

	const char *socket = wl_display_add_socket_auto(server.wl_display);
	if (!socket) {
		wlr_backend_destroy(server.backend);
		return 1;
	}

	if (!wlr_backend_start(server.backend)) {
		wlr_backend_destroy(server.backend);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	/*
	 * The headless backend's autocreate default gives exactly one output;
	 * test/contract scripts that need a second (or third) real output for
	 * multi-monitor coverage ask for it explicitly, since there's no
	 * confirmed wlroots-side env var for this in the installed version.
	 * wlr_backend_autocreate always wraps the real backend(s) in a multi
	 * backend, so the headless backend itself has to be found via
	 * wlr_multi_for_each_backend rather than checked on server.backend
	 * directly.
	 */
	const char *extra_outputs_env = getenv("SHALE_HEADLESS_EXTRA_OUTPUTS");
	int extra_outputs = extra_outputs_env != NULL ? atoi(extra_outputs_env) : 0;
	if (extra_outputs > 0) {
		shale_add_headless_outputs(server.backend, extra_outputs);
	}

	if (!shale_ipc_init(&server)) {
		wlr_log(WLR_ERROR, "failed to start IPC socket");
		wl_display_destroy(server.wl_display);
		return 1;
	}

	setenv("WAYLAND_DISPLAY", socket, true);
	if (startup_cmd) {
		if (fork() == 0) {
			execl("/bin/sh", "/bin/sh", "-c", startup_cmd, (void *)NULL);
		}
	}

	wlr_log(WLR_INFO, "Running shale on WAYLAND_DISPLAY=%s", socket);
	wl_display_run(server.wl_display);

	shale_ipc_finish(&server);
	shale_bindings_finish(&server);
	shale_xwayland_finish(&server);
	wl_display_destroy_clients(server.wl_display);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wlr_xcursor_manager_destroy(server.cursor_mgr);
	wlr_cursor_destroy(server.cursor);
	wlr_allocator_destroy(server.allocator);
	wlr_renderer_destroy(server.renderer);
	wlr_backend_destroy(server.backend);
	wl_display_destroy(server.wl_display);
	return 0;
}
