// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "strbuf.h"

/* "workspace:<name>:<key>" or "monitor:<id>:<key>". The name points into the text. */
static bool split_scoped_key(const char *full_key, int *name_len, const char **subkey) {
	if (strncmp(full_key, "workspace:", 10) != 0 && strncmp(full_key, "monitor:", 8) != 0) {
		return false;
	}
	const char *colon = strchr(strchr(full_key, ':') + 1, ':');
	if (colon == NULL) {
		return false;
	}
	*name_len = (int)(colon - full_key);
	*subkey = colon + 1;
	return true;
}

/* Appends all entries of the scope, such as "monitor:3", as bare "key":"value" pairs (no
 * surrounding braces) into a fresh strbuf. */
static struct strbuf collect_scoped_entries(struct shale_server *server, const char *scope) {
	struct strbuf entries;
	sb_init(&entries);
	bool first = true;
	struct shale_config_entry *e;
	wl_list_for_each_reverse(e, &server->config.entries, link) {
		int len;
		const char *subkey;
		if (!split_scoped_key(e->key, &len, &subkey) || (size_t)len != strlen(scope) ||
		    strncmp(e->key, scope, (size_t)len) != 0) {
			continue;
		}
		if (!first) {
			sb_append(&entries, ",");
		}
		first = false;
		json_escape_append(&entries, subkey);
		sb_append(&entries, ":");
		json_escape_append(&entries, e->value);
	}
	return entries;
}

static void append_config_part(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"config\":{\"global\":{");
	bool first = true;
	struct shale_config_entry *e;
	wl_list_for_each_reverse(e, &server->config.entries, link) {
		int len;
		const char *subkey;
		if (split_scoped_key(e->key, &len, &subkey)) {
			continue;
		}
		if (!first) {
			sb_append(sb, ",");
		}
		first = false;
		json_escape_append(sb, e->key);
		sb_append(sb, ":");
		json_escape_append(sb, e->value);
	}
	sb_append(sb, "},\"monitors\":{");

	bool mon_first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		char scope[32];
		snprintf(scope, sizeof(scope), "monitor:%u", m->id);
		struct strbuf entries = collect_scoped_entries(server, scope);
		if (entries.len > 0) {
			if (!mon_first) {
				sb_append(sb, ",");
			}
			mon_first = false;
			json_escape_append(sb, m->name);
			sb_append(sb, ":{");
			sb_append(sb, entries.data);
			sb_append(sb, "}");
		}
		free(entries.data);
	}
	sb_append(sb, "},\"workspaces\":{");

	bool subspace_first = true;
	shale_for_each(struct shale_workspace, workspace, &server->model.workspaces) {
		char scope[sizeof(workspace->name) + 10];
		snprintf(scope, sizeof(scope), "workspace:%s", workspace->name);
		struct strbuf entries = collect_scoped_entries(server, scope);
		if (entries.len > 0) {
			if (!subspace_first) {
				sb_append(sb, ",");
			}
			subspace_first = false;
			json_escape_append(sb, workspace->name);
			sb_append(sb, ":{");
			sb_append(sb, entries.data);
			sb_append(sb, "}");
		}
		free(entries.data);
	}
	sb_append(sb, "}}");
}

static void append_rules_part(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"rules\":[");
	bool first = true;
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (!first) {
			sb_append(sb, ",");
		}
		first = false;
		sb_append(sb, "{\"pattern\":");
		json_escape_append(sb, rule->pattern);
		sb_append(sb, ",\"options\":");
		json_escape_append(sb, rule->options);
		sb_append(sb, "}");
	}
	sb_append(sb, "]");
}

static void append_bindings_part(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"bindings\":[");
	bool first = true;
	struct shale_binding *b;
	wl_list_for_each(b, &server->hkd.bindings, link) {
		if (!first) {
			sb_append(sb, ",");
		}
		first = false;
		sb_append(sb, "{\"combo\":");
		json_escape_append(sb, b->combo);
		sb_append(sb, ",\"command\":[");
		for (int i = 0; i < b->command_argc; i++) {
			if (i > 0) {
				sb_append(sb, ",");
			}
			json_escape_append(sb, b->command_argv[i]);
		}
		sb_append(sb, "]");
		if (b->repeat_delay_ms >= 0) {
			sb_appendf(sb, ",\"repeat_delay_ms\":%d", b->repeat_delay_ms);
		}
		if (b->repeat_interval_ms >= 0) {
			sb_appendf(sb, ",\"repeat_interval_ms\":%d", b->repeat_interval_ms);
		}
		sb_append(sb, "}");
	}
	sb_append(sb, "]");
}

static void append_monitors_part(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"monitors\":[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m == server->nowhere) {
			continue;
		}
		if (!first) {
			sb_append(sb, ",");
		}
		first = false;
		sb_append(sb, "{\"name\":");
		json_escape_append(sb, m->name);
		sb_append(sb, ",\"subspaces\":[");
		bool dfirst = true;
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (!dfirst) {
				sb_append(sb, ",");
			}
			dfirst = false;
			json_escape_append(sb, d->name);
		}
		sb_append(sb, "]}");
	}
	sb_append(sb, "]");
}

void ipc_json_append_config_errors(struct strbuf *sb, const struct shale_config_errors *errors) {
	sb_append(sb, "[");
	for (int i = 0; i < errors->count && i < SHALE_MAX_CONFIG_ERRORS; i++) {
		if (i > 0) {
			sb_append(sb, ",");
		}
		json_escape_append(sb, errors->text[i]);
	}
	sb_append(sb, "]");
}

char *shale_wm_dump_state(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "{\"version\":4,\"type\":\"state\",\"tree\":");
	struct shale_subspace *focused = shale_focused_subspace(server);
	char *tree_json = ipc_json_tree(server, focused != NULL ? focused->root : NULL);
	sb_append(&sb, tree_json);
	free(tree_json);
	sb_append(&sb, ",");
	append_config_part(&sb, server);
	sb_append(&sb, ",");
	append_rules_part(&sb, server);
	sb_append(&sb, ",");
	append_bindings_part(&sb, server);
	sb_append(&sb, ",");
	append_monitors_part(&sb, server);
	sb_append(&sb, ",\"config_error\":");
	if (server->config_errors.count > 0) {
		json_escape_append(&sb, server->config_errors.text[0]);
	} else {
		sb_append(&sb, "null");
	}
	sb_append(&sb, ",\"config_errors\":");
	ipc_json_append_config_errors(&sb, &server->config_errors);
	sb_appendf(&sb, ",\"config_error_count\":%d", server->config_errors.count);
	sb_append(&sb, "}");
	return sb.data;
}
