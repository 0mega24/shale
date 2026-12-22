// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "strbuf.h"

static bool split_scoped_key(const char *full_key, char *scope, size_t scope_len, uint32_t *id,
			     const char **subkey) {
	const char *first_colon = strchr(full_key, ':');
	if (first_colon == NULL) {
		return false;
	}
	const char *second_colon = strchr(first_colon + 1, ':');
	if (second_colon == NULL) {
		return false;
	}
	size_t scope_part_len = (size_t)(first_colon - full_key);
	if (scope_part_len >= scope_len) {
		return false;
	}
	memcpy(scope, full_key, scope_part_len);
	scope[scope_part_len] = '\0';
	if (strcmp(scope, "monitor") != 0 && strcmp(scope, "desktop") != 0) {
		return false;
	}
	char idbuf[32];
	size_t id_len = (size_t)(second_colon - (first_colon + 1));
	if (id_len == 0 || id_len >= sizeof(idbuf)) {
		return false;
	}
	memcpy(idbuf, first_colon + 1, id_len);
	idbuf[id_len] = '\0';
	char *end;
	unsigned long parsed = strtoul(idbuf, &end, 10);
	if (*end != '\0') {
		return false;
	}
	*id = (uint32_t)parsed;
	*subkey = second_colon + 1;
	return true;
}

/* Appends all scoped entries matching (want_scope, want_id) as bare
 * "key":"value" pairs (no surrounding braces) into a fresh strbuf. */
static struct strbuf collect_scoped_entries(struct shale_server *server, const char *want_scope,
					    uint32_t want_id) {
	struct strbuf entries;
	sb_init(&entries);
	bool first = true;
	struct shale_config_entry *e;
	wl_list_for_each_reverse(e, &server->config.entries, link) {
		char scope[16];
		uint32_t id;
		const char *subkey;
		if (!split_scoped_key(e->key, scope, sizeof(scope), &id, &subkey)) {
			continue;
		}
		if (strcmp(scope, want_scope) != 0 || id != want_id) {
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

static void append_config_section(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"config\":{\"global\":{");
	bool first = true;
	struct shale_config_entry *e;
	wl_list_for_each_reverse(e, &server->config.entries, link) {
		char scope[16];
		uint32_t id;
		const char *subkey;
		if (split_scoped_key(e->key, scope, sizeof(scope), &id, &subkey)) {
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
		struct strbuf entries = collect_scoped_entries(server, "monitor", m->id);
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
	sb_append(sb, "},\"desktops\":{");

	bool desk_first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			struct strbuf entries = collect_scoped_entries(server, "desktop", d->id);
			if (entries.len > 0) {
				if (!desk_first) {
					sb_append(sb, ",");
				}
				desk_first = false;
				char qualified[sizeof(m->name) + sizeof(d->name)];
				snprintf(qualified, sizeof(qualified), "%s/%s", m->name, d->name);
				json_escape_append(sb, qualified);
				sb_append(sb, ":{");
				sb_append(sb, entries.data);
				sb_append(sb, "}");
			}
			free(entries.data);
		}
	}
	sb_append(sb, "}}");
}

static void append_rules_section(struct strbuf *sb, struct shale_server *server) {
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

static void append_bindings_section(struct strbuf *sb, struct shale_server *server) {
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

static void append_monitors_section(struct strbuf *sb, struct shale_server *server) {
	sb_append(sb, "\"monitors\":[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (!first) {
			sb_append(sb, ",");
		}
		first = false;
		sb_append(sb, "{\"name\":");
		json_escape_append(sb, m->name);
		sb_append(sb, ",\"desktops\":[");
		bool dfirst = true;
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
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
	sb_append(&sb, "{\"version\":2,\"type\":\"state\",\"tree\":");
	struct shale_desktop *focused = shale_focused_desktop(server);
	char *tree_json = ipc_json_tree(server, focused != NULL ? focused->root : NULL);
	sb_append(&sb, tree_json);
	free(tree_json);
	sb_append(&sb, ",");
	append_config_section(&sb, server);
	sb_append(&sb, ",");
	append_rules_section(&sb, server);
	sb_append(&sb, ",");
	append_bindings_section(&sb, server);
	sb_append(&sb, ",");
	append_monitors_section(&sb, server);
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
