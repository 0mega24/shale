#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ipc.h"

struct strbuf {
	char *data;
	size_t len;
	size_t cap;
};

static void sb_init(struct strbuf *sb) {
	sb->cap = 256;
	sb->data = shale_xmalloc(sb->cap);
	sb->data[0] = '\0';
	sb->len = 0;
}

static void sb_ensure(struct strbuf *sb, size_t extra) {
	if (sb->len + extra + 1 > sb->cap) {
		while (sb->len + extra + 1 > sb->cap) {
			sb->cap *= 2;
		}
		sb->data = shale_xrealloc(sb->data, sb->cap);
	}
}

static void sb_append(struct strbuf *sb, const char *s) {
	size_t l = strlen(s);
	sb_ensure(sb, l);
	memcpy(sb->data + sb->len, s, l + 1);
	sb->len += l;
}

static void sb_appendf(struct strbuf *sb, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void sb_appendf(struct strbuf *sb, const char *fmt, ...) {
	char buf[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	sb_append(sb, buf);
}

const char *ipc_event_type_name(enum shale_event_type type) {
	switch (type) {
	case EVENT_MONITOR_CONNECT:
		return "monitor_connect";
	case EVENT_MONITOR_DISCONNECT:
		return "monitor_disconnect";
	case EVENT_MONITOR_FOCUS:
		return "monitor_focus";
	case EVENT_MONITOR_PRIMARY:
		return "monitor_primary";
	case EVENT_DESKTOP_FOCUS:
		return "desktop_focus";
	case EVENT_DESKTOP_LAYOUT:
		return "desktop_layout";
	case EVENT_NODE_ADD:
		return "node_add";
	case EVENT_NODE_REMOVE:
		return "node_remove";
	case EVENT_NODE_SWAP:
		return "node_swap";
	case EVENT_NODE_TRANSFER:
		return "node_transfer";
	case EVENT_NODE_FOCUS:
		return "node_focus";
	case EVENT_NODE_ACTIVATE:
		return "node_activate";
	case EVENT_NODE_PRESEL:
		return "node_presel";
	case EVENT_NODE_STACK:
		return "node_stack";
	case EVENT_NODE_GEOMETRY:
		return "node_geometry";
	case EVENT_NODE_STATE:
		return "node_state";
	case EVENT_NODE_FLAG:
		return "node_flag";
	case EVENT_POINTER_ACTION:
		return "pointer_action";
	case EVENT_REPORT:
		return "report";
	case EVENT_CONFIG_RELOAD_ERROR:
		return "config_reload_error";
	case EVENT_IDLE_STATE:
		return "idle_state";
	case EVENT_ROLE_PARK:
		return "role_park";
	case EVENT_ROLE_COLLAPSE:
		return "role_collapse";
	case EVENT_ROLE_MOVE_TO_FALLBACK:
		return "role_move_to_fallback";
	case EVENT_ROLE_RESTORE:
		return "role_restore";
	default:
		return "unknown";
	}
}

static void build_terse(const struct shale_event *e, char *out, size_t outlen) {
	switch (e->type) {
	case EVENT_MONITOR_CONNECT:
		snprintf(out, outlen, "monitor_connect 0x%x %s", e->monitor_id,
			 e->str_val);
		break;
	case EVENT_MONITOR_DISCONNECT:
		snprintf(out, outlen, "monitor_disconnect 0x%x %s",
			 e->monitor_id, e->str_val);
		break;
	case EVENT_MONITOR_FOCUS:
		snprintf(out, outlen, "monitor_focus 0x%x", e->monitor_id);
		break;
	case EVENT_MONITOR_PRIMARY:
		snprintf(out, outlen, "monitor_primary 0x%x %s", e->monitor_id,
			 e->str_val);
		break;
	case EVENT_DESKTOP_FOCUS:
		snprintf(out, outlen, "desktop_focus 0x%x 0x%x", e->monitor_id,
			 e->desktop_id);
		break;
	case EVENT_DESKTOP_LAYOUT:
		snprintf(out, outlen, "desktop_layout 0x%x 0x%x %s",
			 e->monitor_id, e->desktop_id, e->str_val);
		break;
	case EVENT_NODE_ADD:
		snprintf(out, outlen, "node_add 0x%x 0x%x 0x%x 0x%x",
			 e->monitor_id, e->desktop_id, e->node_id,
			 e->node_id_b);
		break;
	case EVENT_NODE_REMOVE:
		snprintf(out, outlen, "node_remove 0x%x 0x%x 0x%x",
			 e->monitor_id, e->desktop_id, e->node_id);
		break;
	case EVENT_NODE_SWAP:
		snprintf(out, outlen, "node_swap 0x%x 0x%x 0x%x 0x%x",
			 e->monitor_id, e->desktop_id, e->node_id,
			 e->node_id_b);
		break;
	case EVENT_NODE_TRANSFER:
		snprintf(out, outlen,
			 "node_transfer 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x",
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
			 e->monitor_id, e->desktop_id, e->node_id, e->str_val,
			 e->ratio);
		break;
	case EVENT_NODE_STACK:
		snprintf(out, outlen, "node_stack 0x%x %s", e->node_id,
			 e->str_val);
		break;
	case EVENT_NODE_GEOMETRY:
		snprintf(
		    out, outlen, "node_geometry 0x%x 0x%x 0x%x %dx%d+%d+%d",
		    e->monitor_id, e->desktop_id, e->node_id, e->geometry.width,
		    e->geometry.height, e->geometry.x, e->geometry.y);
		break;
	case EVENT_NODE_STATE: {
		const char *state_enabled = "off";
		if (e->bool_val) {
			state_enabled = "on";
		}
		snprintf(out, outlen, "node_state 0x%x 0x%x 0x%x %s %s",
			 e->monitor_id, e->desktop_id, e->node_id, e->str_val,
			 state_enabled);
		break;
	}
	case EVENT_NODE_FLAG: {
		const char *flag_enabled = "off";
		if (e->bool_val) {
			flag_enabled = "on";
		}
		snprintf(out, outlen, "node_flag 0x%x 0x%x 0x%x %s %s",
			 e->monitor_id, e->desktop_id, e->node_id, e->str_val,
			 flag_enabled);
		break;
	}
	case EVENT_POINTER_ACTION:
		snprintf(out, outlen, "pointer_action 0x%x 0x%x 0x%x %s",
			 e->monitor_id, e->desktop_id, e->node_id, e->str_val);
		break;
	case EVENT_REPORT:
		snprintf(out, outlen, "report %s", e->str_val);
		break;
	case EVENT_CONFIG_RELOAD_ERROR:
		snprintf(out, outlen, "config_reload_error %.379s",
			 e->lua_error);
		break;
	case EVENT_IDLE_STATE:
		snprintf(out, outlen, "idle_state %s", e->str_val);
		break;
	case EVENT_ROLE_PARK:
		snprintf(out, outlen, "role_park 0x%x %s", e->monitor_id,
			 e->str_val);
		break;
	case EVENT_ROLE_COLLAPSE:
		snprintf(out, outlen, "role_collapse 0x%x %s", e->monitor_id,
			 e->str_val);
		break;
	case EVENT_ROLE_MOVE_TO_FALLBACK:
		snprintf(out, outlen, "role_move_to_fallback 0x%x %s",
			 e->monitor_id, e->str_val);
		break;
	case EVENT_ROLE_RESTORE:
		snprintf(out, outlen, "role_restore 0x%x %s", e->monitor_id,
			 e->str_val);
		break;
	default:
		out[0] = '\0';
	}
}

struct desktop_status_ctx {
	bool occupied;
	bool urgent;
};

static void desktop_status_leaf(struct shale_node *n, void *data) {
	struct desktop_status_ctx *ctx = data;
	if (n->client == NULL) {
		return;
	}
	ctx->occupied = true;
	if (n->flags & NODE_FLAG_URGENT) {
		ctx->urgent = true;
	}
}

static char desktop_letter(struct shale_server *server, struct shale_desktop *d,
			   bool is_current) {
	struct desktop_status_ctx ctx = {0};
	shale_tree_for_each_leaf(d->root, desktop_status_leaf, &ctx);
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop == d && entry->toplevel->node != NULL) {
			desktop_status_leaf(entry->toplevel->node, &ctx);
		}
	}
	char letter;
	if (ctx.urgent) {
		letter = 'u';
	} else if (ctx.occupied) {
		letter = 'o';
	} else {
		letter = 'f';
	}
	if (!is_current) {
		letter = (char)toupper((unsigned char)letter);
	}
	return letter;
}

static char node_state_letter(enum shale_node_state state) {
	switch (state) {
	case NODE_TILED:
		return 'T';
	case NODE_PSEUDO_TILED:
		return 'P';
	case NODE_FLOATING:
		return 'F';
	case NODE_FULLSCREEN:
		return '=';
	}
	return 'T';
}

char *shale_ipc_build_report(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "W");

	struct shale_monitor *focused_m = shale_focused_monitor(server);
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		const char *monitor_prefix = "m";
		if (m == focused_m) {
			monitor_prefix = "M";
		}
		sb_appendf(&sb, "%s%x", monitor_prefix, m->id);
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			const char *name = "0";
			if (d->name[0] != '\0') {
				name = d->name;
			}
			sb_appendf(&sb, "%c%s",
				   desktop_letter(server, d, d == m->desk),
				   name);
		}
	}

	struct shale_desktop *fd = shale_focused_desktop(server);
	if (fd != NULL) {
		const char *layout = "T";
		if (fd->layout == DESKTOP_MONOCLE) {
			layout = "M";
		}
		sb_appendf(&sb, ":L%s", layout);
	}

	struct shale_toplevel *ft = server->focused_toplevel;
	if (ft != NULL && ft->node != NULL) {
		sb_appendf(&sb, ":T%c:G", node_state_letter(ft->node->state));
		static const struct {
			unsigned int bit;
			char letter;
		} flag_letters[] = {
		    {NODE_FLAG_LOCKED, 'L'},
		    {NODE_FLAG_STICKY, 'S'},
		    {NODE_FLAG_PRIVATE, 'P'},
		    {NODE_FLAG_MARKED, 'M'},
		};
		for (size_t i = 0;
		     i < sizeof(flag_letters) / sizeof(flag_letters[0]); i++) {
			if (ft->node->flags & flag_letters[i].bit) {
				sb_appendf(&sb, "%c", flag_letters[i].letter);
			}
		}
	}

	return sb.data;
}

static bool filter_matches(struct shale_ipc_connection *conn,
			   enum shale_event_type type) {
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
	shale_workspaces_schedule(server);
	struct shale_ipc_connection *conn, *tmp;
	char lines[2][512];
	size_t lengths[2] = {0};
	wl_list_for_each_safe(conn, tmp, &server->ipc.connections, link) {
		if (!conn->subscribed || !filter_matches(conn, event->type)) {
			continue;
		}
		int format = conn->json ? 1 : 0;
		if (lengths[format] == 0) {
			if (conn->json) {
				char *j = ipc_json_event(event);
				snprintf(lines[format], sizeof(lines[format]),
					 "%s\n", j);
				free(j);
			} else {
				char terse[400];
				build_terse(event, terse, sizeof(terse));
				snprintf(lines[format], sizeof(lines[format]),
					 "%s\n", terse);
			}
			lengths[format] = strlen(lines[format]);
		}
		ssize_t n = write(conn->fd, lines[format], lengths[format]);
		if (n < 0) {
			ipc_server_close_connection(conn);
		}
	}

	if (event->type != EVENT_REPORT) {
		/* Reports walk every desktop and allocate a string. Build one
		 * only when a surviving subscriber can actually receive it. */
		bool wanted = false;
		wl_list_for_each(conn, &server->ipc.connections, link) {
			if (conn->subscribed &&
			    filter_matches(conn, EVENT_REPORT)) {
				wanted = true;
				break;
			}
		}
		if (!wanted) {
			return;
		}
		char *report = shale_ipc_build_report(server);
		struct shale_event rep = {0};
		rep.type = EVENT_REPORT;
		snprintf(rep.str_val, sizeof(rep.str_val), "%s", report);
		free(report);
		shale_ipc_emit(server, &rep);
	}
}
