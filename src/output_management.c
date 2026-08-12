#include <stdlib.h>
#include <wlr/backend.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/util/log.h>

#include "shale.h"

static struct shale_output *output_for_wlr(struct shale_server *server,
					   struct wlr_output *wlr_output) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == wlr_output) {
			return output;
		}
	}
	return NULL;
}

void shale_output_management_update(struct shale_server *server) {
	if (server->output_manager == NULL || wl_list_empty(&server->outputs)) {
		return;
	}

	struct wlr_output_configuration_v1 *config =
	    wlr_output_configuration_v1_create();
	if (config == NULL) {
		shale_log_error(
		    "failed to create output-management configuration");
		return;
	}

	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		struct wlr_output_configuration_head_v1 *head =
		    wlr_output_configuration_head_v1_create(config,
							    output->wlr_output);
		if (head == NULL) {
			wlr_output_configuration_v1_destroy(config);
			shale_log_error(
			    "failed to create output-management head");
			return;
		}
		if (output->monitor != NULL) {
			head->state.x = output->monitor->rectangle.x;
			head->state.y = output->monitor->rectangle.y;
		}
	}

	wlr_output_manager_v1_set_configuration(server->output_manager, config);
}

static void apply_layout_head(struct shale_server *server,
			      struct wlr_output_configuration_head_v1 *head) {
	struct shale_output *output =
	    output_for_wlr(server, head->state.output);
	if (output == NULL) {
		return;
	}

	if (!head->state.enabled) {
		if (output->monitor != NULL) {
			shale_monitor_unbind_output(server, output->monitor);
			output->monitor = NULL;
		}
		wlr_output_layout_remove(server->output_layout,
					 output->wlr_output);
		return;
	}

	if (wlr_output_layout_add(server->output_layout, output->wlr_output,
				  head->state.x, head->state.y) == NULL) {
		shale_log_error("failed to place output %s in output layout",
				output->wlr_output->name);
		return;
	}

	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output,
				  &rect);
	if (output->monitor == NULL) {
		shale_monitor_bind_output(server, output,
					  output->wlr_output->name, rect);
	} else {
		output->monitor->rectangle = rect;
	}
	if (output->monitor != NULL) {
		shale_tree_relayout_monitor(server, output->monitor);
	}
}

static bool commit_configuration(struct shale_server *server,
				 struct wlr_output_configuration_v1 *config,
				 bool test_only) {
	if (server->backend == NULL) {
		return false;
	}
	size_t states_len = 0;
	struct wlr_backend_output_state *states =
	    wlr_output_configuration_v1_build_state(config, &states_len);
	if (states == NULL && states_len > 0) {
		return false;
	}

	bool ok;
	if (test_only) {
		ok = wlr_backend_test(server->backend, states, states_len);
	} else {
		ok = wlr_backend_commit(server->backend, states, states_len);
	}
	free(states);
	if (!ok || test_only) {
		return ok;
	}

	struct wlr_output_configuration_head_v1 *head;
	wl_list_for_each(head, &config->heads, link) {
		apply_layout_head(server, head);
	}
	return true;
}

static void output_manager_apply(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, output_manager_apply);
	struct wlr_output_configuration_v1 *config = data;

	if (commit_configuration(server, config, false)) {
		wlr_output_configuration_v1_send_succeeded(config);
		shale_output_management_update(server);
	} else {
		wlr_output_configuration_v1_send_failed(config);
	}
	wlr_output_configuration_v1_destroy(config);
}

static void output_manager_test(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, output_manager_test);
	struct wlr_output_configuration_v1 *config = data;

	if (commit_configuration(server, config, true)) {
		wlr_output_configuration_v1_send_succeeded(config);
	} else {
		wlr_output_configuration_v1_send_failed(config);
	}
	wlr_output_configuration_v1_destroy(config);
}

static void output_manager_destroy(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, output_manager_destroy);
	(void)data;

	wl_list_remove(&server->output_manager_apply.link);
	wl_list_remove(&server->output_manager_test.link);
	wl_list_remove(&server->output_manager_destroy.link);
	server->output_manager = NULL;
}

void shale_output_management_init(struct shale_server *server) {
	server->output_manager =
	    wlr_output_manager_v1_create(server->wl_display);
	if (server->output_manager == NULL) {
		shale_log_error(
		    "failed to create wlr-output-management manager");
		return;
	}

	server->output_manager_apply.notify = output_manager_apply;
	wl_signal_add(&server->output_manager->events.apply,
		      &server->output_manager_apply);
	server->output_manager_test.notify = output_manager_test;
	wl_signal_add(&server->output_manager->events.test,
		      &server->output_manager_test);
	server->output_manager_destroy.notify = output_manager_destroy;
	wl_signal_add(&server->output_manager->events.destroy,
		      &server->output_manager_destroy);

	shale_output_management_update(server);
}
