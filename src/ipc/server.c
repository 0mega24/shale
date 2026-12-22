// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* accept4 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

#include "ipc.h"
#include "socket_path.h"
#include "wire.h"

/* A reader that falls this far behind is disconnected, so it cannot hold shale's memory. */
#define MAX_QUEUED_OUTPUT ((size_t)16 * 1024 * 1024)

/* RFC 3629: validates the raw byte stream, including embedded NULs (valid
 * one-byte code points used here as argv separators). */
static bool is_valid_utf8(const uint8_t *buf, size_t len) {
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

void ipc_server_close_connection(struct shale_ipc_connection *conn) {
	/* A command runs on this connection: its handler closes it when the command returns. */
	if (conn->busy) {
		conn->dead = true;
		return;
	}
	wl_list_remove(&conn->link);
	if (conn->source != NULL) {
		wl_event_source_remove(conn->source);
	}
	close(conn->fd);
	free(conn->inbuf);
	free(conn->outbuf);
	free(conn);
}

static void update_events(struct shale_ipc_connection *conn) {
	if (conn->source == NULL) {
		return;
	}
	uint32_t mask = conn->close_when_flushed ? 0 : WL_EVENT_READABLE;
	if (conn->outbuf_len > conn->outbuf_off) {
		mask |= WL_EVENT_WRITABLE;
	}
	wl_event_source_fd_update(conn->source, mask);
}

/* Writes queued output. False when the connection failed or is done, and was closed. */
static bool flush_output(struct shale_ipc_connection *conn) {
	while (conn->outbuf_off < conn->outbuf_len) {
		ssize_t n = write(conn->fd, conn->outbuf + conn->outbuf_off,
				  conn->outbuf_len - conn->outbuf_off);
		if (n < 0 && errno == EINTR) {
			continue;
		}
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			update_events(conn);
			return true;
		}
		if (n <= 0) {
			ipc_server_close_connection(conn);
			return false;
		}
		conn->outbuf_off += (size_t)n;
	}
	conn->outbuf_off = 0;
	conn->outbuf_len = 0;
	if (conn->close_when_flushed) {
		ipc_server_close_connection(conn);
		return false;
	}
	update_events(conn);
	return true;
}

bool ipc_server_send(struct shale_ipc_connection *conn, const struct iovec *iov, int iovcnt) {
	if (conn->dead) {
		return false;
	}
	size_t total = 0;
	for (int i = 0; i < iovcnt; i++) {
		total += iov[i].iov_len;
	}
	size_t sent = 0;
	/* Queued output goes first, so only an empty queue may write directly. */
	if (conn->outbuf_len == conn->outbuf_off) {
		ssize_t n = writev(conn->fd, iov, iovcnt);
		if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
			ipc_server_close_connection(conn);
			return false;
		}
		if (n > 0) {
			sent = (size_t)n;
		}
	}
	if (sent == total) {
		return true;
	}
	size_t need = total - sent;
	size_t queued = conn->outbuf_len - conn->outbuf_off;
	/* A command connection queues one response of any size; only a subscriber can fall behind
	 * without end. */
	if (conn->subscribed && queued + need > MAX_QUEUED_OUTPUT) {
		ipc_server_close_connection(conn);
		return false;
	}
	if (conn->outbuf_len + need > conn->outbuf_cap && conn->outbuf_off > 0) {
		memmove(conn->outbuf, conn->outbuf + conn->outbuf_off, queued);
		conn->outbuf_off = 0;
		conn->outbuf_len = queued;
	}
	if (conn->outbuf_len + need > conn->outbuf_cap) {
		size_t cap = conn->outbuf_cap * 2;
		if (cap < conn->outbuf_len + need) {
			cap = conn->outbuf_len + need;
		}
		conn->outbuf = shale_xrealloc(conn->outbuf, cap);
		conn->outbuf_cap = cap;
	}
	for (int i = 0; i < iovcnt; i++) {
		size_t skip = sent < iov[i].iov_len ? sent : iov[i].iov_len;
		sent -= skip;
		if (skip == iov[i].iov_len) {
			continue; /* written already, or empty (a response without payload) */
		}
		memcpy(conn->outbuf + conn->outbuf_len, (const char *)iov[i].iov_base + skip,
		       iov[i].iov_len - skip);
		conn->outbuf_len += iov[i].iov_len - skip;
	}
	update_events(conn);
	return true;
}

static bool send_response(struct shale_ipc_connection *conn, struct ipc_response *resp) {
	static const char too_large[] = "response too large";
	uint8_t status = (uint8_t)resp->status;
	const char *payload = resp->payload;
	size_t len = payload != NULL ? strlen(payload) : 0;
	if (len > IPC_MAX_MESSAGE_SIZE) {
		status = IPC_EXEC_ERROR;
		payload = too_large;
		len = sizeof(too_large) - 1;
	}
	unsigned char len_le[4];
	ipc_put_le32(len_le, (uint32_t)len);
	struct iovec iov[3] = {
	    {&status, sizeof(status)}, {len_le, sizeof(len_le)}, {(void *)payload, len}};
	return ipc_server_send(conn, iov, 3);
}

/* Signature fixed by wl_event_loop_fd_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_connection_data(int fd, uint32_t mask, void *data) {
	struct shale_ipc_connection *conn = data;

	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		ipc_server_close_connection(conn);
		return 0;
	}
	if ((mask & WL_EVENT_WRITABLE) && !flush_output(conn)) {
		return 0;
	}
	if (!(mask & WL_EVENT_READABLE) || conn->close_when_flushed) {
		return 0;
	}

	uint8_t chunk[4096];
	ssize_t n = read(fd, chunk, sizeof(chunk));
	if (n <= 0) {
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
			return 0;
		}
		ipc_server_close_connection(conn);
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

	while (conn->inbuf_len >= 4) {
		uint32_t payload_len = ipc_get_le32(conn->inbuf);
		if (payload_len > IPC_MAX_MESSAGE_SIZE) {
			ipc_server_close_connection(conn);
			return 0;
		}
		if (conn->inbuf_len < 4 + (size_t)payload_len) {
			break;
		}

		/* Each argument ends in NUL, so a payload with an open last argument is malformed.
		 */
		if ((payload_len > 0 && conn->inbuf[4 + payload_len - 1] != '\0') ||
		    !is_valid_utf8(conn->inbuf + 4, payload_len)) {
			ipc_server_close_connection(conn);
			return 0;
		}

		char *payload = shale_xmalloc((size_t)payload_len + 1);
		memcpy(payload, conn->inbuf + 4, payload_len);
		payload[payload_len] = '\0';

		char *argv[IPC_MAX_ARGV];
		int argc = 0;
		char *p = payload;
		char *end = payload + payload_len;
		while (p < end && argc < IPC_MAX_ARGV) {
			argv[argc++] = p;
			p += strlen(p) + 1;
		}

		struct ipc_command cmd;
		char errbuf[256];
		struct ipc_response resp;
		if (p < end) {
			snprintf(errbuf, sizeof(errbuf), "too many arguments (max %d)",
				 IPC_MAX_ARGV);
			resp = (struct ipc_response){IPC_PARSE_ERROR, strdup(errbuf)};
		} else if (!ipc_parse(argc, argv, &cmd, errbuf, sizeof(errbuf))) {
			resp = (struct ipc_response){IPC_PARSE_ERROR, strdup(errbuf)};
		} else {
			conn->busy = true;
			resp = ipc_exec(conn->server, &cmd, conn);
			conn->busy = false;
			if (conn->server->ipc.check_model && !shale_model_check(conn->server)) {
				shale_log_error("model: broken after IPC command '%s'", argv[0]);
				abort();
			}
		}
		if (conn->dead) {
			free(resp.payload);
			free(payload);
			ipc_server_close_connection(conn);
			return 0;
		}

		bool sent = send_response(conn, &resp);
		free(resp.payload);
		free(payload);
		if (!sent) {
			return 0;
		}

		size_t consumed = 4 + (size_t)payload_len;
		memmove(conn->inbuf, conn->inbuf + consumed, conn->inbuf_len - consumed);
		conn->inbuf_len -= consumed;

		if (!conn->subscribed) {
			/* One command per connection: close once the response is out. */
			conn->close_when_flushed = true;
			flush_output(conn);
			return 0;
		}
	}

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
		ipc_server_close_connection(conn);
	}

	return 0;
}

static bool unix_addr(struct sockaddr_un *addr, const char *path) {
	*addr = (struct sockaddr_un){.sun_family = AF_UNIX};
	size_t len = strlen(path);
	if (len >= sizeof(addr->sun_path)) {
		return false;
	}
	memcpy(addr->sun_path, path, len + 1);
	return true;
}

/* A live shale answers connect(); a stale file left by a crash does not. */
static bool socket_answers(const char *path) {
	struct sockaddr_un addr;
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	bool answers = fd >= 0 && unix_addr(&addr, path) &&
		       connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0;
	if (fd >= 0) {
		close(fd);
	}
	return answers;
}

bool shale_ipc_init(struct shale_server *server) {
	signal(SIGPIPE, SIG_IGN);
	wl_list_init(&server->ipc.connections);
	server->ipc.listen_fd = -1;
	server->ipc.listen_source = NULL;
	const char *check_model = getenv("SHALE_CHECK_MODEL");
	server->ipc.check_model = check_model != NULL && strcmp(check_model, "1") == 0;

	snprintf(server->ipc.socket_path, sizeof(server->ipc.socket_path), "%s/" IPC_SOCKET_NAME,
		 ipc_runtime_dir());
	/* Another shale (a nested 'make run') owns the default path: never take it. */
	if (socket_answers(server->ipc.socket_path)) {
		snprintf(server->ipc.socket_path, sizeof(server->ipc.socket_path),
			 "%s/" IPC_SOCKET_NAME "-%d", ipc_runtime_dir(), (int)getpid());
	}

	/* bind() creates the path before listen(): a client that connects in between gets
	 * ECONNREFUSED. Bind a temporary path and rename it, so the real path always listens. */
	char tmp_path[sizeof(server->ipc.socket_path) + 4];
	snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", server->ipc.socket_path);
	unlink(tmp_path);

	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd < 0) {
		return false;
	}

	struct sockaddr_un addr;
	if (!unix_addr(&addr, tmp_path)) {
		close(fd);
		return false;
	}

	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		close(fd);
		return false;
	}
	if (listen(fd, 16) != 0 || rename(tmp_path, server->ipc.socket_path) != 0) {
		close(fd);
		unlink(tmp_path);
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
		ipc_server_close_connection(conn);
	}
	if (server->ipc.listen_source != NULL) {
		wl_event_source_remove(server->ipc.listen_source);
	}
	if (server->ipc.listen_fd >= 0) {
		close(server->ipc.listen_fd);
		unlink(server->ipc.socket_path);
	}
}
