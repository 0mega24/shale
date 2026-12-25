// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* accept4 */
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <yyjson.h>

#include "events.h"
#include "socket_path.h"

/* The event stream: one JSON object on each line, docs/stream.md. A client that does not read has
 * at most one unsent message here. When it reads again, it gets one patch from what it has to the
 * newest state, so its memory does not grow with the number of changes. Nor does it with the number
 * of commands: shale takes the next line only after it wrote the answer to the last one. */

#define MAX_CLIENTS 256 /* each takes two file descriptors */
#define MAX_WATCHERS 64
#define ACCEPT_PAUSE_MS 100

struct stream_client {
	struct wl_list link;
	struct shale_events *events;
	int fd;
	struct wl_event_source *source;
	char *in; /* the start of a line */
	size_t in_length;
	char *out; /* the unsent message, or NULL */
	size_t out_length, out_sent;
	bool watches;
	uint64_t revision;	     /* of the state that it has, 0 for none */
	struct yyjson_mut_doc *done; /* the answer to its command, or NULL */
	uint64_t done_revision;	     /* 0 until the turn of the command ends */
	struct shale_known_ids known[SHALE_RECORD_KINDS];
};

struct shale_stream {
	int fd;
	struct wl_event_source *source;
	struct wl_event_source *resume; /* a timer: takes clients again */
	struct wl_list clients;
	char path[256];
};

static void close_client(struct stream_client *client) {
	if (client->watches) {
		client->events->watchers--;
		shale_events_changed(client->events->server, 0);
	}
	wl_list_remove(&client->link);
	if (client->source != NULL) {
		wl_event_source_remove(client->source);
	}
	close(client->fd);
	free(client->in);
	free(client->out);
	yyjson_mut_doc_free(client->done);
	shale_known_ids_finish(client->known);
	free(client);
}

static bool has_line(const struct stream_client *client) {
	return memchr(client->in, '\n', client->in_length) != NULL;
}

static void update_events(struct stream_client *client) {
	uint32_t mask = 0;
	bool ready = client->done == NULL;
	bool line = has_line(client);
	if (ready && !line) {
		mask |= WL_EVENT_READABLE;
	}
	if (client->out != NULL || (ready && line)) {
		mask |= WL_EVENT_WRITABLE; /* a line that waits gets its own turn */
	}
	wl_event_source_fd_update(client->source, mask);
}

/* Writes what the socket takes. False when the client was closed. */
static bool send_waiting(struct stream_client *client) {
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
	return true;
}

/* Takes the message. False when the client was closed. */
static bool send_message(struct stream_client *client, char *message, size_t length) {
	client->out = message;
	client->out_length = length;
	client->out_sent = 0;
	return send_waiting(client);
}

/* What brings the client to the newest state, or NULL. */
static char *state_message(struct stream_client *client, size_t *length) {
	const struct shale_events *events = client->events;
	char *message;
	if (client->revision == 0) {
		message = shale_full_message(events, length);
	} else {
		message = shale_patch_message(events, client->revision, client->known, length);
	}
	client->revision = events->revision;
	if (message != NULL) {
		shale_known_ids_update(events, client->known);
	}
	return message;
}

/* The next message, or NULL. An answer comes after the state that its command made. A client that
 * reads slowly gets a newer state before it, and then the answer has the revision of that one. */
static char *next_message(struct stream_client *client, size_t *length) {
	uint64_t want = client->events->revision;
	if (client->done_revision != 0) {
		want = client->done_revision;
	}
	if (client->watches && client->revision == 0 && client->events->idle != NULL) {
		return NULL; /* the end of the turn adds the records that only a watcher needs */
	}
	if (client->watches && client->revision < want) {
		char *message = state_message(client, length);
		if (message != NULL) {
			return message;
		}
	}
	if (client->done_revision == 0) {
		return NULL;
	}
	uint64_t revision = client->done_revision;
	if (client->revision > revision) {
		revision = client->revision;
	}
	char *message = shale_done_line(client->done, revision, length);
	client->done = NULL;
	client->done_revision = 0;
	return message;
}

/* Sends what the client has to get, until its socket is full. False when it was closed. */
static bool catch_up(struct stream_client *client) {
	while (client->out == NULL) {
		size_t length;
		char *message = next_message(client, &length);
		if (message == NULL) {
			break;
		}
		if (!send_message(client, message, length)) {
			return false;
		}
	}
	update_events(client);
	return true;
}

void shale_stream_publish(struct shale_events *events) {
	if (events->stream == NULL) {
		return;
	}
	struct stream_client *client, *tmp;
	wl_list_for_each_safe(client, tmp, &events->stream->clients, link) {
		if (client->done != NULL && client->done_revision == 0) {
			client->done_revision = events->revision;
		}
		catch_up(client);
	}
}

/* The stream of this client is broken. It gets the reason if it has read all before. */
static void fail_client(struct stream_client *client, const char *message) {
	size_t length;
	char *line = shale_error_message(message, &length);
	if (client->out == NULL) {
		(void)!write(client->fd, line, length);
	}
	free(line);
	close_client(client);
}

/* The words of a command. False when args is not a list of texts. */
static bool read_words(yyjson_val *args, char **argv, int *argc) {
	size_t count = yyjson_arr_size(args); /* 0 for another type */
	if (count == 0 || count > IPC_MAX_ARGV) {
		return false;
	}
	size_t i, max;
	yyjson_val *word;
	yyjson_arr_foreach(args, i, max, word) {
		const char *text = yyjson_get_str(word);
		if (text == NULL || strlen(text) != yyjson_get_len(word)) {
			return false; /* a NUL inside would cut it */
		}
		argv[i] = (char *)text;
	}
	*argc = (int)count;
	return true;
}

/* Runs the command. The answer waits for the end of the turn. */
static void run_command(struct stream_client *client, yyjson_val *root) {
	struct shale_server *server = client->events->server;
	char *argv[IPC_MAX_ARGV];
	int argc;
	struct ipc_response response = {false, NULL};
	const char *text = "args must be a list of 1 to 64 texts";
	if (read_words(yyjson_obj_get(root, "args"), argv, &argc)) {
		response = shale_ipc_run(server, argc, argv);
		text = "";
	}
	if (response.payload != NULL) {
		text = response.payload;
	}
	client->done = shale_done_message(yyjson_obj_get(root, "id"), response.ok, text);
	free(response.payload);
	shale_events_changed(server, 0); /* the turn ends also when nothing changed */
}

/* Why the stream of this client ends with the line, or NULL. */
static const char *handle_line(struct stream_client *client, char *line, size_t length) {
	yyjson_doc *doc = yyjson_read(line, length, 0);
	yyjson_val *root = yyjson_doc_get_root(doc);
	yyjson_val *type = yyjson_obj_get(root, "type");
	const char *error = NULL;
	if (!yyjson_is_obj(root)) {
		error = "not a JSON object";
	} else if (yyjson_equals_str(type, "do")) {
		run_command(client, root);
	} else if (yyjson_equals_str(type, "watch") && !client->watches) {
		if (client->events->watchers == MAX_WATCHERS) {
			error = "too many clients";
		} else {
			client->watches = true;
			client->events->watchers++;
			shale_events_changed(client->events->server, 0);
		}
	} /* a message of another type is for a later shale */
	yyjson_doc_free(doc);
	return error;
}

/* Takes the lines up to the first command. False when the client was closed. */
static bool handle_lines(struct stream_client *client) {
	char *start = client->in, *stop = client->in + client->in_length, *newline;
	while (client->done == NULL &&
	       (newline = memchr(start, '\n', (size_t)(stop - start))) != NULL) {
		const char *error = handle_line(client, start, (size_t)(newline - start));
		if (error != NULL) {
			fail_client(client, error);
			return false;
		}
		start = newline + 1;
	}
	client->in_length = (size_t)(stop - start);
	memmove(client->in, start, client->in_length);
	if (client->in_length == STREAM_MAX_LINE && !has_line(client)) {
		fail_client(client, "a line is longer than 65535 bytes");
		return false;
	}
	return catch_up(client);
}

static bool read_input(struct stream_client *client) {
	char *space = client->in + client->in_length;
	ssize_t n = read(client->fd, space, STREAM_MAX_LINE - client->in_length);
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
		return true;
	}
	if (n <= 0) {
		close_client(client);
		return false;
	}
	client->in_length += (size_t)n;
	return handle_lines(client);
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
	if ((mask & WL_EVENT_WRITABLE) && send_waiting(client)) {
		handle_lines(client);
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
		/* The client still waits, so the socket stays readable: without a pause this would
		 * take a whole core until a file descriptor is free. */
		wl_event_source_fd_update(events->stream->source, 0);
		wl_event_source_timer_update(events->stream->resume, ACCEPT_PAUSE_MS);
		return 0;
	}
	struct stream_client *client = shale_xcalloc(1, sizeof(*client));
	client->events = events;
	client->fd = client_fd;
	wl_list_insert(&events->stream->clients, &client->link);
	client->in = shale_xmalloc(STREAM_MAX_LINE);
	if (wl_list_length(&events->stream->clients) <= MAX_CLIENTS) {
		client->source =
		    wl_event_loop_add_fd(wl_display_get_event_loop(events->server->wl_display),
					 client_fd, WL_EVENT_READABLE, handle_client, client);
	}
	size_t length;
	char *hello = shale_hello_message(&length);
	if (!send_message(client, hello, length)) {
		return 0;
	}
	if (client->source == NULL) {
		fail_client(client, "too many clients");
	} else {
		update_events(client);
	}
	return 0;
}

static int resume_listening(void *data) {
	struct shale_stream *stream = data;
	wl_event_source_fd_update(stream->source, WL_EVENT_READABLE);
	return 0;
}

bool shale_stream_init(struct shale_server *server) {
	struct shale_events *events = server->events;
	struct shale_stream *stream = shale_xcalloc(1, sizeof(*stream));
	wl_list_init(&stream->clients);
	stream->fd = shale_stream_listen(stream->path, sizeof(stream->path));
	if (stream->fd < 0) {
		free(stream);
		return false;
	}
	signal(SIGPIPE, SIG_IGN); /* a client can leave before its answer */
	events->stream = stream;
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	stream->source =
	    wl_event_loop_add_fd(loop, stream->fd, WL_EVENT_READABLE, handle_connection, events);
	stream->resume = wl_event_loop_add_timer(loop, resume_listening, stream);
	/* Children and the session find this instance, not the default path. */
	setenv("SHALE_STREAM", stream->path, true);
	return stream->source != NULL && stream->resume != NULL;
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
	if (stream->resume != NULL) {
		wl_event_source_remove(stream->resume);
	}
	close(stream->fd);
	unlink(stream->path);
	free(stream);
	server->events->stream = NULL;
}
