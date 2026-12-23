// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "ipc.h"
#include "json_parse.h"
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

/* A server with config, one monitor and its desktops, and no IPC connections. */
static void server_init(struct shale_server *server) {
	shale_config_init(server);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
	shale_scratchpad_init(server);
	shale_monitor_init_single(server);
}

static void server_finish(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head, *next; m != NULL; m = next) {
		next = m->next;
		for (struct shale_desktop *d = m->desk_head, *dnext; d != NULL; d = dnext) {
			dnext = d->next;
			free(d);
		}
		free(m);
	}
	shale_config_finish(server);
}

/* shale-bf9.28: a long reload error or report arrives as one whole line. */
static void long_lines(void) {
	struct shale_server server = {0};
	server_init(&server);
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
	server_finish(&server);
}

/* Control characters that a title, rule or desktop name may carry. */
static const char ctl[] = "a\x01"
			  "b\x1f"
			  "c\td\ne";

static bool is_ctl(const char *s) { return s != NULL && strcmp(s, ctl) == 0; }

/* The text parses as JSON. */
static struct json_value *parse_or_die(const char *text) {
	char err[256];
	struct json_value *root = json_parse(text, err, sizeof(err));
	if (root == NULL) {
		fprintf(stderr, "json_parse: %s\n", err);
	}
	assert(root != NULL);
	return root;
}

/* shale-stp: an event string with control characters is valid JSON. */
static void event_escapes_control_characters(void) {
	struct shale_event event = {.type = EVENT_IDLE_STATE};
	snprintf(event.str_val, sizeof(event.str_val), "%s", ctl);
	char *json = ipc_json_event(&event);
	struct json_value *root = parse_or_die(json);
	assert(is_ctl(json_object_get_string(root, "state")));
	json_free(root);
	free(json);
}

/* shale-stp: a state dump with a control character in a rule loads back. */
static void state_dump_escapes_control_characters(void) {
	struct shale_server server = {0};
	server_init(&server);
	shale_rule_init(&server);
	wl_list_init(&server.hkd.bindings);
	shale_rule_add(&server, ctl, "state=floating");
	char *dump = shale_wm_dump_state(&server);
	struct json_value *root = parse_or_die(dump);
	const struct json_value *rules = json_object_get(root, "rules");
	assert(rules != NULL && rules->type == JSON_ARRAY && rules->count == 1);
	assert(is_ctl(json_object_get_string(rules->items[0], "pattern")));
	json_free(root);
	free(dump);
	shale_rule_remove_all(&server);
	server_finish(&server);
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

/* The terse stream is the bspwm-compatible contract status bars parse (docs/ipc.md event
 * catalogue). A subscriber without a filter gets every event, each followed by a report. */
static void terse_catalogue(void) {
	struct shale_server server = {0};
	server_init(&server);
	shale_monitor_add_desktop(&server, server.mon, "web");
	struct shale_toplevel top = {.state = NODE_FLOATING,
				     .flags =
					 NODE_FLAG_URGENT | NODE_FLAG_LOCKED | NODE_FLAG_MARKED};
	struct shale_node leaf = {.client = &top};
	top.node = &leaf;
	server.mon->desk->root = &leaf;
	server.mon->desk->layout = DESKTOP_MONOCLE;
	server.focused_toplevel = &top;
	struct shale_ipc_connection conn = {.subscribed = true};
	int fds[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
	conn.fd = fds[0];
	wl_list_insert(&server.ipc.connections, &conn.link);
	static const struct {
		struct shale_event event;
		const char *line;
	} cases[] = {
	    {{.type = EVENT_MONITOR_CONNECT, .monitor_id = 2, .str_val = "DEL:U2720Q:ABC123"},
	     "monitor_connect 0x2 DEL:U2720Q:ABC123"},
	    {{.type = EVENT_MONITOR_DISCONNECT, .monitor_id = 2, .str_val = "DEL:U2720Q:ABC123"},
	     "monitor_disconnect 0x2 DEL:U2720Q:ABC123"},
	    {{.type = EVENT_MONITOR_FOCUS, .monitor_id = 2}, "monitor_focus 0x2"},
	    {{.type = EVENT_MONITOR_PRIMARY, .monitor_id = 2, .str_val = "DEL:U2720Q:ABC123"},
	     "monitor_primary 0x2 DEL:U2720Q:ABC123"},
	    {{.type = EVENT_MONITOR_GEOMETRY, .monitor_id = 2, .geometry = {-1280, 0, 2560, 1440}},
	     "monitor_geometry 0x2 2560x1440+-1280+0"},
	    {{.type = EVENT_DESKTOP_FOCUS, .monitor_id = 2, .desktop_id = 0xa},
	     "desktop_focus 0x2 0xa"},
	    {{.type = EVENT_DESKTOP_LAYOUT, .monitor_id = 2, .desktop_id = 0xa, .str_val = "tiled"},
	     "desktop_layout 0x2 0xa tiled"},
	    {{.type = EVENT_NODE_ADD,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .node_id_b = 0x1d},
	     "node_add 0x2 0xa 0x1c 0x1d"},
	    {{.type = EVENT_NODE_REMOVE, .monitor_id = 2, .desktop_id = 0xa, .node_id = 0x1c},
	     "node_remove 0x2 0xa 0x1c"},
	    {{.type = EVENT_NODE_SWAP,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .node_id_b = 0x2f},
	     "node_swap 0x2 0xa 0x1c 0x2f"},
	    {{.type = EVENT_NODE_TRANSFER,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .monitor_id_b = 3,
	      .desktop_id_b = 0xb,
	      .node_id_b = 0x2f},
	     "node_transfer 0x2 0xa 0x1c 0x3 0xb 0x2f"},
	    {{.type = EVENT_NODE_FOCUS, .monitor_id = 2, .desktop_id = 0xa, .node_id = 0x1c},
	     "node_focus 0x2 0xa 0x1c"},
	    {{.type = EVENT_NODE_ACTIVATE, .monitor_id = 2, .desktop_id = 0xa, .node_id = 0x1c},
	     "node_activate 0x2 0xa 0x1c"},
	    {{.type = EVENT_NODE_PRESEL,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .str_val = "east",
	      .ratio = 0.62},
	     "node_presel 0x2 0xa 0x1c east 0.62"},
	    {{.type = EVENT_NODE_STACK, .node_id = 0x1c, .str_val = "above"},
	     "node_stack 0x1c above"},
	    {{.type = EVENT_NODE_GEOMETRY,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .geometry = {0, 0, 1920, 1080}},
	     "node_geometry 0x2 0xa 0x1c 1920x1080+0+0"},
	    {{.type = EVENT_NODE_STATE,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .str_val = "floating",
	      .bool_val = true},
	     "node_state 0x2 0xa 0x1c floating on"},
	    {{.type = EVENT_NODE_FLAG,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .str_val = "urgent"},
	     "node_flag 0x2 0xa 0x1c urgent off"},
	    {{.type = EVENT_POINTER_ACTION,
	      .monitor_id = 2,
	      .desktop_id = 0xa,
	      .node_id = 0x1c,
	      .str_val = "move_begin"},
	     "pointer_action 0x2 0xa 0x1c move_begin"},
	    {{.type = EVENT_IDLE_STATE, .str_val = "dim"}, "idle_state dim"},
	    {{.type = EVENT_ROLE_PARK, .monitor_id = 2, .str_val = "main"}, "role_park 0x2 main"},
	    {{.type = EVENT_ROLE_COLLAPSE, .monitor_id = 2, .str_val = "main"},
	     "role_collapse 0x2 main"},
	    {{.type = EVENT_ROLE_MOVE_TO_FALLBACK, .monitor_id = 2, .str_val = "main"},
	     "role_move_to_fallback 0x2 main"},
	    {{.type = EVENT_ROLE_RESTORE, .monitor_id = 2, .str_val = "main"},
	     "role_restore 0x2 main"},
	};
	/* Current desktop urgent (u), other free (F), monocle, focused floating with L and M. */
	char report[64];
	snprintf(report, sizeof(report), "report WM%xuDesktopFweb:LM:TF:GLM\n", server.mon->id);
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		shale_ipc_emit(&server, (struct shale_event *)&cases[i].event);
		char buf[512];
		receive_line(fds[1], buf, sizeof(buf));
		char *next = strchr(buf, '\n') + 1;
		next[-1] = '\0';
		if (strcmp(buf, cases[i].line) != 0 || strcmp(next, report) != 0) {
			fprintf(stderr, "got: %s\n     %swant: %s\n     %s", buf, next,
				cases[i].line, report);
			assert(false);
		}
	}
	wl_list_remove(&conn.link);
	close(fds[0]);
	close(fds[1]);
	server.mon->desk->root = NULL;
	server_finish(&server);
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
	terse_catalogue();
	slow_reader();
	event_escapes_control_characters();
	state_dump_escapes_control_characters();
	puts("IPC: allocation budgets, mixed-format fanout, filtered reports, terse catalogue, "
	     "json escapes PASS");
	return 0;
}
