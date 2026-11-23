#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "shale.h"

static unsigned allocations;
void *__real_shale_xmalloc(size_t size);
void *__wrap_shale_xmalloc(size_t size) {
	allocations++;
	return __real_shale_xmalloc(size);
}

static void receive_line(int fd, char *line, size_t size) {
	ssize_t n = recv(fd, line, size - 1, MSG_DONTWAIT);
	assert(n > 0);
	line[n] = '\0';
	assert(line[n - 1] == '\n');
}

/* shale-bf9.28: a long reload error or report arrives as one whole line. */
static void long_lines(void) {
	struct shale_server server = {0};
	shale_config_init(&server);
	wl_list_init(&server.floating.entries);
	wl_list_init(&server.ipc.connections);
	shale_scratchpad_init(&server);
	shale_monitor_init_single(&server);
	for (int i = 0; i < 20; i++) {
		char name[32];
		snprintf(name, sizeof(name), "desktop-with-a-long-name-%02d", i);
		shale_monitor_add_desktop(&server, server.mon, name);
	}
	struct shale_ipc_connection conns[2] = {0};
	int fds[2][2];
	for (int i = 0; i < 2; i++) {
		assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds[i]) == 0);
		conns[i].fd = fds[i][0];
		conns[i].subscribed = true;
		conns[i].json = i == 0;
		conns[i].event_filter_count = 2;
		strcpy(conns[i].event_filter[0], "config_reload_error");
		strcpy(conns[i].event_filter[1], "report");
		wl_list_insert(server.ipc.connections.prev, &conns[i].link);
	}
	char text[601];
	memset(text, 'x', sizeof(text) - 1);
	text[sizeof(text) - 1] = '\0';
	struct shale_event error = {.type = EVENT_CONFIG_RELOAD_ERROR, .text = text};
	shale_ipc_emit(&server, &error);

	/* Each socket holds two lines: the error, then the report that follows every event. */
	char buf[2][4096];
	for (int i = 0; i < 2; i++) {
		receive_line(fds[i][1], buf[i], sizeof(buf[i]));
	}
	char *json_report = strchr(buf[0], '\n') + 1;
	char *terse_report = strchr(buf[1], '\n') + 1;
	assert(json_report - buf[0] > 600 && strncmp(json_report - 4, "x\"}\n", 4) == 0);
	assert(strstr(json_report, "desktop-with-a-long-name-19") != NULL);
	assert((size_t)(terse_report - buf[1]) ==
	       strlen("config_reload_error ") + strlen(text) + 1);
	assert(strlen(terse_report) > 400 && strstr(terse_report, "desktop-with-a-long-name-19"));
	for (int i = 0; i < 2; i++) {
		wl_list_remove(&conns[i].link);
		close(fds[i][0]);
		close(fds[i][1]);
	}
	for (struct shale_monitor *m = server.mon_head, *next; m != NULL; m = next) {
		next = m->next;
		for (struct shale_desktop *d = m->desk_head, *dnext; d != NULL; d = dnext) {
			dnext = d->next;
			free(d);
		}
		free(m);
	}
	shale_config_finish(&server);
}

/* shale-bf9.3: a subscriber that stops reading keeps its connection while its queue is small,
 * and loses it when the queue passes the limit. */
static void slow_reader(void) {
	struct shale_server server = {0};
	wl_list_init(&server.ipc.connections);
	struct shale_ipc_connection *conn = shale_xcalloc(1, sizeof(*conn));
	int fds[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
	assert(fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);
	conn->server = &server;
	conn->fd = fds[0];
	conn->subscribed = true;
	conn->event_filter_count = 1;
	strcpy(conn->event_filter[0], "config_reload_error");
	wl_list_insert(&server.ipc.connections, &conn->link);
	static char text[64 * 1024];
	memset(text, 'x', sizeof(text) - 1);
	struct shale_event event = {.type = EVENT_CONFIG_RELOAD_ERROR, .text = text};
	for (int i = 0; i < 16; i++) { /* 1 MiB: more than the socket holds */
		shale_ipc_emit(&server, &event);
	}
	assert(!wl_list_empty(&server.ipc.connections));
	for (int i = 0; i < 512 && !wl_list_empty(&server.ipc.connections); i++) {
		shale_ipc_emit(&server, &event);
	}
	assert(wl_list_empty(&server.ipc.connections));
	close(fds[1]);
}

int main(void) {
	struct shale_server server = {0};
	wl_list_init(&server.ipc.connections);
	struct shale_event event = {
	    .type = EVENT_DESKTOP_LAYOUT, .monitor_id = 1, .desktop_id = 2, .str_val = "monocle"};
	/* No listeners: don't allocate an unused full desktop report. */
	allocations = 0;
	shale_ipc_emit(&server, &event);
	assert(allocations == 0);
	struct shale_ipc_connection connections[4] = {0};
	int sockets[4][2];
	for (int i = 0; i < 4; i++) {
		assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets[i]) == 0);
		connections[i].fd = sockets[i][0];
		connections[i].subscribed = true;
		connections[i].json = i < 2;
		connections[i].event_filter_count = 1;
		strcpy(connections[i].event_filter[0], "desktop_layout");
		wl_list_insert(server.ipc.connections.prev, &connections[i].link);
	}
	char lines[4][512];
	allocations = 0;
	shale_ipc_emit(&server, &event);
	/* JSON is allocated once for both listeners, and no report is wanted.
	 */
	assert(allocations == 1);
	for (int i = 0; i < 4; i++) {
		receive_line(sockets[i][1], lines[i], sizeof(lines[i]));
	}
	assert(strcmp(lines[0], lines[1]) == 0);
	assert(strcmp(lines[2], lines[3]) == 0);
	assert(strstr(lines[0], "\"layout\":\"monocle\""));
	assert(strstr(lines[2], "desktop_layout 0x1 0x2 monocle"));
	/* Report subscribers still receive reports after ordinary events. */
	for (int i = 0; i < 4; i++) {
		strcpy(connections[i].event_filter[0], "report");
	}
	allocations = 0;
	shale_ipc_emit(&server, &event);
	assert(allocations == 2); /* one report, one JSON representation */
	for (int i = 0; i < 4; i++) {
		receive_line(sockets[i][1], lines[i], sizeof(lines[i]));
	}
	assert(strcmp(lines[0], lines[1]) == 0);
	assert(strcmp(lines[2], "report W\n") == 0);
	assert(strcmp(lines[2], lines[3]) == 0);
	for (int i = 0; i < 4; i++) {
		wl_list_remove(&connections[i].link);
		close(sockets[i][0]);
		close(sockets[i][1]);
	}
	long_lines();
	slow_reader();
	puts("IPC: allocation budgets, mixed-format fanout, filtered reports "
	     "PASS");
	return 0;
}
