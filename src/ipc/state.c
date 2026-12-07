#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "strbuf.h"
#include "json_parse.h"

static struct shale_monitor *find_monitor_by_name(struct shale_server *server, const char *name) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(m->name, name) == 0) {
			return m;
		}
	}
	return NULL;
}

static struct shale_desktop *find_desktop_by_qualified_name(struct shale_server *server,
							    const char *qualified) {
	const char *slash = strchr(qualified, '/');
	if (slash == NULL) {
		return NULL;
	}
	char mon_name[64];
	size_t mon_len = (size_t)(slash - qualified);
	if (mon_len >= sizeof(mon_name)) {
		mon_len = sizeof(mon_name) - 1;
	}
	memcpy(mon_name, qualified, mon_len);
	mon_name[mon_len] = '\0';
	struct shale_monitor *m = find_monitor_by_name(server, mon_name);
	if (m == NULL) {
		return NULL;
	}
	const char *desk_name = slash + 1;
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (strcmp(d->name, desk_name) == 0) {
			return d;
		}
	}
	return NULL;
}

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
				char qualified[128];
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
		sb_append(sb, "]}");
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
	sb_append(&sb, "}");
	return sb.data;
}

static char *read_file(const char *path, char *err, size_t errlen) {
	FILE *f = fopen(path, "rb");
	if (f == NULL) {
		snprintf(err, errlen, "could not open '%s': %s", path, strerror(errno));
		return NULL;
	}
	if (fseek(f, 0, SEEK_END) != 0) {
		snprintf(err, errlen, "could not seek '%s'", path);
		fclose(f);
		return NULL;
	}
	long size = ftell(f);
	if (size < 0 || size > 1024L * 1024) {
		snprintf(err, errlen, "'%s' exceeds the 1 MiB state file limit", path);
		fclose(f);
		return NULL;
	}
	if (fseek(f, 0, SEEK_SET) != 0) {
		snprintf(err, errlen, "could not seek '%s'", path);
		fclose(f);
		return NULL;
	}
	char *buf = shale_xmalloc((size_t)size + 1);
	size_t n = fread(buf, 1, (size_t)size, f);
	fclose(f);
	if (n != (size_t)size) {
		snprintf(err, errlen, "short read on '%s'", path);
		free(buf);
		return NULL;
	}
	/* Buffer has size + 1 bytes. */
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound) */
	buf[size] = '\0';
	return buf;
}

bool shale_wm_load_state(struct shale_server *server, const char *path, char *err, size_t errlen) {
	char read_err[256];
	char *text = read_file(path, read_err, sizeof(read_err));
	if (text == NULL) {
		snprintf(err, errlen, "%s", read_err);
		return false;
	}

	char parse_err[256];
	struct json_value *root = json_parse(text, parse_err, sizeof(parse_err));
	free(text);
	if (root == NULL) {
		snprintf(err, errlen, "invalid state JSON: %s", parse_err);
		return false;
	}
	if (root->type != JSON_OBJECT) {
		snprintf(err, errlen, "state file is not a JSON object");
		json_free(root);
		return false;
	}
	const char *type = json_object_get_string(root, "type");
	if (type == NULL || strcmp(type, "state") != 0) {
		snprintf(err, errlen, "not a shale state dump (missing/wrong \"type\")");
		json_free(root);
		return false;
	}
	const struct json_value *version = json_object_get(root, "version");
	if (version == NULL || version->type != JSON_NUMBER || version->number > 2) {
		snprintf(err, errlen, "unsupported state version");
		json_free(root);
		return false;
	}

	const struct json_value *rules = json_object_get(root, "rules");
	if (rules != NULL && rules->type != JSON_ARRAY) {
		snprintf(err, errlen, "\"rules\" must be an array");
		json_free(root);
		return false;
	}
	const struct json_value *bindings = json_object_get(root, "bindings");
	if (bindings != NULL && bindings->type != JSON_ARRAY) {
		snprintf(err, errlen, "\"bindings\" must be an array");
		json_free(root);
		return false;
	}
	if (bindings != NULL) {
		for (size_t i = 0; i < bindings->count; i++) {
			const struct json_value *b = bindings->items[i];
			if (json_object_get_string(b, "combo") == NULL) {
				snprintf(err, errlen, "bindings[%zu] missing \"combo\"", i);
				json_free(root);
				return false;
			}
			const struct json_value *command = json_object_get(b, "command");
			if (command == NULL || command->type != JSON_ARRAY || command->count == 0 ||
			    command->count > SHALE_MAX_BIND_ARGS) {
				snprintf(err, errlen,
					 "bindings[%zu] has an invalid "
					 "\"command\" array",
					 i);
				json_free(root);
				return false;
			}
			for (size_t j = 0; j < command->count; j++) {
				if (command->items[j]->type != JSON_STRING) {
					snprintf(err, errlen,
						 "bindings[%zu].command[%zu] "
						 "must be a string",
						 i, j);
					json_free(root);
					return false;
				}
				if (strlen(command->items[j]->string) >=
				    sizeof(((struct shale_binding *)0)->command_argv[0])) {
					snprintf(err, errlen,
						 "bindings[%zu].command[%zu] is too long", i, j);
					json_free(root);
					return false;
				}
			}
		}
	}
	for (size_t i = 0; rules != NULL && i < rules->count; i++) {
		const char *pattern = json_object_get_string(rules->items[i], "pattern");
		const char *options = json_object_get_string(rules->items[i], "options");
		if ((pattern != NULL &&
		     strlen(pattern) >= sizeof(((struct shale_rule *)0)->pattern)) ||
		    (options != NULL &&
		     strlen(options) >= sizeof(((struct shale_rule *)0)->options))) {
			snprintf(err, errlen, "rules[%zu] pattern or options is too long", i);
			json_free(root);
			return false;
		}
	}
	const struct json_value *monitors = json_object_get(root, "monitors");
	if (monitors != NULL && monitors->type != JSON_ARRAY) {
		snprintf(err, errlen, "\"monitors\" must be an array");
		json_free(root);
		return false;
	}
	for (size_t i = 0; monitors != NULL && i < monitors->count; i++) {
		const struct json_value *names = json_object_get(monitors->items[i], "desktops");
		if (names == NULL || names->type != JSON_ARRAY) {
			continue;
		}
		size_t strings = 0;
		for (size_t j = 0; j < names->count; j++) {
			if (names->items[j]->type != JSON_STRING) {
				continue; /* the apply loop skips these too */
			}
			strings++;
			if (strlen(names->items[j]->string) >=
			    sizeof(((struct shale_desktop *)0)->name)) {
				snprintf(err, errlen, "monitors[%zu].desktops[%zu] is too long", i,
					 j);
				json_free(root);
				return false;
			}
		}
		if (strings > IPC_MAX_NAMES) {
			snprintf(err, errlen, "monitors[%zu] has more than %d desktops", i,
				 IPC_MAX_NAMES);
			json_free(root);
			return false;
		}
	}

	shale_config_reset(server);
	shale_rule_remove_all(server);
	shale_bindings_remove_all(server);

	const struct json_value *config = json_object_get(root, "config");
	if (config != NULL) {
		const struct json_value *global = json_object_get(config, "global");
		if (global != NULL && global->type == JSON_OBJECT) {
			for (size_t i = 0; i < global->count; i++) {
				if (global->items[i]->type == JSON_STRING &&
				    !shale_config_set(server, global->keys[i],
						      global->items[i]->string)) {
					shale_log_warn("load-state: dropped config entry '%s'",
						       global->keys[i]);
				}
			}
		}
		const struct json_value *mon_cfg = json_object_get(config, "monitors");
		if (mon_cfg != NULL && mon_cfg->type == JSON_OBJECT) {
			for (size_t i = 0; i < mon_cfg->count; i++) {
				struct shale_monitor *m =
				    find_monitor_by_name(server, mon_cfg->keys[i]);
				const struct json_value *kv = mon_cfg->items[i];
				if (m == NULL || kv->type != JSON_OBJECT) {
					continue;
				}
				for (size_t j = 0; j < kv->count; j++) {
					if (kv->items[j]->type == JSON_STRING) {
						shale_config_set_for_monitor(
						    server, m,
						    (struct shale_config_kv){kv->keys[j],
									     kv->items[j]->string},
						    false);
					}
				}
			}
		}
		const struct json_value *desk_cfg = json_object_get(config, "desktops");
		if (desk_cfg != NULL && desk_cfg->type == JSON_OBJECT) {
			for (size_t i = 0; i < desk_cfg->count; i++) {
				struct shale_desktop *d =
				    find_desktop_by_qualified_name(server, desk_cfg->keys[i]);
				const struct json_value *kv = desk_cfg->items[i];
				if (d == NULL || kv->type != JSON_OBJECT) {
					continue;
				}
				for (size_t j = 0; j < kv->count; j++) {
					if (kv->items[j]->type == JSON_STRING) {
						shale_config_set_for_desktop(
						    server, d,
						    (struct shale_config_kv){kv->keys[j],
									     kv->items[j]->string},
						    false);
					}
				}
			}
		}
	}

	if (monitors != NULL) {
		for (size_t i = 0; i < monitors->count; i++) {
			const struct json_value *mv = monitors->items[i];
			const char *name = json_object_get_string(mv, "name");
			const struct json_value *desk_names = json_object_get(mv, "desktops");
			if (name == NULL || desk_names == NULL || desk_names->type != JSON_ARRAY ||
			    desk_names->count == 0) {
				continue;
			}
			struct shale_monitor *m = find_monitor_by_name(server, name);
			if (m == NULL) {
				continue; /* not currently connected; nothing to
					     apply to */
			}
			char names[IPC_MAX_NAMES][64];
			int name_count = 0;
			for (size_t j = 0; j < desk_names->count && name_count < IPC_MAX_NAMES;
			     j++) {
				if (desk_names->items[j]->type == JSON_STRING) {
					snprintf(names[name_count], sizeof(names[name_count]), "%s",
						 desk_names->items[j]->string);
					name_count++;
				}
			}
			char reset_err[256];
			shale_monitor_reset_desktops(server, m, (const char (*)[64])names,
						     name_count, reset_err, sizeof(reset_err));
		}
	}

	if (rules != NULL) {
		for (size_t i = 0; i < rules->count; i++) {
			const char *pattern = json_object_get_string(rules->items[i], "pattern");
			const char *options = json_object_get_string(rules->items[i], "options");
			if (pattern != NULL) {
				const char *safe_options = "";
				if (options != NULL) {
					safe_options = options;
				}
				shale_rule_add(server, pattern, safe_options);
			}
		}
	}

	shale_bindings_add_defaults(server);
	if (bindings != NULL) {
		for (size_t i = 0; i < bindings->count; i++) {
			const struct json_value *b = bindings->items[i];
			const char *combo = json_object_get_string(b, "combo");
			const struct json_value *command = json_object_get(b, "command");
			char *argv[SHALE_MAX_BIND_ARGS];
			for (size_t j = 0; j < command->count; j++) {
				argv[j] = command->items[j]->string;
			}
			char bind_err[256];
			shale_bindings_add(server, combo, argv, (int)command->count, bind_err,
					   sizeof(bind_err));
		}
	}

	json_free(root);

	shale_xwayland_update(server);
	shale_tree_relayout(server);
	shale_effects_apply_all(server);
	return true;
}
