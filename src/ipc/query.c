#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_shell.h>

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

static void json_escape_append(struct strbuf *sb, const char *s) {
	sb_append(sb, "\"");
	for (const char *p = s; *p != '\0'; p++) {
		if (*p == '"' || *p == '\\') {
			char e[3] = {'\\', *p, '\0'};
			sb_append(sb, e);
		} else if (*p == '\n') {
			sb_append(sb, "\\n");
		} else {
			char e[2] = {*p, '\0'};
			sb_append(sb, e);
		}
	}
	sb_append(sb, "\"");
}

static const char *state_name(enum shale_node_state s) {
	switch (s) {
	case NODE_TILED:
		return "tiled";
	case NODE_PSEUDO_TILED:
		return "pseudo_tiled";
	case NODE_FLOATING:
		return "floating";
	case NODE_FULLSCREEN:
		return "fullscreen";
	}
	return "tiled";
}

static const char *layer_name(enum shale_layer l) {
	switch (l) {
	case LAYER_BELOW:
		return "below";
	case LAYER_NORMAL:
		return "normal";
	case LAYER_ABOVE:
		return "above";
	}
	return "normal";
}

static void append_node(struct strbuf *sb, struct shale_server *server,
			struct shale_node *n) {
	if (n == NULL) {
		sb_append(sb, "null");
		return;
	}

	sb_appendf(sb, "{\"id\":\"0x%x\",", n->id);
	sb_appendf(
	    sb, "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},",
	    n->rectangle.x, n->rectangle.y, n->rectangle.width,
	    n->rectangle.height);
	sb_appendf(sb, "\"state\":\"%s\",\"layer\":\"%s\",",
		   state_name(n->state), layer_name(n->layer));
	struct shale_animation_effect animation =
	    shale_node_effective_animation(server, n);
	const char *animation_profile = "default";
	if (n->client != NULL) {
		animation_profile = shale_toplevel_resolved_profile(n->client);
	}
	const char *blur_enabled = "false";
	if (shale_node_effective_blur(server, n)) {
		blur_enabled = "true";
	}
	sb_appendf(
	    sb,
	    "\"effects\":{\"opacity\":%.4f,\"corner\":%d,\"blur\":%s,"
	    "\"animation\":{\"window_open\":%d,\"window_close\":%d,"
	    "\"move\":%d,\"resize\":%d,\"workspace\":%d,\"profile\":\"%s\"}},",
	    shale_node_effective_opacity(server, n),
	    shale_node_effective_corner_radius(server, n), blur_enabled,
	    animation.window_open, animation.window_close, animation.move,
	    animation.resize, animation.workspace, animation_profile);

	static const struct {
		unsigned int bit;
		const char *name;
	} flag_names[] = {
	    {NODE_FLAG_HIDDEN, "hidden"},	  {NODE_FLAG_STICKY, "sticky"},
	    {NODE_FLAG_PRIVATE, "private"},	  {NODE_FLAG_LOCKED, "locked"},
	    {NODE_FLAG_MARKED, "marked"},	  {NODE_FLAG_URGENT, "urgent"},
	    {NODE_FLAG_BORDERLESS, "borderless"},
	};
	sb_append(sb, "\"flags\":[");
	bool first = true;
	for (size_t i = 0; i < sizeof(flag_names) / sizeof(flag_names[0]);
	     i++) {
		if (n->flags & flag_names[i].bit) {
			if (!first) {
				sb_append(sb, ",");
			}
			json_escape_append(sb, flag_names[i].name);
			first = false;
		}
	}
	sb_append(sb, "],");

	if (shale_is_leaf(n)) {
		sb_append(sb, "\"type\":\"leaf\",");
		if (n->client != NULL) {
			sb_append(sb, "\"client\":{\"app_id\":");
			const char *app_id = shale_toplevel_app_id(n->client);
			if (app_id == NULL) {
				app_id = "";
			}
			json_escape_append(sb, app_id);
			sb_append(sb, ",\"title\":");
			const char *title = shale_toplevel_title(n->client);
			if (title == NULL) {
				title = "";
			}
			json_escape_append(sb, title);
			sb_append(sb, "}");
		} else {
			sb_append(sb, "\"client\":null");
		}
	} else {
		const char *split_type = "vertical";
		if (n->split_type == TYPE_HORIZONTAL) {
			split_type = "horizontal";
		}
		sb_appendf(sb,
			   "\"type\":\"container\",\"split_type\":\"%s\","
			   "\"split_ratio\":%.4f,",
			   split_type, n->split_ratio);
		sb_append(sb, "\"first_child\":");
		append_node(sb, server, n->first_child);
		sb_append(sb, ",\"second_child\":");
		append_node(sb, server, n->second_child);
	}
	sb_append(sb, "}");
}

char *ipc_json_tree(struct shale_server *server, struct shale_node *root) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "{\"version\":2,\"type\":\"tree\",\"root\":");
	append_node(&sb, server, root);
	sb_append(&sb, "}");
	return sb.data;
}

char *ipc_json_monitors(struct shale_server *server,
			struct shale_monitor *scope_m,
			struct shale_desktop *scope_d) {
	if (scope_d != NULL) {
		scope_m = scope_d->monitor;
	}
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	struct shale_monitor *primary = shale_primary_monitor(server);
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (scope_m != NULL && m != scope_m) {
			continue;
		}
		if (!first) {
			sb_append(&sb, ",");
		}
		first = false;
		struct wlr_box content = shale_monitor_content_rect(m);
		const char *connector = shale_monitor_connector(m);
		struct shale_monitor_identity identity =
		    shale_monitor_identity_parts(m);
		const char *make = identity.make, *model = identity.model,
			   *serial = identity.serial;
		sb_appendf(&sb,
			   "{\"version\":2,\"type\":\"monitor\",\"id\":\"0x%"
			   "x\",\"name\":",
			   m->id);
		const char *name = connector;
		if (m->name[0] != '\0') {
			name = m->name;
		}
		json_escape_append(&sb, name);
		sb_append(&sb, ",\"connector\":");
		json_escape_append(&sb, connector);
		sb_append(&sb, ",\"identity\":{\"make\":");
		json_escape_append(&sb, make);
		sb_append(&sb, ",\"model\":");
		json_escape_append(&sb, model);
		sb_append(&sb, ",\"serial\":");
		json_escape_append(&sb, serial);
		sb_append(&sb, "},\"transform\":");
		json_escape_append(&sb,
				   shale_output_transform_name(
				       m->output != NULL
					   ? m->output->wlr_output->transform
					   : WL_OUTPUT_TRANSFORM_NORMAL));
		sb_appendf(&sb, ",\"primary\":%s,\"mirror_of\":null",
			   m == primary ? "true" : "false");
		sb_appendf(
		    &sb,
		    ",\"scale\":%.4f,\"enabled\":%s,"
		    "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,"
		    "\"height\":%d},\"content_rectangle\":{\"x\":%d,\"y\":%d,"
		    "\"width\":%d,\"height\":%d}}",
		    m->output != NULL ? m->output->wlr_output->scale : 1.0,
		    m->output != NULL && m->output->wlr_output->enabled
			? "true"
			: "false",
		    m->rectangle.x, m->rectangle.y, m->rectangle.width,
		    m->rectangle.height, content.x, content.y, content.width,
		    content.height);
	}
	/* Mirrors have no logical monitor; list them so shells can tell which
	 * wl_output only clones another (`mirror_of` is the source connector).
	 */
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->mirror_source == NULL || scope_m != NULL) {
			continue;
		}
		struct wlr_output *o = output->wlr_output;
		if (!first) {
			sb_append(&sb, ",");
		}
		first = false;
		sb_append(&sb,
			  "{\"version\":2,\"type\":\"monitor\",\"id\":null,"
			  "\"name\":");
		json_escape_append(&sb, o->name);
		sb_append(&sb, ",\"connector\":");
		json_escape_append(&sb, o->name);
		sb_append(&sb, ",\"identity\":{\"make\":");
		json_escape_append(&sb, o->make != NULL ? o->make : "unknown");
		sb_append(&sb, ",\"model\":");
		json_escape_append(&sb,
				   o->model != NULL ? o->model : "unknown");
		sb_append(&sb, ",\"serial\":");
		json_escape_append(&sb,
				   o->serial != NULL ? o->serial : o->name);
		sb_append(&sb, "},\"transform\":");
		json_escape_append(&sb,
				   shale_output_transform_name(o->transform));
		sb_append(&sb, ",\"primary\":false,\"mirror_of\":");
		json_escape_append(&sb,
				   output->mirror_source->wlr_output->name);
		/* A region mirror reports where it was placed. */
		int x = 0, y = 0, width = o->width, height = o->height;
		if (output->mirror_region) {
			x = output->mirror_x;
			y = output->mirror_y;
			wlr_output_effective_resolution(o, &width, &height);
		}
		sb_appendf(&sb,
			   ",\"mirror_frames\":%u,\"mirror_showing\":%s,"
			   "\"mirror_region\":%s,\"scale\":%.4f,"
			   "\"enabled\":true,\"rectangle\":"
			   "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}",
			   output->mirror_frames,
			   output->mirror_showing ? "true" : "false",
			   output->mirror_region ? "true" : "false", o->scale,
			   x, y, width, height);
	}
	sb_append(&sb, "]");
	return sb.data;
}

static void append_history_entry(struct shale_node *n, void *data) {
	struct strbuf *sb = data;
	if (sb->len > 1) {
		sb_append(sb, ",");
	}
	sb_appendf(sb, "\"0x%x\"", n->id);
}

char *ipc_json_history(struct shale_server *server) {
	(void)server;
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	shale_history_for_each(append_history_entry, &sb);
	sb_append(&sb, "]");
	return sb.data;
}

char *ipc_json_stack(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			for (struct shale_node *leaf =
				 shale_first_extrema(d->root);
			     leaf != NULL;
			     leaf = shale_next_leaf(leaf, d->root)) {
				if (!first) {
					sb_append(&sb, ",");
				}
				sb_appendf(&sb, "\"0x%x\"", leaf->id);
				first = false;
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node == NULL) {
			continue;
		}
		if (!first) {
			sb_append(&sb, ",");
		}
		sb_appendf(&sb, "\"0x%x\"", entry->toplevel->node->id);
		first = false;
	}
	sb_append(&sb, "]");
	return sb.data;
}

static bool window_matches_scope(struct shale_server *server,
				 struct shale_node *n,
				 struct shale_monitor *scope_m,
				 struct shale_desktop *scope_d,
				 struct shale_node *scope_node) {
	if (n == NULL || n->client == NULL) {
		return false;
	}
	if (scope_node != NULL && n != scope_node) {
		return false;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL && n->client->floating_entry != NULL) {
		d = n->client->floating_entry->desktop;
	}
	if (d != NULL) {
		return (scope_d == NULL || d == scope_d) &&
		       (scope_m == NULL || d->monitor == scope_m);
	}
	struct shale_monitor *m = shale_toplevel_monitor(server, n->client);
	if (scope_m != NULL && m != scope_m) {
		return false;
	}
	return scope_d == NULL || (m != NULL && m->desk == scope_d);
}

static void append_window(struct strbuf *sb, struct shale_server *server,
			  struct shale_node *n, bool *first) {
	if (n == NULL || n->client == NULL) {
		return;
	}
	if (!*first) {
		sb_append(sb, ",");
	}
	*first = false;

	struct shale_toplevel *toplevel = n->client;
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d == NULL && toplevel->floating_entry != NULL) {
		d = toplevel->floating_entry->desktop;
	}
	struct shale_monitor *m = shale_toplevel_monitor(server, toplevel);
	if (d != NULL) {
		m = d->monitor;
	}
	const char *app_id = shale_toplevel_app_id(toplevel);
	const char *title = shale_toplevel_title(toplevel);
	bool visible =
	    toplevel->scene_tree != NULL && toplevel->scene_tree->node.enabled;

	sb_appendf(sb, "{\"id\":\"0x%x\",", n->id);
	sb_append(sb, "\"app_id\":");
	if (app_id == NULL) {
		app_id = "";
	}
	json_escape_append(sb, app_id);
	sb_append(sb, ",\"title\":");
	if (title == NULL) {
		title = "";
	}
	json_escape_append(sb, title);
	sb_appendf(sb, ",\"state\":\"%s\",\"layer\":\"%s\",",
		   state_name(n->state), layer_name(n->layer));
	const char *focused = "false";
	if (shale_toplevel_is_focused(server, toplevel)) {
		focused = "true";
	}
	const char *visible_text = "false";
	if (visible) {
		visible_text = "true";
	}
	sb_appendf(sb, "\"focused\":%s,\"visible\":%s,", focused, visible_text);
	sb_appendf(
	    sb, "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},",
	    n->rectangle.x, n->rectangle.y, n->rectangle.width,
	    n->rectangle.height);
	/* The client's last committed window geometry.  Shale scales it to fit
	 * the box (less borders), so a mismatch here is visible distortion. */
	int content_w = 0, content_h = 0;
	if (toplevel->xdg_toplevel != NULL) {
		content_w = toplevel->xdg_toplevel->base->geometry.width;
		content_h = toplevel->xdg_toplevel->base->geometry.height;
	} else {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL) {
			content_w = surface->current.width;
			content_h = surface->current.height;
		}
	}
	sb_appendf(sb, "\"content_size\":{\"width\":%d,\"height\":%d},",
		   content_w, content_h);
	sb_append(sb, "\"monitor\":");
	if (m != NULL) {
		sb_appendf(sb, "{\"id\":\"0x%x\",\"name\":", m->id);
		const char *name = shale_monitor_connector(m);
		if (m->name[0] != '\0') {
			name = m->name;
		}
		json_escape_append(sb, name);
		sb_append(sb, "}");
	} else {
		sb_append(sb, "null");
	}
	sb_append(sb, ",\"desktop\":");
	if (d != NULL) {
		sb_appendf(sb, "{\"id\":\"0x%x\",\"name\":", d->id);
		const char *name = "0";
		if (d->name[0] != '\0') {
			name = d->name;
		}
		json_escape_append(sb, name);
		sb_append(sb, "}");
	} else if (m != NULL && m->desk != NULL) {
		sb_appendf(sb, "{\"id\":\"0x%x\",\"name\":", m->desk->id);
		const char *name = "0";
		if (m->desk->name[0] != '\0') {
			name = m->desk->name;
		}
		json_escape_append(sb, name);
		sb_append(sb, "}");
	} else {
		sb_append(sb, "null");
	}
	sb_append(sb, "}");
}

char *ipc_json_windows(struct shale_server *server,
		       struct shale_monitor *scope_m,
		       struct shale_desktop *scope_d,
		       struct shale_node *scope_node) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			for (struct shale_node *leaf =
				 shale_first_extrema(d->root);
			     leaf != NULL;
			     leaf = shale_next_leaf(leaf, d->root)) {
				if (window_matches_scope(server, leaf, scope_m,
							 scope_d, scope_node)) {
					append_window(&sb, server, leaf,
						      &first);
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_node *n = NULL;
		if (entry->toplevel != NULL) {
			n = entry->toplevel->node;
		}
		if (window_matches_scope(server, n, scope_m, scope_d,
					 scope_node)) {
			append_window(&sb, server, n, &first);
		}
	}
	sb_append(&sb, "]");
	return sb.data;
}

static const char *role_policy_name(enum shale_monitor_role_policy p) {
	switch (p) {
	case ROLE_POLICY_PARK:
		return "park";
	case ROLE_POLICY_COLLAPSE:
		return "collapse";
	case ROLE_POLICY_MOVE_TO_FALLBACK:
		return "move_to_fallback";
	}
	return "park";
}

static const char *role_status_for(struct shale_server *server,
				   const char *role_name, bool collapsed,
				   uint32_t *live_monitor_id) {
	*live_monitor_id = 0;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (strcmp(m->role, role_name) != 0) {
			continue;
		}
		if (m->output != NULL) {
			*live_monitor_id = m->id;
			return "live";
		}
		return "parked";
	}
	if (collapsed) {
		return "collapsed";
	}
	return "missing";
}

struct roles_ctx {
	struct strbuf *sb;
	struct shale_server *server;
	bool first;
};

static void append_role(struct shale_monitor_role *role, void *data) {
	struct roles_ctx *ctx = data;
	if (!ctx->first) {
		sb_append(ctx->sb, ",");
	}
	ctx->first = false;

	const char *name = shale_monitor_role_get_name(role);
	uint32_t live_monitor_id = 0;
	const char *status = role_status_for(
	    ctx->server, name, shale_monitor_role_is_collapsed(role),
	    &live_monitor_id);

	sb_append(ctx->sb, "{\"version\":2,\"type\":\"role\",\"name\":");
	json_escape_append(ctx->sb, name);
	sb_append(ctx->sb, ",\"identity\":");
	json_escape_append(ctx->sb, shale_monitor_role_get_identity(role));
	sb_append(ctx->sb, ",\"status\":");
	json_escape_append(ctx->sb, status);
	sb_append(ctx->sb, ",\"policy\":");
	json_escape_append(
	    ctx->sb, role_policy_name(shale_monitor_role_get_policy(role)));
	sb_append(ctx->sb, ",\"fallback_role\":");
	json_escape_append(ctx->sb, shale_monitor_role_get_fallback_role(role));
	if (strcmp(status, "live") == 0) {
		sb_appendf(ctx->sb, ",\"live_monitor_id\":\"0x%x\"",
			   live_monitor_id);
	} else {
		sb_append(ctx->sb, ",\"live_monitor_id\":\"\"");
	}
	if (strcmp(status, "collapsed") == 0) {
		sb_appendf(
		    ctx->sb, ",\"collapsed_onto_monitor_id\":\"0x%x\"",
		    shale_monitor_role_get_collapsed_onto_monitor_id(role));
	} else {
		sb_append(ctx->sb, ",\"collapsed_onto_monitor_id\":\"\"");
	}
	sb_append(ctx->sb, "}");
}

char *ipc_json_roles(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	struct roles_ctx ctx = {&sb, server, true};
	shale_monitor_role_for_each(server, append_role, &ctx);
	sb_append(&sb, "]");
	return sb.data;
}

struct group_member_ctx {
	struct strbuf *sb;
	struct shale_server *server;
	bool first;
};

static void append_group_member(struct shale_group_member_ref member,
				void *data) {
	const char *role_name = member.role_name;
	const char *desktop_name = member.desktop_name;
	struct group_member_ctx *ctx = data;
	if (!ctx->first) {
		sb_append(ctx->sb, ",");
	}
	ctx->first = false;

	sb_append(ctx->sb, "{\"role\":");
	json_escape_append(ctx->sb, role_name);
	sb_append(ctx->sb, ",\"desktop\":");
	json_escape_append(ctx->sb, desktop_name);
	sb_append(ctx->sb, ",\"status\":");

	struct shale_monitor_role *role =
	    shale_monitor_role_find_by_name(ctx->server, role_name);
	const char *status = "missing";
	if (role != NULL) {
		uint32_t live_monitor_id = 0;
		status = role_status_for(ctx->server, role_name,
					 shale_monitor_role_is_collapsed(role),
					 &live_monitor_id);
	}
	json_escape_append(ctx->sb, status);
	sb_append(ctx->sb, "}");
}

struct groups_ctx {
	struct strbuf *sb;
	struct shale_server *server;
	bool first;
};

static void append_group(struct shale_workspace_group *group, void *data) {
	struct groups_ctx *ctx = data;
	if (!ctx->first) {
		sb_append(ctx->sb, ",");
	}
	ctx->first = false;

	sb_append(ctx->sb, "{\"version\":2,\"type\":\"group\",\"name\":");
	json_escape_append(ctx->sb, shale_workspace_group_get_name(group));
	sb_append(ctx->sb, ",\"members\":[");
	struct group_member_ctx mctx = {ctx->sb, ctx->server, true};
	shale_workspace_group_member_for_each(group, append_group_member,
					      &mctx);
	sb_append(ctx->sb, "]}");
}

char *ipc_json_groups(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	struct groups_ctx ctx = {&sb, server, true};
	shale_workspace_group_for_each(server, append_group, &ctx);
	sb_append(&sb, "]");
	return sb.data;
}

char *ipc_json_event(const struct shale_event *e) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "{\"event\":");
	json_escape_append(&sb, ipc_event_type_name(e->type));

	switch (e->type) {
	case EVENT_MONITOR_CONNECT:
	case EVENT_MONITOR_DISCONNECT:
	case EVENT_MONITOR_PRIMARY:
		sb_appendf(
		    &sb, ",\"monitor\":\"0x%x\",\"identity\":", e->monitor_id);
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_MONITOR_FOCUS:
		sb_appendf(&sb, ",\"monitor\":\"0x%x\"", e->monitor_id);
		break;
	case EVENT_DESKTOP_FOCUS:
		sb_appendf(&sb, ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\"",
			   e->monitor_id, e->desktop_id);
		break;
	case EVENT_DESKTOP_LAYOUT:
		sb_appendf(
		    &sb,
		    ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\",\"layout\":",
		    e->monitor_id, e->desktop_id);
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_NODE_ADD:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"container\":\"0x%x\",\"node\":\"0x%x\"",
			   e->monitor_id, e->desktop_id, e->node_id,
			   e->node_id_b);
		break;
	case EVENT_NODE_REMOVE:
	case EVENT_NODE_FOCUS:
	case EVENT_NODE_ACTIVATE:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\"",
			   e->monitor_id, e->desktop_id, e->node_id);
		break;
	case EVENT_NODE_SWAP:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"other\":\"0x%x\"",
			   e->monitor_id, e->desktop_id, e->node_id,
			   e->node_id_b);
		break;
	case EVENT_NODE_TRANSFER:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\","
			   "\"dst_monitor\":\"0x%x\",\"dst_desktop\":\"0x%x\","
			   "\"dst_node\":\"0x%x\"",
			   e->monitor_id, e->desktop_id, e->node_id,
			   e->monitor_id_b, e->desktop_id_b, e->node_id_b);
		break;
	case EVENT_NODE_PRESEL:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"dir\":",
			   e->monitor_id, e->desktop_id, e->node_id);
		json_escape_append(&sb, e->str_val);
		sb_appendf(&sb, ",\"ratio\":%.4f", e->ratio);
		break;
	case EVENT_NODE_STACK:
		sb_appendf(&sb, ",\"node\":\"0x%x\",\"position\":", e->node_id);
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_NODE_GEOMETRY:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"geometry\":\"%dx%d+%d+%d\"",
			   e->monitor_id, e->desktop_id, e->node_id,
			   e->geometry.width, e->geometry.height, e->geometry.x,
			   e->geometry.y);
		break;
	case EVENT_NODE_STATE: {
		const char *state_enabled = "false";
		if (e->bool_val) {
			state_enabled = "true";
		}
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"state\":",
			   e->monitor_id, e->desktop_id, e->node_id);
		json_escape_append(&sb, e->str_val);
		sb_appendf(&sb, ",\"value\":%s", state_enabled);
		break;
	}
	case EVENT_NODE_FLAG: {
		const char *flag_enabled = "false";
		if (e->bool_val) {
			flag_enabled = "true";
		}
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"flag\":",
			   e->monitor_id, e->desktop_id, e->node_id);
		json_escape_append(&sb, e->str_val);
		sb_appendf(&sb, ",\"value\":%s", flag_enabled);
		break;
	}
	case EVENT_POINTER_ACTION:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"desktop\":\"0x%x\","
			   "\"node\":\"0x%x\",\"action\":",
			   e->monitor_id, e->desktop_id, e->node_id);
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_REPORT:
		sb_append(&sb, ",\"report\":");
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_CONFIG_RELOAD_ERROR:
		sb_append(&sb, ",\"error\":");
		json_escape_append(&sb, e->lua_error);
		break;
	case EVENT_IDLE_STATE:
		sb_append(&sb, ",\"state\":");
		json_escape_append(&sb, e->str_val);
		break;
	case EVENT_ROLE_PARK:
	case EVENT_ROLE_COLLAPSE:
	case EVENT_ROLE_MOVE_TO_FALLBACK:
	case EVENT_ROLE_RESTORE:
		sb_appendf(&sb,
			   ",\"monitor\":\"0x%x\",\"role\":", e->monitor_id);
		json_escape_append(&sb, e->str_val);
		break;
	default:
		break;
	}

	sb_append(&sb, "}");
	return sb.data;
}

static void append_blur_stats(struct strbuf *sb, struct shale_server *server,
			      struct wlr_scene_blur *blur,
			      const struct shale_blur_stats *stats) {
	char blocker[160];
	shale_fx_blur_describe_blocker(server, stats, blocker, sizeof(blocker));
	sb_appendf(sb, "\"path\":\"%s\",\"live\":%s,\"blocked_by\":",
		   shale_blur_path_name(stats->path),
		   shale_blur_path_is_live(stats->path) ? "true" : "false");
	if (stats->blocker) {
		json_escape_append(sb, blocker);
	} else {
		sb_append(sb, "null");
	}
	sb_appendf(
	    sb,
	    ",\"strength\":%.3f,\"alpha\":%.3f,\"bottom_layer_only\":%s,"
	    "\"size\":[%d,%d],\"frames\":{\"live\":%llu,\"cached\":%llu}}",
	    blur->strength, blur->alpha,
	    blur->should_only_blur_bottom_layer ? "true" : "false", blur->width,
	    blur->height, (unsigned long long)stats->live_frames,
	    (unsigned long long)stats->cached_frames);
}

char *ipc_json_blur(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	const struct blur_data *k = &server->scene->WLR_PRIVATE.blur_data;
	sb_appendf(&sb,
		   "{\"version\":2,\"type\":\"blur\",\"kernel\":{"
		   "\"folded_strength\":%.3f,\"passes\":%d,\"radius\":%.3f,"
		   "\"reach_px\":%d,\"noise\":%.4f,\"brightness\":%.4f,"
		   "\"contrast\":%.4f,\"saturation\":%.4f},\"outputs\":[",
		   server->blur_kernel_strength, k->num_passes, k->radius,
		   blur_data_calc_size((struct blur_data *)k), k->noise,
		   k->brightness, k->contrast, k->saturation);
	bool first = true;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_append(&sb, "\"name\":");
		json_escape_append(&sb, output->wlr_output->name);
		bool cache = output->optimized_blur &&
			     output->optimized_blur->node.enabled;
		sb_appendf(&sb,
			   ",\"background_cache\":%s,\"background_dirty\":%s,"
			   "\"frames\":%llu,\"background_rebuilds\":%llu}",
			   cache ? "true" : "false",
			   cache && output->optimized_blur->dirty ? "true"
								  : "false",
			   (unsigned long long)output->blur_frames,
			   (unsigned long long)output->blur_cache_rebuilds);
	}
	sb_append(&sb, "],\"nodes\":[");
	first = true;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (!top->blur || !top->blur->node.enabled) {
			continue;
		}
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_append(&sb, "\"kind\":\"window\",\"id\":");
		if (top->node) {
			sb_appendf(&sb, "\"0x%x\"", top->node->id);
		} else {
			sb_append(&sb, "null");
		}
		const char *app_id = shale_toplevel_app_id(top);
		sb_append(&sb, ",\"app_id\":");
		json_escape_append(&sb, app_id ? app_id : "");
		sb_append(&sb, ",");
		append_blur_stats(&sb, server, top->blur, &top->blur_stats);
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		if (!layer->blur || !layer->blur->node.enabled) {
			continue;
		}
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_append(&sb, "\"kind\":\"layer\",\"namespace\":");
		json_escape_append(&sb, layer->layer_surface->namespace);
		sb_append(&sb, ",");
		append_blur_stats(&sb, server, layer->blur, &layer->blur_stats);
	}
	sb_append(&sb, "]}");
	return sb.data;
}
