// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "shale.h"

extern char **environ;

static bool run(char *argv[]) {
	pid_t pid;
	int error = posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);
	if (error) {
		shale_log_error("cannot start %s: %s", argv[0], strerror(error));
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
	return run(argv);
}

/* shale-session sets SHALE_SESSION to its own pid, and exec keeps it. A shale inside a session
 * inherits the value of another process and must leave that session alone. */
static bool is_session(void) {
	const char *session = getenv("SHALE_SESSION");
	char pid[16];
	snprintf(pid, sizeof(pid), "%d", (int)getpid());
	return session != NULL && strcmp(session, pid) == 0;
}

/* Returns true when the systemd user manager has the environment too. */
bool shale_session_import_environment(void) {
	if (!is_session()) {
		return false;
	}
	/* Complete the import before launching startup clients. A non-systemd
	 * session still needs the D-Bus environment, so retry without
	 * --systemd. */
	if (import_environment(true)) {
		return true;
	}
	if (!import_environment(false)) {
		shale_log_error("session environment import failed; check D-Bus portal activation");
	}
	return false;
}

void shale_session_start(void) {
	if (!shale_session_import_environment()) {
		return;
	}
	/* Units of an earlier session hold a dead display. No wait for the start: a unit of the
	 * target can wait for this compositor, which does not serve clients yet. */
	run((char *[]){"systemctl", "--user", "stop", "graphical-session.target", NULL});
	if (!run((char *[]){"systemctl", "--user", "--no-block", "start", "shale-session.target",
			    NULL})) {
		shale_log_error("cannot start shale-session.target; portals may refuse to start");
	}
}
