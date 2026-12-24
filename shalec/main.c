// SPDX-License-Identifier: BSD-2-Clause
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <yyjson.h>

#include "events/socket_path.h"

/* Where the environment says, else in the runtime folder. -1 when it does not answer. */
static int connect_to_shale(void) {
	const char *from_env = getenv("SHALE_STREAM");
	const char *folder = getenv("XDG_RUNTIME_DIR");
	char path[256];
	int length;
	if (from_env != NULL && from_env[0] != '\0') {
		length = snprintf(path, sizeof(path), "%s", from_env);
	} else if (folder != NULL) {
		length = snprintf(path, sizeof(path), "%s/%s", folder, STREAM_SOCKET_NAME);
	} else {
		fprintf(stderr, "shalec: XDG_RUNTIME_DIR is not set\n");
		return -1;
	}
	struct sockaddr_un addr = {.sun_family = AF_UNIX};
	if (length < 0 || (size_t)length >= sizeof(addr.sun_path)) {
		fprintf(stderr, "shalec: socket path too long\n");
		return -1;
	}
	memcpy(addr.sun_path, path, (size_t)length + 1);

	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("socket");
		return -1;
	}
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		perror("connect");
		close(fd);
		return -1;
	}
	return fd;
}

static bool has_type(yyjson_val *message, const char *type) {
	return yyjson_equals_str(yyjson_obj_get(message, "type"), type);
}

static const char *text_of(yyjson_val *message, const char *key) {
	const char *text = yyjson_get_str(yyjson_obj_get(message, key));
	return text != NULL ? text : "";
}

enum request { COMMAND, WATCH, WATCH_ONCE };

/* Prints a line of the state. The exit status when it is the last one, else -1. */
static int print_line(const char *line, yyjson_val *message, enum request request) {
	bool failed = has_type(message, "error");
	if (request == WATCH_ONCE && !failed && !has_type(message, "full")) {
		return -1;
	}
	fputs(line, stdout);
	fflush(stdout);
	if (failed) {
		return 1;
	}
	return request == WATCH_ONCE ? 0 : -1;
}

/* Prints the answer to the command. The exit status, or -1 when the line is not the answer. */
static int print_answer(yyjson_val *message) {
	if (has_type(message, "error")) {
		fprintf(stderr, "%s\n", text_of(message, "message"));
		return 1;
	}
	if (!has_type(message, "done")) {
		return -1;
	}
	if (yyjson_is_true(yyjson_obj_get(message, "ok"))) {
		fputs(text_of(message, "output"), stdout);
		return 0;
	}
	fprintf(stderr, "%s\n", text_of(message, "error"));
	return 1;
}

/* Sends the request and prints what comes back: each line of a watch until shale ends, or one
 * answer. Returns the exit status. */
static int talk(const char *text, size_t length, enum request request) {
	int fd = connect_to_shale();
	if (fd < 0) {
		return 1;
	}
	/* When this fails, shale has closed the connection, and the lines below have the reason. */
	(void)!send(fd, text, length, MSG_NOSIGNAL);
	FILE *stream = fdopen(fd, "r");
	if (stream == NULL) {
		perror("fdopen");
		close(fd);
		return 1;
	}
	char *line = NULL;
	size_t capacity = 0;
	ssize_t n;
	int status = -1;
	while (status < 0 && (n = getline(&line, &capacity, stream)) > 0) {
		yyjson_doc *doc = yyjson_read(line, (size_t)n, 0);
		yyjson_val *message = yyjson_doc_get_root(doc);
		status =
		    request == COMMAND ? print_answer(message) : print_line(line, message, request);
		yyjson_doc_free(doc);
	}
	if (status < 0 && ferror(stream)) {
		perror("read");
		status = 1;
	} else if (status < 0 && request != WATCH) {
		fprintf(stderr, "shalec: connection closed before the answer\n");
		status = 1;
	}
	free(line);
	fclose(stream);
	return status < 0 ? 0 : status;
}

static int run_command(int argc, char **argv) {
	if (argc > IPC_MAX_ARGV) {
		fprintf(stderr, "shalec: a command has at most %d words\n", IPC_MAX_ARGV);
		return 1;
	}
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = yyjson_mut_obj(doc);
	yyjson_mut_doc_set_root(doc, root);
	yyjson_mut_obj_add_str(doc, root, "type", "do");
	yyjson_mut_val *args = yyjson_mut_obj_add_arr(doc, root, "args");
	for (int i = 0; i < argc; i++) {
		yyjson_mut_arr_add_str(doc, args, argv[i]);
	}
	size_t length;
	yyjson_write_err error;
	char *request =
	    yyjson_mut_write_opts(doc, YYJSON_WRITE_NEWLINE_AT_END, NULL, &length, &error);
	yyjson_mut_doc_free(doc);
	int status = 1;
	if (request == NULL && error.code == YYJSON_WRITE_ERROR_INVALID_STRING) {
		fprintf(stderr, "shalec: an argument is not valid UTF-8\n");
	} else if (request == NULL) {
		fprintf(stderr, "shalec: %s\n", error.msg);
	} else if (length > STREAM_MAX_LINE) {
		fprintf(stderr, "shalec: the command is longer than 65535 bytes\n");
	} else {
		status = talk(request, length, COMMAND);
	}
	free(request);
	return status;
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s SUBJECT [ARGS...]\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
		printf("usage: %s SUBJECT [ARGS...]\n"
		       "Send a command to the running shale compositor.\n"
		       "Subjects: node subspace workspace monitor query config "
		       "rule wm\n"
		       "          overview scratchpad lua\n"
		       "watch prints the state and each change, one JSON object on a line.\n"
		       "watch --once prints the state and ends.\n"
		       "See the shale IPC reference for each subject's "
		       "flags.\n"
		       "  -h, --help     show this help\n"
		       "  -v, --version  show the version\n",
		       argv[0]);
		return 0;
	}
	if (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "--version") == 0) {
		printf("shalec %s\n", SHALE_VERSION);
		return 0;
	}

	if (strcmp(argv[1], "watch") == 0) {
		bool once = argc == 3 && strcmp(argv[2], "--once") == 0;
		if (argc > 2 && !once) {
			fprintf(stderr, "%s: watch takes only --once\n", argv[0]);
			return 2;
		}
		static const char request[] = "{\"type\":\"watch\"}\n";
		return talk(request, sizeof(request) - 1, once ? WATCH_ONCE : WATCH);
	}
	return run_command(argc - 1, argv + 1);
}
