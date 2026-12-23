// SPDX-License-Identifier: BSD-2-Clause
/* Headless monitors: SHALE_HEADLESS_EXTRA_OUTPUTS at the start, SIGUSR2 adds one, SIGHUP removes
 * one. */
#include <signal.h>
#include <stdlib.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>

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

static struct wl_list runtime_headless_outputs = {&runtime_headless_outputs,
						  &runtime_headless_outputs};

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

void shale_headless_init(struct shale_server *server) {
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	wl_event_loop_add_signal(loop, SIGUSR2, handle_headless_output_add, server);
	wl_event_loop_add_signal(loop, SIGHUP, handle_headless_output_remove, server);
}

void shale_headless_start(struct shale_server *server) {
	const char *count = getenv("SHALE_HEADLESS_EXTRA_OUTPUTS");
	struct find_headless_ctx ctx = {count != NULL ? atoi(count) : 0};
	wlr_multi_for_each_backend(server->backend, add_headless_output, &ctx);
}
