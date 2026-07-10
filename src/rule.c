#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "shale.h"

void shale_rule_init(struct shale_server *server) {
	wl_list_init(&server->rules.rules);
	server->rules.next_index = 1;
}

uint32_t shale_rule_add(struct shale_server *server, const char *pattern, const char *options) {
	struct shale_rule *rule = calloc(1, sizeof(*rule));
	rule->index = server->rules.next_index++;
	snprintf(rule->pattern, sizeof(rule->pattern), "%s", pattern);
	snprintf(rule->options, sizeof(rule->options), "%s", options != NULL ? options : "");
	wl_list_insert(server->rules.rules.prev, &rule->link);
	return rule->index;
}

bool shale_rule_remove(struct shale_server *server, uint32_t index) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (rule->index == index) {
			wl_list_remove(&rule->link);
			free(rule);
			return true;
		}
	}
	return false;
}

void shale_rule_remove_all(struct shale_server *server) {
	struct shale_rule *rule, *tmp;
	wl_list_for_each_safe(rule, tmp, &server->rules.rules, link) {
		wl_list_remove(&rule->link);
		free(rule);
	}
}

static bool match_part(const char *pattern, const char *value) {
	if (pattern == NULL || pattern[0] == '\0' || strcmp(pattern, "*") == 0) {
		return true;
	}
	return fnmatch(pattern, value != NULL ? value : "", 0) == 0;
}

static bool pattern_matches(const char *pattern, struct wlr_xdg_toplevel *xdg_toplevel) {
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", pattern);

	char *class = buf;
	char *instance = strchr(class, ':');
	char *title = NULL;
	if (instance != NULL) {
		*instance++ = '\0';
		title = strchr(instance, ':');
		if (title != NULL) {
			*title++ = '\0';
		}
	}

	if (!match_part(class, xdg_toplevel->app_id)) {
		return false;
	}
	if (instance != NULL && !match_part(instance, "")) {
		return false;
	}
	if (title != NULL && !match_part(title, xdg_toplevel->title)) {
		return false;
	}
	return true;
}

static bool option_value(const char *options, const char *key, char *out, size_t out_len) {
	char buf[512];
	snprintf(buf, sizeof(buf), "%s", options != NULL ? options : "");
	size_t key_len = strlen(key);
	for (char *tok = strtok(buf, " \t"); tok != NULL; tok = strtok(NULL, " \t")) {
		if (strncmp(tok, key, key_len) == 0 && tok[key_len] == '=') {
			snprintf(out, out_len, "%s", tok + key_len + 1);
			return true;
		}
	}
	return false;
}

static bool options_have_state(const char *options, const char *state) {
	char value[64];
	return option_value(options, "state", value, sizeof(value)) &&
		strcmp(value, state) == 0;
}

bool shale_rule_match_state(struct shale_server *server,
		struct wlr_xdg_toplevel *xdg_toplevel, const char *state) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (pattern_matches(rule->pattern, xdg_toplevel) &&
				options_have_state(rule->options, state)) {
			return true;
		}
	}
	return false;
}

bool shale_rule_match_option(struct shale_server *server,
		struct wlr_xdg_toplevel *xdg_toplevel, const char *key,
		char *out, size_t out_len) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (pattern_matches(rule->pattern, xdg_toplevel) &&
				option_value(rule->options, key, out, out_len)) {
			return true;
		}
	}
	return false;
}
