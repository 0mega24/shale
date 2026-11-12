#include <assert.h>
#include <stdio.h>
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

int main(void) {
	struct shale_server server = {0};
	wl_list_init(&server.ipc.connections);
	struct shale_event event = {.type = EVENT_DESKTOP_LAYOUT,
				    .monitor_id = 1,
				    .desktop_id = 2,
				    .str_val = "monocle"};
	/* No listeners: don't allocate an unused full desktop report. */
	allocations = 0;
	shale_ipc_emit(&server, &event);
	assert(allocations == 0);
	struct shale_ipc_connection connections[4] = {0};
	int sockets[4][2];
	for (int i = 0; i < 4; i++) {
		assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0,
				  sockets[i]) == 0);
		connections[i].fd = sockets[i][0];
		connections[i].subscribed = true;
		connections[i].json = i < 2;
		connections[i].event_filter_count = 1;
		strcpy(connections[i].event_filter[0], "desktop_layout");
		wl_list_insert(server.ipc.connections.prev,
			       &connections[i].link);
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
	puts("IPC: allocation budgets, mixed-format fanout, filtered reports "
	     "PASS");
	return 0;
}
