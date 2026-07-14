#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ipc.h"

const char *ipc_event_type_name(enum shale_event_type type) {
	switch (type) {
	case EVENT_MONITOR_FOCUS: return "monitor_focus";
	case EVENT_DESKTOP_FOCUS: return "desktop_focus";
	case EVENT_DESKTOP_LAYOUT: return "desktop_layout";
	case EVENT_NODE_ADD: return "node_add";
	case EVENT_NODE_REMOVE: return "node_remove";
	case EVENT_NODE_SWAP: return "node_swap";
	case EVENT_NODE_TRANSFER: return "node_transfer";
	case EVENT_NODE_FOCUS: return "node_focus";
	case EVENT_NODE_ACTIVATE: return "node_activate";
	case EVENT_NODE_PRESEL: return "node_presel";
	case EVENT_NODE_STACK: return "node_stack";
	case EVENT_NODE_GEOMETRY: return "node_geometry";
	case EVENT_NODE_STATE: return "node_state";
	case EVENT_NODE_FLAG: return "node_flag";
	case EVENT_POINTER_ACTION: return "pointer_action";
	case EVENT_REPORT: return "report";
	default: return "unknown";
	}
}

static void build_terse(const struct shale_event *e, char *out, size_t outlen) {
	switch (e->type) {
	case EVENT_MONITOR_FOCUS:
		snprintf(out, outlen, "monitor_focus 0x%x", e->monitor_id);
		break;
	case EVENT_DESKTOP_FOCUS:
		snprintf(out, outlen, "desktop_focus 0x%x 0x%x", e->monitor_id, e->desktop_id);
		break;
	case EVENT_DESKTOP_LAYOUT:
		snprintf(out, outlen, "desktop_layout 0x%x 0x%x %s",
			e->monitor_id, e->desktop_id, e->str_val);
		break;
	case EVENT_NODE_ADD:
		snprintf(out, outlen, "node_add 0x%x 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id, e->node_id_b);
		break;
	case EVENT_NODE_REMOVE:
		snprintf(out, outlen, "node_remove 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id);
		break;
	case EVENT_NODE_SWAP:
		snprintf(out, outlen, "node_swap 0x%x 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id, e->node_id_b);
		break;
	case EVENT_NODE_TRANSFER:
		snprintf(out, outlen, "node_transfer 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id,
			e->monitor_id_b, e->desktop_id_b, e->node_id_b);
		break;
	case EVENT_NODE_FOCUS:
		snprintf(out, outlen, "node_focus 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id);
		break;
	case EVENT_NODE_ACTIVATE:
		snprintf(out, outlen, "node_activate 0x%x 0x%x 0x%x",
			e->monitor_id, e->desktop_id, e->node_id);
		break;
	case EVENT_NODE_PRESEL:
		snprintf(out, outlen, "node_presel 0x%x 0x%x 0x%x %s %.2f",
			e->monitor_id, e->desktop_id, e->node_id, e->str_val, e->ratio);
		break;
	case EVENT_NODE_STACK:
		snprintf(out, outlen, "node_stack 0x%x %s", e->node_id, e->str_val);
		break;
	case EVENT_NODE_GEOMETRY:
		snprintf(out, outlen, "node_geometry 0x%x 0x%x 0x%x %dx%d+%d+%d",
			e->monitor_id, e->desktop_id, e->node_id,
			e->geometry.width, e->geometry.height, e->geometry.x, e->geometry.y);
		break;
	case EVENT_NODE_STATE:
		snprintf(out, outlen, "node_state 0x%x 0x%x 0x%x %s %s",
			e->monitor_id, e->desktop_id, e->node_id, e->str_val, e->bool_val ? "on" : "off");
		break;
	case EVENT_NODE_FLAG:
		snprintf(out, outlen, "node_flag 0x%x 0x%x 0x%x %s %s",
			e->monitor_id, e->desktop_id, e->node_id, e->str_val, e->bool_val ? "on" : "off");
		break;
	case EVENT_POINTER_ACTION:
		snprintf(out, outlen, "pointer_action 0x%x 0x%x 0x%x %s",
			e->monitor_id, e->desktop_id, e->node_id, e->str_val);
		break;
	case EVENT_REPORT:
		snprintf(out, outlen, "report %s", e->str_val);
		break;
	default:
		out[0] = '\0';
	}
}

char *shale_ipc_build_report(struct shale_server *server) {
	char *buf = malloc(256);
	struct shale_monitor *m = shale_focused_monitor(server);
	struct shale_desktop *d = shale_focused_desktop(server);
	const char *desktop_marker = d->root != NULL ? "O" : "F";
	const char *layout_letter = d->layout == DESKTOP_MONOCLE ? "M" : "T";
	snprintf(buf, 256, "M%x:%s%s:L%s:T%s:G",
		m->id,
		desktop_marker, d->name[0] != '\0' ? d->name : "0",
		layout_letter,
		d->root != NULL ? "T" : "F");
	return buf;
}

static bool filter_matches(struct shale_ipc_connection *conn, enum shale_event_type type) {
	if (conn->event_filter_count == 0) {
		return true;
	}
	const char *name = ipc_event_type_name(type);
	for (int i = 0; i < conn->event_filter_count; i++) {
		if (strcmp(conn->event_filter[i], name) == 0) {
			return true;
		}
	}
	return false;
}

void shale_ipc_emit(struct shale_server *server, struct shale_event *event) {
	struct shale_ipc_connection *conn, *tmp;
	wl_list_for_each_safe(conn, tmp, &server->ipc.connections, link) {
		if (!conn->subscribed || !filter_matches(conn, event->type)) {
			continue;
		}
		char line[512];
		if (conn->json) {
			char *j = ipc_json_event(event);
			snprintf(line, sizeof(line), "%s\n", j);
			free(j);
		} else {
			char terse[400];
			build_terse(event, terse, sizeof(terse));
			snprintf(line, sizeof(line), "%s\n", terse);
		}
		ssize_t n = write(conn->fd, line, strlen(line));
		if (n < 0) {
			ipc_server_close_connection(conn);
		}
	}

	if (event->type != EVENT_REPORT) {
		char *report = shale_ipc_build_report(server);
		struct shale_event rep = {0};
		rep.type = EVENT_REPORT;
		snprintf(rep.str_val, sizeof(rep.str_val), "%s", report);
		free(report);
		shale_ipc_emit(server, &rep);
	}
}
