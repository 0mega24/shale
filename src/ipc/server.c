// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* accept4 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "events/events.h"
#include "ipc.h"
#include "socket_path.h"
#include "wire.h"

/* RFC 3629: validates the raw byte stream, including embedded NULs (valid
 * one-byte code points used here as argv separators). */
bool ipc_is_valid_utf8(const uint8_t *buf, size_t len) {
	size_t i = 0;
	while (i < len) {
		uint8_t b0 = buf[i];
		size_t extra;
		uint32_t cp;
		uint32_t min_cp;
		if (b0 < 0x80) {
			i += 1;
			continue;
		} else if ((b0 & 0xE0) == 0xC0) {
			extra = 1;
			cp = b0 & 0x1F;
			min_cp = 0x80;
		} else if ((b0 & 0xF0) == 0xE0) {
			extra = 2;
			cp = b0 & 0x0F;
			min_cp = 0x800;
		} else if ((b0 & 0xF8) == 0xF0) {
			extra = 3;
			cp = b0 & 0x07;
			min_cp = 0x10000;
		} else {
			return false;
		}
		if (i + extra >= len) {
			return false;
		}
		for (size_t j = 1; j <= extra; j++) {
			uint8_t bn = buf[i + j];
			if ((bn & 0xC0) != 0x80) {
				return false;
			}
			cp = (cp << 6) | (bn & 0x3F);
		}
		if (cp < min_cp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
			return false;
		}
		i += extra + 1;
	}
	return true;
}

static void close_connection(struct shale_ipc_connection *conn) {
	wl_list_remove(&conn->link);
	if (conn->source != NULL) {
		wl_event_source_remove(conn->source);
	}
	close(conn->fd);
	free(conn->inbuf);
	free(conn->answer);
	free(conn);
}

/* Writes what the socket takes. The connection ends with the answer, or when the client is gone. */
static void write_answer(struct shale_ipc_connection *conn) {
	while (conn->written < conn->answer_len) {
		ssize_t n =
		    write(conn->fd, conn->answer + conn->written, conn->answer_len - conn->written);
		if (n < 0 && errno == EINTR) {
			continue;
		}
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			wl_event_source_fd_update(conn->source, WL_EVENT_WRITABLE);
			return;
		}
		if (n <= 0) {
			break;
		}
		conn->written += (size_t)n;
	}
	close_connection(conn);
}

static void set_answer(struct shale_ipc_connection *conn, const struct ipc_response *resp) {
	uint8_t status = (uint8_t)resp->status;
	const char *payload = resp->payload != NULL ? resp->payload : "";
	size_t len = strlen(payload);
	if (len > IPC_MAX_MESSAGE_SIZE) {
		status = IPC_EXEC_ERROR;
		payload = "response too large";
		len = strlen(payload);
	}
	conn->answer_len = 1 + 4 + len;
	conn->answer = shale_xmalloc(conn->answer_len);
	conn->answer[0] = status;
	ipc_put_le32(conn->answer + 1, (uint32_t)len);
	memcpy(conn->answer + 5, payload, len);
}

/* The payload has a NUL at its end. */
struct ipc_response shale_ipc_run(struct shale_server *server, int argc, char **argv,
				  bool window_ids) {
	struct ipc_command command;
	char error[256];
	if (!ipc_parse(argc, argv, &command, error, sizeof(error))) {
		return (struct ipc_response){IPC_PARSE_ERROR, strdup(error)};
	}
	command.window_ids = window_ids;
	return ipc_exec(server, &command);
}

static struct ipc_response run_payload(struct shale_server *server, char *payload, size_t len) {
	char *argv[IPC_MAX_ARGV];
	int argc = 0;
	char *p = payload, *end = payload + len;
	while (p < end && argc < IPC_MAX_ARGV) {
		argv[argc++] = p;
		p += strlen(p) + 1;
	}
	if (p < end) {
		char error[64];
		snprintf(error, sizeof(error), "too many arguments (max %d)", IPC_MAX_ARGV);
		return (struct ipc_response){IPC_PARSE_ERROR, strdup(error)};
	}
	return shale_ipc_run(server, argc, argv, false);
}

/* Signature fixed by wl_event_loop_fd_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_connection_data(int fd, uint32_t mask, void *data) {
	struct shale_ipc_connection *conn = data;

	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		close_connection(conn);
		return 0;
	}
	if (conn->answer != NULL) {
		write_answer(conn);
		return 0;
	}

	uint8_t chunk[4096];
	ssize_t n = read(fd, chunk, sizeof(chunk));
	if (n <= 0) {
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
			return 0;
		}
		close_connection(conn);
		return 0;
	}

	if (conn->inbuf_len + (size_t)n > conn->inbuf_cap) {
		/* Doubling: a 1 MiB message costs a few copies, not one per 4 KiB read. */
		conn->inbuf_cap = conn->inbuf_cap * 2 > conn->inbuf_len + (size_t)n
				      ? conn->inbuf_cap * 2
				      : conn->inbuf_len + (size_t)n;
		conn->inbuf = shale_xrealloc(conn->inbuf, conn->inbuf_cap);
	}
	memcpy(conn->inbuf + conn->inbuf_len, chunk, (size_t)n);
	conn->inbuf_len += (size_t)n;

	if (conn->inbuf_len < 4) {
		return 0;
	}
	uint32_t payload_len = ipc_get_le32(conn->inbuf);
	if (payload_len > IPC_MAX_MESSAGE_SIZE) {
		close_connection(conn);
		return 0;
	}
	if (conn->inbuf_len < 4 + (size_t)payload_len) {
		return 0;
	}
	/* Each argument ends in NUL, so a payload with an open last argument is malformed. */
	if ((payload_len > 0 && conn->inbuf[4 + payload_len - 1] != '\0') ||
	    !ipc_is_valid_utf8(conn->inbuf + 4, payload_len)) {
		close_connection(conn);
		return 0;
	}

	struct ipc_response resp = run_payload(conn->server, (char *)conn->inbuf + 4, payload_len);
	set_answer(conn, &resp);
	free(resp.payload);
	write_answer(conn);
	return 0;
}

/* Signature fixed by wl_event_loop_fd_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_accept(int fd, uint32_t mask, void *data) {
	struct shale_server *server = data;
	(void)mask;

	int client_fd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (client_fd < 0) {
		return 0;
	}

	struct shale_ipc_connection *conn = shale_xcalloc(1, sizeof(*conn));
	conn->server = server;
	conn->fd = client_fd;
	conn->inbuf_cap = 4096;
	conn->inbuf = shale_xmalloc(conn->inbuf_cap);
	wl_list_insert(&server->ipc.connections, &conn->link);

	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	conn->source =
	    wl_event_loop_add_fd(loop, client_fd, WL_EVENT_READABLE, handle_connection_data, conn);
	if (conn->source == NULL) {
		close_connection(conn);
	}

	return 0;
}

bool shale_ipc_init(struct shale_server *server) {
	signal(SIGPIPE, SIG_IGN);
	wl_list_init(&server->ipc.connections);
	server->ipc.listen_fd = -1;
	server->ipc.listen_source = NULL;
	const char *check_model = getenv("SHALE_CHECK_MODEL");
	server->ipc.check_model = check_model != NULL && strcmp(check_model, "1") == 0;

	int fd = shale_socket_listen(IPC_SOCKET_NAME, server->ipc.socket_path,
				     sizeof(server->ipc.socket_path));
	if (fd < 0) {
		return false;
	}

	server->ipc.listen_fd = fd;
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	server->ipc.listen_source =
	    wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, handle_accept, server);
	if (server->ipc.listen_source == NULL) {
		close(fd);
		server->ipc.listen_fd = -1;
		unlink(server->ipc.socket_path);
		return false;
	}

	/* Children and the session find this instance, not the default path. */
	setenv("SHALE_SOCKET", server->ipc.socket_path, true);
	return true;
}

void shale_ipc_finish(struct shale_server *server) {
	struct shale_ipc_connection *conn, *tmp;
	wl_list_for_each_safe(conn, tmp, &server->ipc.connections, link) {
		close_connection(conn);
	}
	if (server->ipc.listen_source != NULL) {
		wl_event_source_remove(server->ipc.listen_source);
	}
	if (server->ipc.listen_fd >= 0) {
		close(server->ipc.listen_fd);
		unlink(server->ipc.socket_path);
	}
}
