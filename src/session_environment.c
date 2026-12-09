// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include "shale.h"

extern char **environ;
static bool import_environment(bool systemd) {
	char *argv[10];
	size_t count = 0;
	argv[count++] = "dbus-update-activation-environment";
	if (systemd) {
		argv[count++] = "--systemd";
	}
	const char *variables[] = {"WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP",
				   "XDG_SESSION_DESKTOP", "XDG_SESSION_TYPE"};
	for (size_t i = 0; i < sizeof(variables) / sizeof(variables[0]); i++) {
		if (getenv(variables[i])) {
			argv[count++] = (char *)variables[i];
		} else if (!strcmp(variables[i], "DISPLAY")) {
			argv[count++] = "DISPLAY=";
		}
	}
	argv[count] = NULL;
	pid_t pid;
	int error = posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);
	if (error) {
		shale_log_error("cannot start session environment import: %s", strerror(error));
		return false;
	}
	int status;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			return false;
		}
	}
	return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
bool shale_session_import_environment(void) {
	const char *session = getenv("SHALE_SESSION");
	if (!session || strcmp(session, "1") != 0) {
		return true;
	}
	/* Complete the import before launching startup clients. A non-systemd
	 * session still needs the D-Bus environment, so retry without
	 * --systemd. */
	if (import_environment(true) || import_environment(false)) {
		return true;
	}
	shale_log_error("session environment import failed; check D-Bus portal activation");
	return false;
}
