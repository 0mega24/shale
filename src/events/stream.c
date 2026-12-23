// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* accept4 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <yyjson.h>

#include "events/events.h"

/* The event stream: one JSON object on each line, docs/ipc.md. A client that does not read has at
 * most one unsent message here. When it reads again, it gets one patch from what it has to the
 * newest state, so its memory does not grow with the number of changes. */

#define SOCKET_NAME "shale-stream"
#define MAX_CLIENTS 64
#define MAX_LINE ((size_t)64 * 1024)

struct stream_client {
	struct wl_list link;
	struct shale_events *events;
	int fd;
	struct wl_event_source *source;
	char *in; /* the start of a line */
	size_t in_length;
	char *out; /* the unsent message, or NULL */
	size_t out_length, out_sent;
	bool watches, has_state;
	uint64_t revision; /* of the state that it has */
	struct shale_known_ids known[SHALE_RECORD_KINDS];
};

struct shale_stream {
	int fd;
	struct wl_event_source *source;
	struct wl_list clients;
	int client_count;
	char path[256];
};

static void close_client(struct stream_client *client) {
	client->events->stream->client_count--;
	wl_list_remove(&client->link);
	if (client->source != NULL) {
		wl_event_source_remove(client->source);
	}
	close(client->fd);
	free(client->in);
	free(client->out);
	shale_known_ids_finish(client->known);
	free(client);
}

/* Writes what the socket takes. False when the client was closed. */
static bool flush(struct stream_client *client) {
	while (client->out != NULL) {
		ssize_t n = write(client->fd, client->out + client->out_sent,
				  client->out_length - client->out_sent);
		if (n < 0 && errno == EINTR) {
			continue;
		}
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			break;
		}
		if (n <= 0) {
			close_client(client);
			return false;
		}
		client->out_sent += (size_t)n;
		if (client->out_sent == client->out_length) {
			free(client->out);
			client->out = NULL;
		}
	}
	uint32_t mask = WL_EVENT_READABLE;
	if (client->out != NULL) {
		mask |= WL_EVENT_WRITABLE;
	}
	wl_event_source_fd_update(client->source, mask);
	return true;
}

/* Takes the message. False when the client was closed. */
static bool send_message(struct stream_client *client, char *message, size_t length) {
	client->out = message;
	client->out_length = length;
	client->out_sent = 0;
	return flush(client);
}

/* Brings the client to the newest state, unless it has not read the last message yet. */
static bool catch_up(struct stream_client *client) {
	const struct shale_events *events = client->events;
	if (!client->watches || client->out != NULL ||
	    (client->has_state && client->revision == events->revision)) {
		return true;
	}
	char *message;
	size_t length;
	if (client->has_state) {
		message = shale_patch_message(events, client->revision, client->known, &length);
	} else {
		message = shale_full_message(events, &length);
	}
	client->has_state = true;
	client->revision = events->revision;
	if (message == NULL) {
		return true;
	}
	shale_known_ids_update(events, client->known);
	return send_message(client, message, length);
}

void shale_stream_publish(struct shale_events *events) {
	if (events->stream == NULL) {
		return;
	}
	struct stream_client *client, *tmp;
	wl_list_for_each_safe(client, tmp, &events->stream->clients, link) {
		catch_up(client);
	}
}

/* The stream of this client is broken. It gets the reason if it has read all before. */
static void fail(struct stream_client *client, const char *message) {
	size_t length;
	char *line = shale_error_message(message, &length);
	if (client->out == NULL) {
		(void)!write(client->fd, line, length);
	}
	free(line);
	close_client(client);
}

/* False when the client was closed. */
static bool handle_line(struct stream_client *client, char *line, size_t length) {
	yyjson_doc *doc = yyjson_read(line, length, 0);
	yyjson_val *root = yyjson_doc_get_root(doc);
	bool object = yyjson_is_obj(root);
	bool watch = yyjson_equals_str(yyjson_obj_get(root, "type"), "watch");
	yyjson_doc_free(doc);
	if (!object) {
		fail(client, "not a JSON object");
		return false;
	}
	if (!watch && !client->watches) {
		fail(client, "the first message must be watch");
		return false;
	}
	client->watches = true;
	return catch_up(client); /* a message of another type is for a later shale */
}

static bool read_input(struct stream_client *client) {
	char *space = client->in + client->in_length;
	ssize_t n = read(client->fd, space, MAX_LINE - client->in_length);
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
		return true;
	}
	if (n <= 0) {
		close_client(client);
		return false;
	}
	client->in_length += (size_t)n;
	char *start = client->in, *stop = client->in + client->in_length, *newline;
	while ((newline = memchr(start, '\n', (size_t)(stop - start))) != NULL) {
		if (!handle_line(client, start, (size_t)(newline - start))) {
			return false;
		}
		start = newline + 1;
	}
	client->in_length = (size_t)(stop - start);
	memmove(client->in, start, client->in_length);
	if (client->in_length == MAX_LINE) {
		fail(client, "a line is longer than 65535 bytes");
		return false;
	}
	return true;
}

/* Signature fixed by wl_event_loop_fd_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_client(int fd, uint32_t mask, void *data) {
	struct stream_client *client = data;
	(void)fd;
	if ((mask & WL_EVENT_READABLE) && !read_input(client)) {
		return 0;
	}
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		close_client(client);
		return 0;
	}
	if ((mask & WL_EVENT_WRITABLE) && flush(client)) {
		catch_up(client);
	}
	return 0;
}

/* Signature fixed by wl_event_loop_fd_func_t. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_connection(int fd, uint32_t mask, void *data) {
	struct shale_events *events = data;
	(void)mask;
	int client_fd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (client_fd < 0) {
		return 0;
	}
	struct stream_client *client = shale_xcalloc(1, sizeof(*client));
	client->events = events;
	client->fd = client_fd;
	wl_list_insert(&events->stream->clients, &client->link);
	if (++events->stream->client_count > MAX_CLIENTS) {
		fail(client, "too many clients");
		return 0;
	}
	client->in = shale_xmalloc(MAX_LINE);
	client->source = wl_event_loop_add_fd(wl_display_get_event_loop(events->server->wl_display),
					      client_fd, WL_EVENT_READABLE, handle_client, client);
	if (client->source == NULL) {
		close_client(client);
		return 0;
	}
	size_t length;
	char *hello = shale_hello_message(&length);
	send_message(client, hello, length);
	return 0;
}

bool shale_stream_init(struct shale_server *server) {
	struct shale_events *events = server->events;
	struct shale_stream *stream = shale_xcalloc(1, sizeof(*stream));
	wl_list_init(&stream->clients);
	stream->fd = shale_listen(SOCKET_NAME, 0600, stream->path, sizeof(stream->path));
	if (stream->fd < 0) {
		free(stream);
		return false;
	}
	events->stream = stream;
	stream->source =
	    wl_event_loop_add_fd(wl_display_get_event_loop(server->wl_display), stream->fd,
				 WL_EVENT_READABLE, handle_connection, events);
	/* Children and the session find this instance, not the default path. */
	setenv("SHALE_STREAM", stream->path, true);
	return stream->source != NULL;
}

void shale_stream_finish(struct shale_server *server) {
	struct shale_stream *stream = server->events->stream;
	if (stream == NULL) {
		return;
	}
	struct stream_client *client, *tmp;
	wl_list_for_each_safe(client, tmp, &stream->clients, link) {
		close_client(client);
	}
	if (stream->source != NULL) {
		wl_event_source_remove(stream->source);
	}
	close(stream->fd);
	unlink(stream->path);
	free(stream);
	server->events->stream = NULL;
}
