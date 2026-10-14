#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

#include "security-context-v1-client-protocol.h"

struct registry_state {
	struct wp_security_context_manager_v1 *security_manager;
	int capture_globals;
	int privileged_globals;
	uint32_t ext_control_id;
	struct wl_registry *registry;
	bool saw_security_manager;
};

static bool is_capture_global(const char *interface) {
	return strcmp(interface, "zwlr_screencopy_manager_v1") == 0 ||
	       strcmp(interface, "ext_image_copy_capture_manager_v1") == 0 ||
	       strcmp(interface,
		      "ext_output_image_capture_source_manager_v1") == 0 ||
	       strcmp(interface,
		      "ext_foreign_toplevel_image_capture_source_manager_v1") ==
		   0;
}

static bool is_privileged_global(const char *name) {
	const char *names[] = {"zwlr_data_control_manager_v1",
			       "ext_data_control_manager_v1",
			       "zwlr_output_manager_v1",
			       "zwlr_output_power_manager_v1",
			       "zwlr_gamma_control_manager_v1",
			       "zwlr_layer_shell_v1",
			       "ext_session_lock_manager_v1",
			       "zwp_virtual_keyboard_manager_v1",
			       "zwlr_virtual_pointer_manager_v1",
			       "zwp_input_method_manager_v2",
			       "ext_transient_seat_manager_v1",
			       "zwlr_export_dmabuf_manager_v1",
                               "wp_drm_lease_device_v1",
                               "ext_workspace_manager_v1",
                               "zwlr_foreign_toplevel_manager_v1"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strcmp(name, names[i]))
			return true;
	return false;
}

static void registry_global(void *data, struct wl_registry *registry,
			    uint32_t name, const char *interface,
			    uint32_t version) {
	struct registry_state *state = data;
	(void)version;
	if (is_privileged_global(interface))
		state->privileged_globals++;
	if (!strcmp(interface, "ext_data_control_manager_v1"))
		state->ext_control_id = name;
	if (is_capture_global(interface)) {
		state->capture_globals++;
	}
	if (strcmp(interface, wp_security_context_manager_v1_interface.name) ==
	    0) {
		state->saw_security_manager = true;
		state->security_manager = wl_registry_bind(
		    registry, name, &wp_security_context_manager_v1_interface,
		    1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
				   uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static bool collect_globals(struct wl_display *display,
			    struct registry_state *state) {
	struct wl_registry *registry = wl_display_get_registry(display);
	state->registry = registry;
	wl_registry_add_listener(registry, &registry_listener, state);
	return wl_display_roundtrip(display) >= 0;
}

int main(void) {
	struct wl_display *parent = wl_display_connect(NULL);
	if (parent == NULL) {
		fprintf(stderr, "security_context_client: cannot connect\n");
		return 1;
	}
	struct registry_state parent_state = {0};
	if (!collect_globals(parent, &parent_state) ||
	    parent_state.security_manager == NULL ||
	    parent_state.capture_globals < 4 ||
	    parent_state.privileged_globals < 7) {
		fprintf(
		    stderr,
		    "security_context_client: parent globals incomplete (%d)\n",
		    parent_state.capture_globals);
		return 1;
	}

	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	if (runtime_dir == NULL) {
		return 1;
	}
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int written =
	    snprintf(address.sun_path, sizeof(address.sun_path),
		     "%s/shale-security-%ld.sock", runtime_dir, (long)getpid());
	if (written < 0 || (size_t)written >= sizeof(address.sun_path)) {
		return 1;
	}
	unlink(address.sun_path);
	int listen_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (listen_fd < 0 ||
	    bind(listen_fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
	    listen(listen_fd, 1) < 0) {
		perror("security_context_client: listen socket");
		return 1;
	}
	int close_pipe[2];
	if (pipe2(close_pipe, O_CLOEXEC) < 0) {
		return 1;
	}
	struct wp_security_context_v1 *context =
	    wp_security_context_manager_v1_create_listener(
		parent_state.security_manager, listen_fd, close_pipe[0]);
	wp_security_context_v1_set_sandbox_engine(context, "org.flatpak");
	wp_security_context_v1_set_app_id(context, "org.shale.CaptureTest");
	wp_security_context_v1_set_instance_id(context, "capture-test-1");
	wp_security_context_v1_commit(context);
	if (wl_display_roundtrip(parent) < 0) {
		return 1;
	}

	int client_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (client_fd < 0 || connect(client_fd, (struct sockaddr *)&address,
				     sizeof(address)) < 0) {
		perror("security_context_client: sandbox connection");
		return 1;
	}
	struct wl_display *sandboxed = wl_display_connect_to_fd(client_fd);
	if (sandboxed == NULL) {
		return 1;
	}
	struct registry_state sandbox_state = {0};
	if (!collect_globals(sandboxed, &sandbox_state)) {
		return 1;
	}

	printf("sandbox capture-globals=%d security-manager=%s\n",
	       sandbox_state.capture_globals,
	       sandbox_state.saw_security_manager ? "visible" : "hidden");

	if (sandbox_state.privileged_globals != 0) {
		fprintf(stderr, "sandbox sees %d privileged desktop globals\\n",
			sandbox_state.privileged_globals);
		return 1;
	}
	/* A hidden global ID must also reject a guessed direct bind. */
	static const struct wl_interface ext_control_interface = {
	    .name = "ext_data_control_manager_v1",
	    .version = 1,
	};
	if (parent_state.ext_control_id == 0)
		return 1;
	wl_registry_bind(sandbox_state.registry, parent_state.ext_control_id,
			 &ext_control_interface, 1);
	if (wl_display_roundtrip(sandboxed) >= 0) {
		fprintf(stderr, "sandbox direct bind was accepted\\n");
		return 1;
	}
	printf("sandbox privileged-globals=0 direct-bind=denied\\n");
	wl_display_disconnect(sandboxed);
	close(close_pipe[1]);
	close(close_pipe[0]);
	close(listen_fd);
	unlink(address.sun_path);
	wl_display_disconnect(parent);
	return sandbox_state.capture_globals == 0 &&
		       !sandbox_state.saw_security_manager
		   ? 0
		   : 2;
}
