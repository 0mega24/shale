// SPDX-License-Identifier: BSD-2-Clause
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shale.h"

void shale_rule_init(struct shale_server *server) {
	wl_list_init(&server->rules.rules);
	server->rules.next_index = 1;
}

static uint32_t rule_add(struct shale_server *server, const char *pattern, bool from_lua,
			 const char *options) {
	struct shale_rule *rule = shale_xcalloc(1, sizeof(*rule));
	rule->index = server->rules.next_index++;
	snprintf(rule->pattern, sizeof(rule->pattern), "%s", pattern);
	const char *safe_options = "";
	if (options != NULL) {
		safe_options = options;
	}
	snprintf(rule->options, sizeof(rule->options), "%s", safe_options);
	rule->from_lua = from_lua;
	wl_list_insert(server->rules.rules.prev, &rule->link);
	return rule->index;
}

uint32_t shale_rule_add(struct shale_server *server, const char *pattern, const char *options) {
	return rule_add(server, pattern, false, options);
}

uint32_t shale_rule_add_lua(struct shale_server *server, const char *pattern, const char *options) {
	return rule_add(server, pattern, true, options);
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

void shale_rule_remove_lua_owned(struct shale_server *server) {
	struct shale_rule *rule, *tmp;
	wl_list_for_each_safe(rule, tmp, &server->rules.rules, link) {
		if (rule->from_lua) {
			wl_list_remove(&rule->link);
			free(rule);
		}
	}
}

struct glob_subject {
	const char *pattern;
	const char *value;
};

static bool match_part(struct glob_subject subject) {
	const char *pattern = subject.pattern;
	if (pattern == NULL || pattern[0] == '\0' || strcmp(pattern, "*") == 0) {
		return true;
	}
	const char *safe_value = "";
	if (subject.value != NULL) {
		safe_value = subject.value;
	}
	return fnmatch(pattern, safe_value, 0) == 0;
}

static bool pattern_matches(const char *pattern, struct shale_toplevel *toplevel) {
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

	if (!match_part((struct glob_subject){class, shale_toplevel_app_id(toplevel)})) {
		return false;
	}
	if (instance != NULL &&
	    !match_part((struct glob_subject){instance, shale_toplevel_instance(toplevel)})) {
		return false;
	}
	if (title != NULL &&
	    !match_part((struct glob_subject){title, shale_toplevel_title(toplevel)})) {
		return false;
	}
	return true;
}

bool shale_rule_option_value(const char *options, char *out, size_t out_len, const char *key) {
	char buf[512];
	const char *safe_options = "";
	if (options != NULL) {
		safe_options = options;
	}
	snprintf(buf, sizeof(buf), "%s", safe_options);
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
	return shale_rule_option_value(options, value, sizeof(value), "state") &&
	       strcmp(value, state) == 0;
}

bool shale_rule_match_state(struct shale_server *server, struct shale_toplevel *toplevel,
			    const char *state) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (pattern_matches(rule->pattern, toplevel) &&
		    options_have_state(rule->options, state)) {
			return true;
		}
	}
	return false;
}

bool shale_rule_match_option(struct shale_server *server, struct shale_toplevel *toplevel,
			     const char *key, char *out, size_t out_len) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (pattern_matches(rule->pattern, toplevel) &&
		    shale_rule_option_value(rule->options, out, out_len, key)) {
			return true;
		}
	}
	return false;
}

bool shale_rule_has_option(struct shale_server *server, const char *key) {
	struct shale_rule *rule;
	char value[8];
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (shale_rule_option_value(rule->options, value, sizeof(value), key)) {
			return true;
		}
	}
	return false;
}

bool shale_rule_match_layer_option(struct shale_server *server, const char *namespace,
				   const char *key, char *out, size_t out_len) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (match_part((struct glob_subject){rule->pattern, namespace}) &&
		    shale_rule_option_value(rule->options, out, out_len, key)) {
			return true;
		}
	}
	return false;
}
